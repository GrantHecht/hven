import QpKernelProofs.Inertia
import QpKernelProofs.TerminalOptimality

/-!
# The first-order half of "delete only at a minimizer" (GMSW §2.4; T-CC §6 item 8)

`Inertia.lean` formalizes the second-order half of the inertia-controlling deletion rule: a
constraint is deleted only when nothing is carried (the reduced Hessian is positive definite), and
then INV-H survives the deletion (`Rep.delete`). This file adds the FIRST-ORDER half — stationarity on
the current face and the multiplier sign — and proves what the full guard buys, following Gill,
Murray, Saunders & Wright, SIAM Review 33 (1991) (**GMSW**), §2.3–§2.4 (cited by number only):

* **(i) descent** (GMSW §2.4, case 2 and the display after "Let x be any stationary point"): at a
  stationary point `g = Σ_{i∈W} μ_i a_i` with `μ_s < 0`, every direction `p` with `A_{W∖s} p = 0` and
  `a_sᵀp > 0` has `gᵀp = μ_s a_sᵀp < 0`; such a `p` exists because the working rows are independent
  ("the full rank of the working set guarantees that the equations `Ap = γe_s` are compatible"); a
  short positive step along it strictly decreases `q`, stays on every other working row and moves
  strictly off row `s` (`delete_descent_step`);
* **after the deletion the point is not stationary** w.r.t. the new working set (GMSW §2.4 case 2,
  `not_stationary_after_delete`);
* **the Z2 premise** (GMSW §2.4, strategy Z2): deleting a member with `μ_s = 0` leaves `x` stationary
  and, by uniqueness from full rank, leaves every other multiplier unchanged
  (`zero_mult_release_stationary`, `multipliers_unique`);
* **(ii) inertia**: the deleted face has dimension at most one more (`finrank_rowNull_erase_le`), so
  with the full guard (nothing carried ∧ stationary ∧ `μ_s < 0`) the deletion is a REP transition and
  INV-H is preserved (GMSW Lemma 3.2; `delete_full_guard`).

Still abstract: working sets are index sets of rows, the face is `null(A_W)`, and REP is the abstract
`Rep` of `Inertia.lean` — no TQ/Cholesky. GMSW Lemma 4.5 (an intermediate iterate reached after a
deletion is stationary only with a positive definite reduced Hessian) needs GMSW's model of the
intermediate-iterate sequence (properties I1–I3, Lemmas 4.1–4.4) and is NOT formalized here.
-/

namespace QpKernelProofs

open scoped RealInnerProductSpace
open Module

set_option linter.unusedSectionVars false

variable {V ι : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [DecidableEq ι]

/-- The face `null(A_W) = {p : a_iᵀp = 0, i ∈ W}` of a working set `W`. -/
def rowNull (a : ι → V) (W : Finset ι) : Submodule ℝ V where
  carrier := {k | ∀ i ∈ W, ⟪a i, k⟫ = 0}
  add_mem' := fun ha hb i hi => by rw [inner_add_right, ha i hi, hb i hi, add_zero]
  zero_mem' := fun i _ => inner_zero_right _
  smul_mem' := fun c k hk i hi => by rw [inner_smul_right, hk i hi, mul_zero]

theorem mem_rowNull {a : ι → V} {W : Finset ι} {k : V} :
    k ∈ rowNull a W ↔ ∀ i ∈ W, ⟪a i, k⟫ = 0 := Iff.rfl

/-- `x` is stationary with respect to the working set `W` with multipliers `μ` (GMSW (2.4)). -/
def Stationary (g : V) (a : ι → V) (W : Finset ι) (μ : ι → ℝ) : Prop := g = ∑ i ∈ W, μ i • a i

/-! ### Uniqueness of multipliers and the Z2 premise -/

/-- Multipliers are unique when the working rows are independent (GMSW (2.4): "Since `A` has full row
rank, `μ` is unique"). -/
theorem multipliers_unique {a : ι → V} {W : Finset ι} (hind : LinearIndependent ℝ (fun i : W => a i))
    {μ ν : ι → ℝ} (h : ∑ i ∈ W, μ i • a i = ∑ i ∈ W, ν i • a i) : ∀ i ∈ W, μ i = ν i := by
  have h0 : ∑ i : W, (μ i - ν i) • a i = 0 := by
    have : ∑ i ∈ W, (μ i - ν i) • a i = 0 := by
      simp only [sub_smul, Finset.sum_sub_distrib, h, sub_self]
    rwa [← Finset.sum_coe_sort W] at this
  have := Fintype.linearIndependent_iff.mp hind (fun i : W => μ i - ν i) h0
  intro i hi
  exact sub_eq_zero.mp (this ⟨i, hi⟩)

/-- **The Z2 premise** (GMSW §2.4, strategy Z2): releasing a member `s` with `μ_s = 0` leaves `x`
stationary w.r.t. `W ∖ {s}` with the same multipliers. -/
theorem zero_mult_release_stationary {g : V} {a : ι → V} {W : Finset ι} {μ : ι → ℝ}
    (hst : Stationary g a W μ) {s : ι} (hs : s ∈ W) (hμ : μ s = 0) :
    Stationary g a (W.erase s) μ := by
  unfold Stationary at *
  rw [hst, ← Finset.add_sum_erase W _ hs, hμ, zero_smul, zero_add]

/-- **The Z2 premise, uniqueness** (GMSW §2.4: "the multipliers corresponding to the remaining
constraints are unaltered"): any multipliers for `W ∖ {s}` agree with `μ` there. -/
theorem zero_mult_release_unique {g : V} {a : ι → V} {W : Finset ι}
    (hind : LinearIndependent ℝ (fun i : W => a i)) {μ ν : ι → ℝ} (hst : Stationary g a W μ)
    {s : ι} (hs : s ∈ W) (hμ : μ s = 0) (hν : Stationary g a (W.erase s) ν) :
    ∀ i ∈ W.erase s, ν i = μ i := by
  have hind' : LinearIndependent ℝ (fun i : W.erase s => a i) :=
    hind.comp (fun i : W.erase s => (⟨i, Finset.mem_of_mem_erase i.2⟩ : W))
      (fun i j h => Subtype.ext (congrArg (fun z : W => (z : ι)) h))
  have h1 := zero_mult_release_stationary hst hs hμ
  exact multipliers_unique hind' (hν.symm.trans h1)

/-- **GMSW §2.4, case 2**: after deleting a member `s` with `μ_s ≠ 0` (in particular `μ_s < 0`), `x`
is NOT stationary w.r.t. the new working set. -/
theorem not_stationary_after_delete {g : V} {a : ι → V} {W : Finset ι}
    (hind : LinearIndependent ℝ (fun i : W => a i)) {μ : ι → ℝ} (hst : Stationary g a W μ)
    {s : ι} (hs : s ∈ W) (hμ : μ s ≠ 0) : ¬ ∃ ν, Stationary g a (W.erase s) ν := by
  rintro ⟨ν, hν⟩
  -- extend ν by 0 at s and compare representations over W
  set ν' : ι → ℝ := fun i => if i = s then 0 else ν i
  have hν' : ∑ i ∈ W, ν' i • a i = g := by
    rw [← Finset.add_sum_erase W _ hs]
    simp only [ν', ↓reduceIte, zero_smul, zero_add]
    rw [hν]
    refine Finset.sum_congr rfl fun i hi => ?_
    simp [Finset.ne_of_mem_erase hi]
  have := multipliers_unique hind (hst.symm.trans hν'.symm) s hs
  simp [ν'] at this
  exact hμ this

/-! ### (i) Descent after deleting a wrong-signed member -/

/-- The row map `p ↦ (a_iᵀp)_{i ∈ W}` is surjective when the rows are independent; in particular
there is a vector with `a_iᵀy = δ_is`. -/
theorem exists_dual {a : ι → V} {W : Finset ι} (hind : LinearIndependent ℝ (fun i : W => a i))
    (s : ι) : ∃ y : V, ∀ i ∈ W, ⟪a i, y⟫ = if i = s then 1 else 0 := by
  let T : V →ₗ[ℝ] (W → ℝ) :=
    { toFun := fun p i => ⟪a i, p⟫
      map_add' := fun p q => by ext i; simp [inner_add_right]
      map_smul' := fun c p => by ext i; simp [inner_smul_right] }
  set S : Submodule ℝ V := Submodule.span ℝ (Set.range fun i : W => a i)
  have hker : LinearMap.ker T = Sᗮ := by
    ext p
    simp only [LinearMap.mem_ker, Submodule.mem_orthogonal]
    constructor
    · intro hp v hv
      refine Submodule.span_induction (fun w hw => ?_) (by simp) (fun u w _ _ hu hw => ?_)
        (fun c u _ hu => ?_) hv
      · obtain ⟨i, rfl⟩ := hw
        exact congrFun hp i
      · rw [inner_add_left, hu, hw, add_zero]
      · rw [inner_smul_left, hu, mul_zero]
    · intro hp
      ext i
      exact hp _ (Submodule.subset_span ⟨i, rfl⟩)
  have hS : finrank ℝ S = W.card := by rw [finrank_span_eq_card hind]; simp
  have hrange : LinearMap.range T = ⊤ := by
    apply Submodule.eq_top_of_finrank_eq
    have h1 := LinearMap.finrank_range_add_finrank_ker T
    have h2 := Submodule.finrank_add_finrank_orthogonal S
    rw [hker] at h1
    rw [Module.finrank_fintype_fun_eq_card, Fintype.card_coe]
    omega
  have hmem : (fun i : W => if (i : ι) = s then (1 : ℝ) else 0) ∈ LinearMap.range T := by
    rw [hrange]; trivial
  obtain ⟨y, hy⟩ := hmem
  exact ⟨y, fun i hi => congrFun hy ⟨i, hi⟩⟩

/-- **The release direction exists** (GMSW §2.4: "The full rank of the working set guarantees that
the equations `Ap = γe_s` are compatible"): a `p` on the face of `W ∖ {s}` with `a_sᵀp = 1`. -/
theorem exists_release_dir {a : ι → V} {W : Finset ι} (hind : LinearIndependent ℝ (fun i : W => a i))
    {s : ι} (hs : s ∈ W) : ∃ p ∈ rowNull a (W.erase s), ⟪a s, p⟫ = 1 := by
  obtain ⟨y, hy⟩ := exists_dual hind s
  refine ⟨y, fun i hi => ?_, by simpa using hy s hs⟩
  simp [hy i (Finset.mem_of_mem_erase hi), Finset.ne_of_mem_erase hi]

/-- **GMSW §2.4, descent after a wrong-signed deletion**: at a stationary point with `μ_s < 0`,
every `p` on the face of `W ∖ {s}` has `gᵀp = μ_s a_sᵀp`; so `a_sᵀp > 0` gives `gᵀp < 0`. -/
theorem release_slope {g : V} {a : ι → V} {W : Finset ι} {μ : ι → ℝ} (hst : Stationary g a W μ)
    {s : ι} (hs : s ∈ W) {p : V} (hp : p ∈ rowNull a (W.erase s)) :
    ⟪g, p⟫ = μ s * ⟪a s, p⟫ := by
  rw [hst, sum_inner, ← Finset.add_sum_erase W _ hs, inner_smul_left]
  rw [Finset.sum_eq_zero fun i hi => by rw [inner_smul_left, hp i hi, mul_zero]]
  simp

/-- **(i) Descent along the released direction** (GMSW §2.4): for the QP objective, at a point `x`
stationary w.r.t. `W` with `μ_s < 0`, and any `p` on the face of `W ∖ {s}` with `a_sᵀp > 0`: there is
`ᾱ > 0` such that for every `0 < α < ᾱ`, `q(x + αp) < q(x)`, every other working row keeps its value,
and row `s` strictly increases (the step moves strictly off `s`, onto its feasible side). Proved
(statement under review). -/
theorem delete_descent_step {P : QProb V ι} [Fintype ι] (hH : P.H.IsSymmetric) {x : V}
    {W : Finset ι} {μ : ι → ℝ} (hst : Stationary (P.grad x) P.a W μ) {s : ι} (hs : s ∈ W)
    (hneg : μ s < 0) {p : V} (hp : p ∈ rowNull P.a (W.erase s)) (hoff : 0 < ⟪P.a s, p⟫) :
    ∃ ᾱ : ℝ, 0 < ᾱ ∧ ∀ α : ℝ, 0 < α → α < ᾱ →
      P.q (x + α • p) < P.q x ∧
      (∀ i ∈ W.erase s, ⟪P.a i, x + α • p⟫ = ⟪P.a i, x⟫) ∧
      ⟪P.a s, x⟫ < ⟪P.a s, x + α • p⟫ := by
  have hg : ⟪P.grad x, p⟫ < 0 := by
    rw [release_slope hst hs hp]; exact mul_neg_of_neg_of_pos hneg hoff
  set γ := ⟪P.grad x, p⟫
  set κ := ⟪p, P.H p⟫
  refine ⟨-2 * γ / (|κ| + 1), div_pos (by linarith) (by positivity),
    fun α hα hαb => ⟨?_, fun i hi => ?_, ?_⟩⟩
  · have hch := QProb.q_add_smul_sub hH x p α
    have hb : α * (|κ| + 1) < -2 * γ := by rwa [lt_div_iff₀ (by positivity)] at hαb
    have hk : κ ≤ |κ| := le_abs_self κ
    have : α * γ + 1 / 2 * α ^ 2 * κ < 0 := by nlinarith
    linarith
  · rw [inner_add_right, inner_smul_right, hp i hi, mul_zero, add_zero]
  · rw [inner_add_right, inner_smul_right]
    linarith [mul_pos hα hoff]

/-! ### (ii) The inertia invariant under the full guard -/

/-- Deleting one row enlarges the face by at most one dimension. -/
theorem finrank_rowNull_erase_le (a : ι → V) (W : Finset ι) (s : ι) (hs : s ∈ W) :
    finrank ℝ (rowNull a (W.erase s)) ≤ finrank ℝ (rowNull a W) + 1 := by
  set K : Submodule ℝ V := LinearMap.ker (innerₗ V (a s))
  have hinf : rowNull a (W.erase s) ⊓ K = rowNull a W := by
    ext k
    simp only [Submodule.mem_inf, mem_rowNull, K, LinearMap.mem_ker, innerₗ_apply_apply]
    constructor
    · rintro ⟨h1, h2⟩ i hi
      by_cases his : i = s
      · rw [his]; exact h2
      · exact h1 i (Finset.mem_erase.mpr ⟨his, hi⟩)
    · intro h
      exact ⟨fun i hi => h i (Finset.mem_of_mem_erase hi), h s hs⟩
  have h1 := Submodule.finrank_sup_add_finrank_inf_eq (rowNull a (W.erase s)) K
  rw [hinf] at h1
  have h2 : finrank ℝ ↥(rowNull a (W.erase s) ⊔ K) ≤ finrank ℝ V := Submodule.finrank_le _
  have h3 : finrank ℝ (LinearMap.range (innerₗ V (a s))) + finrank ℝ K = finrank ℝ V :=
    LinearMap.finrank_range_add_finrank_ker (innerₗ V (a s))
  have h4 : finrank ℝ (LinearMap.range (innerₗ V (a s))) ≤ 1 := by
    have := Submodule.finrank_le (LinearMap.range (innerₗ V (a s)))
    simpa using this
  omega

/-- **(ii) The full deletion guard preserves INV-H** (GMSW §2.4 "a constraint can be deleted only at a
minimizer", Lemma 3.2; T-CC §6 item 8; the second-order half is `Rep.delete`): from a REP state whose
null space is the face of `W`, with nothing carried (`N = R`, the reduced Hessian positive definite),
`x` stationary w.r.t. `W` and `μ_s < 0` for a member `s` (the design deletes only inequality
members; the theorem does not need that), deleting `s`
1. gives a REP state on the face of `W ∖ {s}` — so INV-H holds after the deletion;
2. leaves `x` non-stationary w.r.t. `W ∖ {s}`;
3. and admits a release direction along which a short step strictly decreases `q`, stays on the other
   working rows and moves strictly off `s`.
Proved (statement under review). -/
theorem delete_full_guard {P : QProb V ι} [Fintype ι] (hH : P.H.IsSymmetric) {x : V}
    {W : Finset ι} (hind : LinearIndependent ℝ (fun i : W => P.a i)) {μ : ι → ℝ}
    (st : Rep (opForm P.H)) (hN : st.N = rowNull P.a W) (hguard : st.N = st.R)
    (hst : Stationary (P.grad x) P.a W μ) {s : ι} (hs : s ∈ W) (hneg : μ s < 0) :
    (∃ st' : Rep (opForm P.H), st'.N = rowNull P.a (W.erase s) ∧
        AtMostOneNonpos (opForm P.H) st'.N) ∧
    (¬ ∃ ν, Stationary (P.grad x) P.a (W.erase s) ν) ∧
    (∃ p ∈ rowNull P.a (W.erase s), 0 < ⟪P.a s, p⟫ ∧ ⟪P.grad x, p⟫ < 0 ∧
      ∃ ᾱ : ℝ, 0 < ᾱ ∧ ∀ α : ℝ, 0 < α → α < ᾱ →
        P.q (x + α • p) < P.q x ∧
        (∀ i ∈ W.erase s, ⟪P.a i, x + α • p⟫ = ⟪P.a i, x⟫) ∧
        ⟪P.a s, x⟫ < ⟪P.a s, x + α • p⟫) := by
  refine ⟨?_, not_stationary_after_delete hind hst hs hneg.ne, ?_⟩
  · have hle : st.N ≤ rowNull P.a (W.erase s) := by
      rw [hN]; intro k hk i hi; exact hk i (Finset.mem_of_mem_erase hi)
    have hdim : finrank ℝ (rowNull P.a (W.erase s)) ≤ finrank ℝ st.N + 1 := by
      rw [hN]; exact finrank_rowNull_erase_le P.a W s hs
    exact ⟨st.delete hguard _ hle hdim, rfl, (st.delete hguard _ hle hdim).invH⟩
  · obtain ⟨p, hp, hp1⟩ := exists_release_dir hind hs
    have hoff : 0 < ⟪P.a s, p⟫ := by rw [hp1]; exact one_pos
    refine ⟨p, hp, hoff, ?_, delete_descent_step hH hst hs hneg hp hoff⟩
    rw [release_slope hst hs hp]; exact mul_neg_of_neg_of_pos hneg hoff

end QpKernelProofs

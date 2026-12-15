import Mathlib

/-!
# T8: the inertia invariant INV-H (design rev8 §5.5 "Representation REP and INV-H"; §11 item T8)

Linear-algebra core of rev8's inertia control, in exact arithmetic. Classical source: Gill, Murray,
Saunders & Wright, "Inertia-controlling methods for general quadratic programming", SIAM Review 33
(1991) (GMSW), §2.4 and Lemma 3.2 ("a constraint can be deleted only at a minimizer"), as verified in
the rev8 source check (row 5). Nothing of GMSW is reproduced here; only section/lemma numbers are cited.

## The statements

* §11 T8(a): if a form is positive definite on a hyperplane of `N`, every subspace of `N` on which it is
  non-positive has dimension at most 1 (`atMostOneNonpos_of_posDef_hyperplane`). T8(b): that property
  passes to subspaces (`AtMostOneNonpos.mono`).
* T8(c): REP (rev8 §5.5) — `N = span(Z_R) ⊕ [span(z_c)]` with the form positive definite on
  `R = span(Z_R)` and at most one carried column — is preserved by each ABSTRACT null-space
  transition modelled here (not by the concrete TQ/Cholesky updates, which are not modelled, and
  without a formal transition-system reachability theorem): deletion with nothing
  carried (`Rep.delete`), any addition, including the add while a direction is carried
  (`Rep.add`, with `R' = R ∩ N'`), re-imposing the carried direction as a temporary constraint
  (`Rep.reimpose`), and appending a certified-positive conjugate direction (`Rep.append`). REP implies
  INV-H (`Rep.invH`).
* The guard is necessary: deleting while a direction is carried can break INV-H
  (`delete_while_carried_breaks_invH`).
* The link to eigenvalues: for a symmetric operator `T`, "at most one non-positive eigenvalue
  (with multiplicity)" is EQUIVALENT to "every non-positive subspace has dimension ≤ 1"
  (`card_nonpos_eigenvalues_le_one_iff`), and the reduced Hessian on `N` — the compression
  `P_N H|_N`, whose matrix in an orthonormal basis `Z` of `N` is `ZᵀHZ` — has at most one non-positive
  eigenvalue iff the `H`-form satisfies the subspace property on `N` (`invH_iff_reducedHessian`).

## Encoding

* The form is a bilinear form `B : LinearMap.BilinForm ℝ V` (`B x y = xᵀHy`); INV-H is stated on
  subspaces (`Submodule ℝ V`) and dimensions (`Module.finrank`), which is basis-free and is how rev8's
  proof argues. Symmetry of `B` is assumed only where it is used (`Rep.append`).
* Working sets are represented only through the null space `N(s)` they define: adding a constraint
  gives `N' ≤ N`, deleting one gives `N ≤ N'` with `dim N' ≤ dim N + 1`. Which row is added or deleted,
  and the TQ factor itself, are abstracted away; the guard "delete only when nothing is carried" is
  `N = R`.
* Eigenvalues come from Mathlib's spectral theorem for a symmetric operator on a finite-dimensional
  real inner-product space (`LinearMap.IsSymmetric.eigenvalues`), counted with multiplicity as the
  number of indices `i` with `λ_i ≤ 0`.
-/

namespace QpKernelProofs

open Module

set_option linter.unusedSectionVars false

section Abstract

variable {V : Type*} [AddCommGroup V] [Module ℝ V] [FiniteDimensional ℝ V]
variable (B : LinearMap.BilinForm ℝ V)

/-- The form is non-positive on `U`: `uᵀHu ≤ 0` for all `u ∈ U`. -/
def NonPosOn (U : Submodule ℝ V) : Prop := ∀ u ∈ U, B u u ≤ 0

/-- The form is positive definite on `W`. -/
def PosDefOn (W : Submodule ℝ V) : Prop := ∀ w ∈ W, w ≠ 0 → 0 < B w w

/-- **INV-H** in subspace form (rev8 §5.5): every subspace of `N` on which the form is non-positive
has dimension at most 1. -/
def AtMostOneNonpos (N : Submodule ℝ V) : Prop :=
  ∀ U ≤ N, NonPosOn B U → finrank ℝ U ≤ 1

variable {B}

theorem PosDefOn.mono {W W' : Submodule ℝ V} (h : PosDefOn B W) (hle : W' ≤ W) : PosDefOn B W' :=
  fun w hw hne => h w (hle hw) hne

/-- A non-positive subspace meets a positive definite one only in `0`. -/
theorem nonPos_inf_posDef {U W : Submodule ℝ V} (hU : NonPosOn B U) (hW : PosDefOn B W) :
    U ⊓ W = ⊥ := by
  rw [eq_bot_iff]
  intro x hx
  rw [Submodule.mem_bot]
  by_contra hne
  have h1 := hU x hx.1
  have h2 := hW x hx.2 hne
  linarith

/-- **T8(a)** (rev8 §5.5, proof of INV-H (a); §11 T8(a)): if the form is positive definite on `W ≤ N`
and `dim N ≤ dim W + 1` (a hyperplane, or `W = N`), every non-positive subspace of `N` has dimension at
most 1. Proved (statement under review). -/
theorem atMostOneNonpos_of_posDef_hyperplane {N W : Submodule ℝ V} (hW : PosDefOn B W) (hWN : W ≤ N)
    (hdim : finrank ℝ N ≤ finrank ℝ W + 1) : AtMostOneNonpos B N := by
  intro U hUN hU
  have h0 := nonPos_inf_posDef hU hW
  have h1 := Submodule.finrank_sup_add_finrank_inf_eq U W
  rw [h0, finrank_bot] at h1
  have h2 : finrank ℝ ↥(U ⊔ W) ≤ finrank ℝ N := Submodule.finrank_mono (sup_le hUN hWN)
  omega

/-- **T8(b)** (rev8 §5.5, proof of INV-H (b)): the property passes to subspaces. -/
theorem AtMostOneNonpos.mono {N N' : Submodule ℝ V} (h : AtMostOneNonpos B N) (hle : N' ≤ N) :
    AtMostOneNonpos B N' :=
  fun U hU hnp => h U (hU.trans hle) hnp

/-- On a positive definite subspace the only non-positive subspace is `0`. -/
theorem atMostOneNonpos_of_posDef {N : Submodule ℝ V} (h : PosDefOn B N) : AtMostOneNonpos B N :=
  atMostOneNonpos_of_posDef_hyperplane h le_rfl (Nat.le_succ _)

/-! ### REP and its transitions (rev8 §5.5; §11 T8(c)) -/

variable (B) in
/-- **REP** (rev8 §5.5): the null space `N = N(s)` and the factored part `R = span(Z_R) ≤ N`, the form
positive definite on `R` (`R_Z` is a Cholesky factor of `Z_RᵀHZ_R`), and at most one carried column:
`dim N ≤ dim R + 1`. A direction is carried iff `R ≠ N`. -/
structure Rep where
  N : Submodule ℝ V
  R : Submodule ℝ V
  hRN : R ≤ N
  hR : PosDefOn B R
  hdim : finrank ℝ N ≤ finrank ℝ R + 1

/-- **REP ⇒ INV-H** (rev8 §5.5). -/
theorem Rep.invH (s : Rep B) : AtMostOneNonpos B s.N :=
  atMostOneNonpos_of_posDef_hyperplane s.hR s.hRN s.hdim

/-- **Deletion** (rev8 §5.5 IC3: "a constraint is deleted only when no direction is carried"): from a
state with nothing carried (`N = R`), deleting one constraint enlarges the null space by at most one
dimension; REP holds with the same factored part. The guard `N = R` models only the second-order
half of GMSW's "delete only at a minimizer" (positive definiteness, nothing carried); the
stationarity/multiplier half is not modelled. Proved (statement under review). -/
def Rep.delete (s : Rep B) (hguard : s.N = s.R) (N' : Submodule ℝ V) (hle : s.N ≤ N')
    (hdim : finrank ℝ N' ≤ finrank ℝ s.N + 1) : Rep B where
  N := N'
  R := s.R
  hRN := s.hRN.trans hle
  hR := s.hR
  hdim := by rw [← hguard]; exact hdim

/-- **Addition** (rev8 §5.5 IC2 and IC4 case 1, "any addition: `N' ⊂ N`"): for ANY `N' ≤ N`, REP holds
with factored part `R ∩ N'` — the columns of `Z_R` that stay inside the old `span(Z_R)` — whether or not
a direction was carried. Proved (statement under review). -/
def Rep.add (s : Rep B) (N' : Submodule ℝ V) (hle : N' ≤ s.N) : Rep B where
  N := N'
  R := s.R ⊓ N'
  hRN := inf_le_right
  hR := s.hR.mono inf_le_left
  hdim := by
    have h1 := Submodule.finrank_sup_add_finrank_inf_eq s.R N'
    have h2 : finrank ℝ ↥(s.R ⊔ N') ≤ finrank ℝ s.N :=
      Submodule.finrank_mono (sup_le s.hRN hle)
    have h3 := s.hdim
    omega

/-- **Re-imposing the carried direction** as a temporary constraint (rev8 §5.5 IC4 case 4):
`N' = span(Z_R)`, positive definite, nothing carried. -/
def Rep.reimpose (s : Rep B) : Rep B := s.add s.R s.hRN

theorem Rep.reimpose_N (s : Rep B) : s.reimpose.N = s.R := rfl

theorem Rep.reimpose_noCarry (s : Rep B) : s.reimpose.N = s.reimpose.R := by
  show s.R = s.R ⊓ s.R
  exact inf_idem _ |>.symm

/-- **Append** (rev8 §5.5 IC4 case 2, "append `(w, √κ)` to `R_Z`"): if the form is symmetric, positive
definite on `R`, and `d` is `H`-conjugate to `R` (`Z_RᵀHd = 0`) with `κ = dᵀHd > 0`, the form is
positive definite on `R + span{d}`; so for `N ≤ R + span{d}` nothing is carried any more.
Proved (statement under review). -/
theorem posDefOn_sup_conj (hB : B.IsSymm) {R : Submodule ℝ V} (hR : PosDefOn B R) (d : V)
    (hconj : ∀ r ∈ R, B r d = 0) (hκ : 0 < B d d) : PosDefOn B (R ⊔ Submodule.span ℝ {d}) := by
  intro x hx hne
  obtain ⟨r, hr, y, hy, rfl⟩ := Submodule.mem_sup.mp hx
  obtain ⟨t, rfl⟩ := Submodule.mem_span_singleton.mp hy
  have hdr : B d r = 0 := by rw [← hB.eq]; exact hconj r hr
  have hexp : B (r + t • d) (r + t • d) = B r r + t ^ 2 * B d d := by
    simp only [map_add, map_smul, LinearMap.add_apply, LinearMap.smul_apply, smul_eq_mul,
      hconj r hr, hdr]
    ring
  rw [hexp]
  by_cases hr0 : r = 0
  · subst hr0
    have ht : t ≠ 0 := by rintro rfl; simp at hne
    have : 0 < t ^ 2 := by positivity
    simp only [map_zero, zero_add]
    positivity
  · have h1 := hR r hr hr0
    have : 0 ≤ t ^ 2 * B d d := by positivity
    linarith

def Rep.append (s : Rep B) (hB : B.IsSymm) (d : V) (hconj : ∀ r ∈ s.R, B r d = 0)
    (hκ : 0 < B d d) (hN : s.N ≤ s.R ⊔ Submodule.span ℝ {d}) : Rep B where
  N := s.N
  R := s.N
  hRN := le_rfl
  hR := (posDefOn_sup_conj hB s.hR d hconj hκ).mono hN
  hdim := Nat.le_succ _

/-- **INV-H after a deletion followed by an addition** (§11 T8(c)), one representative composition.
Each rule above returns a `Rep`, so any finite composition of them satisfies INV-H by `Rep.invH`; that
general statement is informal here — no transition-system reachability theorem is stated. -/
theorem invH_after_delete_then_add (s : Rep B) (hguard : s.N = s.R) (N' : Submodule ℝ V)
    (hle : s.N ≤ N') (hdim : finrank ℝ N' ≤ finrank ℝ s.N + 1) (N'' : Submodule ℝ V)
    (hle' : N'' ≤ N') : AtMostOneNonpos B N'' :=
  ((s.delete hguard N' hle hdim).add N'' hle').invH

end Abstract

/-! ### The guard is necessary -/

/-- **Deleting while a direction is carried breaks INV-H.** In `ℝ²` with `H = −I`: `N = span{e₀}`,
`R = 0` (one carried direction, REP holds); deleting one more constraint gives `N' = ℝ²`, on which `H`
is non-positive in two dimensions. -/
theorem delete_while_carried_breaks_invH :
    let B : LinearMap.BilinForm ℝ (Fin 2 → ℝ) := -Matrix.toBilin' (1 : Matrix (Fin 2) (Fin 2) ℝ)
    let N : Submodule ℝ (Fin 2 → ℝ) := Submodule.span ℝ {Pi.single 0 1}
    PosDefOn B ⊥ ∧ ⊥ ≤ N ∧ finrank ℝ N ≤ finrank ℝ (⊥ : Submodule ℝ (Fin 2 → ℝ)) + 1 ∧
      N ≤ ⊤ ∧ finrank ℝ (⊤ : Submodule ℝ (Fin 2 → ℝ)) = finrank ℝ N + 1 ∧
      ¬ AtMostOneNonpos B ⊤ := by
  intro B N
  have hN : finrank ℝ N = 1 := finrank_span_singleton (by
    intro h; have := congrFun h 0; simp at this)
  refine ⟨fun w hw hne => absurd ((Submodule.mem_bot ℝ).mp hw) hne, bot_le, ?_, le_top, ?_, ?_⟩
  · rw [hN, finrank_bot]
  · rw [finrank_top, hN, Module.finrank_fin_fun]
  · intro h
    have h2 := h ⊤ le_rfl (fun u _ => by
      simp only [B, LinearMap.neg_apply, Matrix.toBilin'_apply', Matrix.one_mulVec]
      simp only [neg_nonpos]
      exact Finset.sum_nonneg fun i _ => mul_self_nonneg (u i))
    rw [finrank_top, Module.finrank_fin_fun] at h2
    omega

/-! ### The link to eigenvalues (INV-H as rev8 words it) -/

section Spectral

variable {W : Type*} [NormedAddCommGroup W] [InnerProductSpace ℝ W] [FiniteDimensional ℝ W]

/-- The form `x ↦ ⟪x, T y⟫` of an operator. -/
noncomputable def opForm (T : W →ₗ[ℝ] W) : LinearMap.BilinForm ℝ W := (innerₗ W).compl₂ T

theorem opForm_apply (T : W →ₗ[ℝ] W) (x y : W) : opForm T x y = inner ℝ x (T y) := rfl

variable {T : W →ₗ[ℝ] W} (hT : T.IsSymmetric) {n : ℕ} (hn : finrank ℝ W = n)

/-- `xᵀTx = Σ λ_i ⟨b_i, x⟩²` in the eigenvector basis. -/
theorem opForm_self_eq_sum (x : W) :
    opForm T x x = ∑ i, hT.eigenvalues hn i * (inner ℝ (hT.eigenvectorBasis hn i) x) ^ 2 := by
  set b := hT.eigenvectorBasis hn
  rw [opForm_apply, ← b.sum_inner_mul_inner x (T x)]
  refine Finset.sum_congr rfl fun i _ => ?_
  have h1 : inner ℝ (b i) (T x) = hT.eigenvalues hn i * inner ℝ (b i) x := by
    rw [← b.repr_apply_apply, ← b.repr_apply_apply]
    exact hT.eigenvectorBasis_apply_self_apply hn x i
  rw [h1, real_inner_comm x (b i)]
  ring

/-- The span of the eigenvectors with index in a set `S`. -/
noncomputable def eigSpan (S : Finset (Fin n)) : Submodule ℝ W :=
  Submodule.span ℝ (Set.range fun i : S => hT.eigenvectorBasis hn i)

theorem inner_eq_zero_of_mem_eigSpan {S : Finset (Fin n)} {x : W} (hx : x ∈ eigSpan hT hn S)
    {j : Fin n} (hj : j ∉ S) : inner ℝ (hT.eigenvectorBasis hn j) x = 0 := by
  set b := hT.eigenvectorBasis hn
  induction hx using Submodule.span_induction with
  | mem y hy =>
    obtain ⟨⟨i, hi⟩, rfl⟩ := hy
    have hij : j ≠ i := fun h => hj (h ▸ hi)
    exact b.orthonormal.2 hij
  | zero => simp
  | add y z _ _ hy hz => rw [inner_add_right, hy, hz, add_zero]
  | smul c y _ hy => rw [inner_smul_right, hy, mul_zero]

theorem finrank_eigSpan (S : Finset (Fin n)) : finrank ℝ (eigSpan hT hn S) = S.card := by
  have hli : LinearIndependent ℝ (fun i : S => hT.eigenvectorBasis hn i) :=
    (hT.eigenvectorBasis hn).orthonormal.linearIndependent.comp _ Subtype.val_injective
  rw [eigSpan, finrank_span_eq_card hli, Fintype.card_coe]

theorem eq_zero_of_inner_basis {x : W} (h : ∀ i, inner ℝ (hT.eigenvectorBasis hn i) x = 0) :
    x = 0 := by
  rw [← (hT.eigenvectorBasis hn).sum_repr' x]
  simp [h]

/-- The indices of the non-positive eigenvalues. -/
noncomputable def nonposIdx : Finset (Fin n) := Finset.univ.filter fun i => hT.eigenvalues hn i ≤ 0

/-- **INV-H, eigenvalue form ⇔ subspace form.** For a symmetric operator `T`, the number of
non-positive eigenvalues (with multiplicity) is at most one iff every subspace on which `xᵀTx ≤ 0`
has dimension at most one. Proved (statement under review). -/
theorem card_nonpos_eigenvalues_le_one_iff :
    (nonposIdx hT hn).card ≤ 1 ↔ AtMostOneNonpos (opForm T) ⊤ := by
  constructor
  · intro hcard
    -- the eigenvectors of positive eigenvalues span a positive definite subspace of codim ≤ 1
    set S := nonposIdx hT hn
    have hpd : PosDefOn (opForm T) (eigSpan hT hn Sᶜ) := by
      intro x hx hne
      rw [opForm_self_eq_sum hT hn]
      have hzero : ∀ j ∈ S, inner ℝ (hT.eigenvectorBasis hn j) x = 0 := fun j hj =>
        inner_eq_zero_of_mem_eigSpan hT hn hx (by simpa using hj)
      obtain ⟨k, hk⟩ : ∃ k, inner ℝ (hT.eigenvectorBasis hn k) x ≠ 0 := by
        by_contra hall
        push Not at hall
        exact hne (eq_zero_of_inner_basis hT hn hall)
      have hkS : k ∉ S := fun h => hk (hzero k h)
      have hpos : ∀ i ∉ S, 0 < hT.eigenvalues hn i := fun i hi => by
        simpa [S, nonposIdx] using hi
      refine Finset.sum_pos' ?_ ⟨k, Finset.mem_univ _, ?_⟩
      · intro i _
        by_cases hi : i ∈ S
        · rw [hzero i hi]; simp
        · exact mul_nonneg (hpos i hi).le (sq_nonneg _)
      · exact mul_pos (hpos k hkS) (lt_of_le_of_ne (sq_nonneg _) (Ne.symm (pow_ne_zero 2 hk)))
    refine atMostOneNonpos_of_posDef_hyperplane hpd le_top ?_
    rw [finrank_top, finrank_eigSpan, Finset.card_compl, Fintype.card_fin, hn]
    omega
  · intro h
    have hnp : NonPosOn (opForm T) (eigSpan hT hn (nonposIdx hT hn)) := by
      intro x hx
      rw [opForm_self_eq_sum hT hn]
      apply Finset.sum_nonpos fun i _ => ?_
      by_cases hi : i ∈ nonposIdx hT hn
      · have : hT.eigenvalues hn i ≤ 0 := by simpa [nonposIdx] using hi
        exact mul_nonpos_of_nonpos_of_nonneg this (sq_nonneg _)
      · rw [inner_eq_zero_of_mem_eigSpan hT hn hx hi]; simp
    have := h _ le_top hnp
    rwa [finrank_eigSpan] at this

end Spectral

/-! ### The reduced Hessian on `N(s)` -/

section Reduced

variable {V : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]

/-- The reduced Hessian on `N`: the compression `P_N H|_N` (its matrix in an orthonormal basis `Z` of
`N` is `ZᵀHZ`, rev8 §5.5). -/
noncomputable def reducedHessian (H : V →ₗ[ℝ] V) (N : Submodule ℝ V) : N →ₗ[ℝ] N :=
  (N.orthogonalProjectionOnto : V →ₗ[ℝ] N) ∘ₗ H ∘ₗ N.subtype

theorem reducedHessian_isSymmetric {H : V →ₗ[ℝ] V} (hH : H.IsSymmetric) (N : Submodule ℝ V) :
    (reducedHessian H N).IsSymmetric := by
  intro x y
  simp only [reducedHessian, LinearMap.coe_comp, Function.comp_apply, Submodule.coe_subtype,
    ContinuousLinearMap.coe_coe]
  rw [Submodule.inner_orthogonalProjectionOnto_eq_of_mem_right,
    Submodule.inner_orthogonalProjectionOnto_eq_of_mem_left]
  exact hH x y

theorem opForm_reducedHessian (H : V →ₗ[ℝ] V) (N : Submodule ℝ V) (x : N) :
    opForm (reducedHessian H N) x x = opForm H x x := by
  simp only [opForm_apply, reducedHessian, LinearMap.coe_comp, Function.comp_apply,
    Submodule.coe_subtype, ContinuousLinearMap.coe_coe,
    Submodule.inner_orthogonalProjectionOnto_eq_of_mem_left]

/-- Subspace form on `N` inside `V` ⇔ subspace form on all of `N` for the reduced Hessian. -/
theorem atMostOneNonpos_reduced_iff (H : V →ₗ[ℝ] V) (N : Submodule ℝ V) :
    AtMostOneNonpos (opForm (reducedHessian H N)) ⊤ ↔ AtMostOneNonpos (opForm H) N := by
  constructor
  · intro h U hUN hU
    have hmap : (U.comap N.subtype).map N.subtype = U :=
      Submodule.map_comap_eq_of_le (by rwa [Submodule.range_subtype])
    have hfr : finrank ℝ (U.comap N.subtype) = finrank ℝ U := by
      have e := (Submodule.equivMapOfInjective _ N.injective_subtype (U.comap N.subtype)).finrank_eq
      rw [hmap] at e
      exact e
    rw [← hfr]
    refine h _ le_top fun u hu => ?_
    rw [opForm_reducedHessian]
    exact hU _ hu
  · intro h U' _ hU'
    have hfr := (Submodule.equivMapOfInjective _ N.injective_subtype U').finrank_eq
    rw [hfr]
    refine h _ (by rintro _ ⟨u, _, rfl⟩; exact u.2) ?_
    rintro _ ⟨u, hu, rfl⟩
    show opForm H (u : V) (u : V) ≤ 0
    rw [← opForm_reducedHessian]
    exact hU' u hu

/-- **INV-H as rev8 states it** (§5.5): the reduced Hessian on `N(s)` has at most one non-positive
eigenvalue ⇔ the subspace property for `H` on `N(s)`. Combined with `Rep.invH` and the transition
rules, every REP state reached by the rules has a reduced Hessian with at most one non-positive
eigenvalue. Proved (statement under review). -/
theorem invH_iff_reducedHessian {H : V →ₗ[ℝ] V} (hH : H.IsSymmetric) (N : Submodule ℝ V) {n : ℕ}
    (hn : finrank ℝ N = n) :
    (nonposIdx (reducedHessian_isSymmetric hH N) hn).card ≤ 1 ↔ AtMostOneNonpos (opForm H) N :=
  (card_nonpos_eigenvalues_le_one_iff _ hn).trans (atMostOneNonpos_reduced_iff H N)

/-- **INV-H for a REP state, eigenvalue form** (rev8 §5.5): if `(N, R)` satisfies REP for the
`H`-form, the reduced Hessian on `N` has at most one non-positive eigenvalue. -/
theorem Rep.reducedHessian_nonpos_le_one {H : V →ₗ[ℝ] V} (hH : H.IsSymmetric) (s : Rep (opForm H))
    {n : ℕ} (hn : finrank ℝ s.N = n) :
    (nonposIdx (reducedHessian_isSymmetric hH s.N) hn).card ≤ 1 :=
  (invH_iff_reducedHessian hH s.N hn).2 s.invH

end Reduced

end QpKernelProofs

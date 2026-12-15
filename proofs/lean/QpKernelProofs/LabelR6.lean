import QpKernelProofs.TerminalOptimality

/-!
# 10f. The 0.2.0 RELEASE labeller `QpSecondOrder` (r6 spec §1)

This file models the r6 release labeller, which the release documentation cites; `Label.lean` keeps
the r5 DESIGN labeller. Spec (r6 §1, as given by the lead): `QpSecondOrder ∈ {kCertified, kConvex,
kIndicated, kUnverified}`, ONE primary evidence class reported by the precedence
`kCertified > kConvex > kIndicated > kUnverified`. Only `kCertified` claims anything about the
returned point; `kConvex` classifies the Hessian and `kIndicated` a factorization read, and either
may appear on a `kInexact` answer, so neither implies first-order optimality.

* `kCertified`: a proof (outward-rounded or exact) that the returned point is a local minimizer of
  the QP as perturbed by the reported tolerances. **No 0.2.0 producer** exists; the claim is
  modelled under a verifier-soundness hypothesis.
* `kConvex`: `H` ESTABLISHED positive semidefinite on `ℝⁿ` by the stated basis; the one 0.2.0 basis is
  `kStructural`: every stored off-diagonal entry exactly `0.0` and every diagonal entry `≥ 0` (exact
  comparisons; a NaN entry fails — NaN is not a real, so here every stored entry is a real number).
* `kIndicated`: the inertia read of ONE factorization agreed with the positive-definite reduced
  Hessian count (no perturbed pivot). The claim is only that the read agreed.
* `kUnverified`: the default; no claim.
* A declaration (`hessian_known_convex`) contributes NOTHING to the label; it sets only the
  diagnostic flag `hessian_declared_convex`.

Results (proved, statements under review): `labelR6_sound` (per-label claims), `structural_psd`,
`convex_kkt_globalMin`, and the negative results: `indicated_not_localMin_vacuous` (vacuous agreement
on a face with no free variable and no row), `indicated_not_localMin_weak` (a non-vacuous agreement
with a weakly active constraint), `declaration_irrelevant`, `optimal_declared_unverified`.
-/

namespace QpKernelProofs

open scoped RealInnerProductSpace

set_option linter.unusedSectionVars false

/-- The release label (r6 §1). -/
inductive QpSecondOrder
  | certified
  | convex
  | indicated
  | unverified
  deriving DecidableEq

/-- The `kStructural` basis: every off-diagonal entry exactly `0`, every diagonal entry `≥ 0`. -/
def Structural {n : ℕ} (Hm : Matrix (Fin n) (Fin n) ℝ) : Prop :=
  (∀ i j, i ≠ j → Hm i j = 0) ∧ ∀ i, 0 ≤ Hm i i

/-- The evidence the labeller reads: a `kCertified` proof verdict (no 0.2.0 producer), the stored
Hessian, the single inertia read's agreement, and the caller's declaration. -/
structure R6Evidence (n : ℕ) where
  certProof : Bool
  Hm : Matrix (Fin n) (Fin n) ℝ
  indicatedRead : Bool
  declared : Bool

open Classical in
/-- The precedence `kCertified > kConvex > kIndicated > kUnverified`; the declaration is not read. -/
noncomputable def labelR6 {n : ℕ} (ev : R6Evidence n) : QpSecondOrder :=
  if ev.certProof then .certified
  else if Structural ev.Hm then .convex
  else if ev.indicatedRead then .indicated
  else .unverified

/-- The diagnostic flag `hessian_declared_convex`. -/
def declaredFlag {n : ℕ} (ev : R6Evidence n) : Bool := ev.declared


theorem structural_mulVec {n : ℕ} {Hm : Matrix (Fin n) (Fin n) ℝ} (h : Structural Hm)
    (u : Fin n → ℝ) (i : Fin n) : Hm.mulVec u i = Hm i i * u i := by
  simp only [Matrix.mulVec, dotProduct]
  rw [Finset.sum_eq_single i (fun j _ hj => by rw [h.1 i j (Ne.symm hj), zero_mul]) (by simp)]

theorem structural_inner {n : ℕ} {Hm : Matrix (Fin n) (Fin n) ℝ} (h : Structural Hm)
    (p q : EuclideanSpace ℝ (Fin n)) :
    ⟪p, Matrix.toEuclideanLin Hm q⟫ = ∑ i, Hm i i * (p i * q i) := by
  simp only [Matrix.toEuclideanLin, PiLp.inner_apply]
  simp [structural_mulVec h]
  exact Finset.sum_congr rfl fun i _ => by ring

/-- **`kStructural` ⇒ `H ⪰ 0` on `ℝⁿ`**. -/
theorem structural_psd {n : ℕ} {Hm : Matrix (Fin n) (Fin n) ℝ} (h : Structural Hm)
    (p : EuclideanSpace ℝ (Fin n)) : 0 ≤ ⟪p, Matrix.toEuclideanLin Hm p⟫ := by
  rw [structural_inner h]
  exact Finset.sum_nonneg fun i _ => mul_nonneg (h.2 i) (mul_self_nonneg _)

theorem structural_symm {n : ℕ} {Hm : Matrix (Fin n) (Fin n) ℝ} (h : Structural Hm) :
    (Matrix.toEuclideanLin Hm).IsSymmetric := by
  intro u v
  rw [real_inner_comm, structural_inner h, structural_inner h]
  exact Finset.sum_congr rfl fun i _ => by ring

/-- **`kConvex` + first-order point ⇒ global minimizer**: for ANY QP whose Hessian is a structural
`H`, every KKT point is a global minimizer. -/
theorem convex_kkt_globalMin {n : ℕ} {ι : Type*} [Fintype ι] {Hm : Matrix (Fin n) (Fin n) ℝ}
    (h : Structural Hm) (P : QProb (EuclideanSpace ℝ (Fin n)) ι) (hP : P.H = Matrix.toEuclideanLin Hm) {x : EuclideanSpace ℝ (Fin n)}
    {μ : ι → ℝ} (hK : P.KKT x μ) : P.IsGlobalMin x := by
  have hs := structural_symm h
  have hpsd := structural_psd h
  rw [← hP] at hs hpsd
  exact QProb.O3_globalMin hs hpsd hK

/-- The exact claim of each release label, about the returned point `x` and the QP `Ptol` as
perturbed by the reported tolerances. -/
def claimR6 {n : ℕ} {ι : Type*} [Fintype ι] (ev : R6Evidence n) (Ptol : QProb (EuclideanSpace ℝ (Fin n)) ι) (x : EuclideanSpace ℝ (Fin n)) :
    QpSecondOrder → Prop
  | .certified => Ptol.IsLocalMin x
  | .convex => Structural ev.Hm ∧ (∀ p : EuclideanSpace ℝ (Fin n), 0 ≤ ⟪p, Matrix.toEuclideanLin ev.Hm p⟫) ∧
      ∀ (κ : Type) [Fintype κ] (P : QProb (EuclideanSpace ℝ (Fin n)) κ), P.H = Matrix.toEuclideanLin ev.Hm →
        ∀ y μ, P.KKT y μ → P.IsGlobalMin y
  | .indicated => ev.indicatedRead = true
  | .unverified => True

/-- **The release labeller is sound** (r6 §1): each label implies exactly its claim, given that a
`kCertified` proof verdict is sound (no 0.2.0 producer exists). Proved (statement under review). -/
theorem labelR6_sound {n : ℕ} {ι : Type*} [Fintype ι] (ev : R6Evidence n) (Ptol : QProb (EuclideanSpace ℝ (Fin n)) ι)
    (x : EuclideanSpace ℝ (Fin n)) (hcert : ev.certProof = true → Ptol.IsLocalMin x) :
    claimR6 ev Ptol x (labelR6 ev) := by
  by_cases h1 : ev.certProof = true
  · have e : labelR6 ev = .certified := by simp [labelR6, h1]
    rw [e]; exact hcert h1
  by_cases h2 : Structural ev.Hm
  · have e : labelR6 ev = .convex := by simp [labelR6, h1, h2]
    rw [e]
    exact ⟨h2, structural_psd h2, fun κ _ P hP y μ hK => convex_kkt_globalMin h2 P hP hK⟩
  by_cases h3 : ev.indicatedRead = true
  · have e : labelR6 ev = .indicated := by simp [labelR6, h1, h2, h3]
    rw [e]; exact h3
  · have e : labelR6 ev = .unverified := by simp [labelR6, h1, h2, h3]
    rw [e]; trivial

/-- The exact idealization of "the inertia read agreed with the positive-definite reduced-Hessian
count" on the working face `W`: `H` is positive definite on `null(A_W)`. (The shipped read is a
floating-point factorization of a regularized matrix — weaker still.) -/
def ReadAgrees {V ι : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] (P : QProb V ι)
    (W : Set ι) : Prop :=
  ∀ p, (∀ i ∈ W, ⟪P.a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, P.H p⟫

local notation "R2" => EuclideanSpace ℝ (Fin 2)

theorem deadPoint_not_structural : ¬ Structural !![(0 : ℝ), -1; -1, 0] := by
  intro h; have := h.1 0 1 (by decide); simp at this

theorem posDiag_not_structural : ¬ Structural !![(1 : ℝ), -2; -2, 1] := by
  intro h; have := h.1 0 1 (by decide); simp at this

/-- **`kIndicated` does not imply local minimality — vacuous agreement** (r6 §1): at the origin of
`min −x₁x₂` on `[0,1]²` (`deadPointQP`) with working face `W = {x₁ ≥ 0, x₂ ≥ 0}` — no free variable
and no general row, so `null(A_W) = {0}` — the read agrees VACUOUSLY, the label is `kIndicated`, the
point is even a KKT point, and it is NOT a local minimizer. Proved (statement under review). -/
theorem indicated_not_localMin_vacuous :
    let ev : R6Evidence 2 := ⟨false, !![0, -1; -1, 0], true, false⟩
    labelR6 ev = .indicated ∧ deadPointQP.H = Matrix.toEuclideanLin ev.Hm ∧
      (∀ p : R2, (∀ i ∈ ({0, 1} : Set (Fin 4)), ⟪deadPointQP.a i, p⟫ = 0) → p = 0) ∧
      ReadAgrees deadPointQP {0, 1} ∧ deadPointQP.KKT 0 0 ∧ ¬ deadPointQP.IsLocalMin 0 := by
  intro ev
  have hnull : ∀ p : R2, (∀ i ∈ ({0, 1} : Set (Fin 4)), ⟪deadPointQP.a i, p⟫ = 0) → p = 0 := by
    intro p hp
    have h0 : p 0 = 0 := by simpa [deadPointQP, inner_e] using hp 0 (by simp)
    have h1 : p 1 = 0 := by simpa [deadPointQP, inner_e] using hp 1 (by simp)
    ext i; fin_cases i <;> simp [h0, h1]
  obtain ⟨-, hK, -, -, -, hnot⟩ := one_at_a_time_release_insufficient
  refine ⟨?_, rfl, hnull, fun p hp hp0 => absurd (hnull p hp) hp0, hK, hnot⟩
  simp [labelR6, ev, deadPoint_not_structural]

/-- **`kIndicated` does not imply local minimality — a non-vacuous agreement** (r6 §1: "with weakly
active constraints not even the right condition"): at the origin of `posDiagQP`
(`H = [[1, −2], [−2, 1]]`, `x ≥ 0`) with working face `W = {x₁ ≥ 0}`, `H` is positive definite on the
nontrivial face `{p₁ = 0}`, the label is `kIndicated`, the point is a KKT point (the weakly active
`x₂ ≥ 0` has zero multiplier), and it is NOT a local minimizer. Proved (statement under review). -/
theorem indicated_not_localMin_weak :
    let ev : R6Evidence 2 := ⟨false, !![1, -2; -2, 1], true, false⟩
    labelR6 ev = .indicated ∧ posDiagQP.H = Matrix.toEuclideanLin ev.Hm ∧
      (∃ p : R2, p ≠ 0 ∧ ∀ i ∈ ({0} : Set (Fin 2)), ⟪posDiagQP.a i, p⟫ = 0) ∧
      ReadAgrees posDiagQP {0} ∧ posDiagQP.KKT 0 0 ∧ ¬ posDiagQP.IsLocalMin 0 := by
  intro ev
  obtain ⟨hK, h1, h0, hnot⟩ := single_release_positive_but_not_min
  refine ⟨?_, rfl, ⟨e 1, fun h => ?_, fun i hi => ?_⟩,
    fun p hp hp0 => h0 p (hp 0 rfl) hp0, hK, hnot⟩
  · simp [labelR6, ev, posDiag_not_structural]
  · have := congrArg (fun v : R2 => v 1) h; simp [e] at this
  · rw [Set.mem_singleton_iff] at hi; subst hi; simp [posDiagQP, e]

/-- **A declaration contributes nothing to the label** (r6 §1): changing only `declared` never
changes the label (it sets only the diagnostic flag). Proved (statement under review). -/
theorem declaration_irrelevant {n : ℕ} (ev : R6Evidence n) (b : Bool) :
    labelR6 { ev with declared := b } = labelR6 ev := rfl

/-- **An answer can be a first-order point with label `kUnverified` despite a declaration**: the
dead-point QP at the origin is a KKT point, the caller declared convexity (flag set), no read
agreed, and the label is `kUnverified` (the declaration, false here, is not credited). Proved
(statement under review). -/
theorem optimal_declared_unverified :
    let ev : R6Evidence 2 := ⟨false, !![0, -1; -1, 0], false, true⟩
    labelR6 ev = .unverified ∧ declaredFlag ev = true ∧ deadPointQP.KKT 0 0 ∧
      ¬ (∀ p : R2, 0 ≤ ⟪p, deadPointQP.H p⟫) := by
  intro ev
  obtain ⟨-, hK, -, -, -, -⟩ := one_at_a_time_release_insufficient
  refine ⟨by simp [labelR6, ev, deadPoint_not_structural], rfl, hK, fun h => ?_⟩
  have := h (e 0 + e 1)
  rw [deadPointQP_curv] at this
  simp [e] at this
  linarith

end QpKernelProofs

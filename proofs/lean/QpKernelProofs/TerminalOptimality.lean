import Mathlib

/-!
# Terminal optimality of a possibly nonconvex QP (design T-CC §1, §3.2, §4; §6 Lean list)

Exact (real-arithmetic) statements about what a QP kernel may claim at a first-order point, from the
design document "T-CC: the terminal theorem" (cited **T-CC §n**). Classical sources, cited by
section/equation number only: Gill, Murray, Saunders & Wright, SIAM Review 33 (1991) (**GMSW**),
(2.1), (2.2), §2.4; Forsgren, Gill & Murray, SIAM J. Matrix Anal. Appl. 12 (1991) (**FGM**), §2.5,
§2.6 (C1–C2), §3.

## The problem (T-CC §1)

`minimize q(x) = cᵀx + ½xᵀHx` subject to `a_iᵀx = b_i` (`i ∈ E`) and `a_iᵀx ≥ b_i` (`i ∉ E`); bounds
and the trust-region box are rows. `H` is symmetric, NOT assumed semidefinite.

## Encoding

* `V` is an arbitrary finite-dimensional real inner-product space (`ℝⁿ` with the dot product); rows
  are vectors `a i : V` over a finite index type `ι`, equalities are the set `E`. `H : V →ₗ[ℝ] V` with
  `H.IsSymmetric`.
* `KKT x μ`: feasible, `c + Hx = Σ μ_i a_i`, `μ_i ≥ 0` off `E`, and complementarity in the form
  `μ_i ≠ 0 → a_iᵀx = b_i`.
* The critical cone (T-CC §1) is defined literally: `A_E p = 0`, `a_iᵀp = 0` for active `i ∉ E` with
  `μ_i > 0`, `a_iᵀp ≥ 0` for active `i ∉ E` with `μ_i = 0`. `crit_iff` proves the equivalent form
  "feasible direction with `gᵀp = 0`", which does not depend on `μ`.
* Local / strict local minimizer: the usual definitions over the feasible set, with `dist`.

## The key enabler

For a QP the objective change along ANY displacement is exactly `gᵀp + ½pᵀHp` (`q_add_sub`); at a
KKT point `gᵀp = Σ μ_i a_iᵀp`, which is `≥ 0` for every feasible displacement. No higher-order terms.
-/

namespace QpKernelProofs

open scoped RealInnerProductSpace
open Filter Topology

set_option linter.unusedSectionVars false

/-- A quadratic programme (T-CC §1). -/
structure QProb (V ι : Type*) [NormedAddCommGroup V] [InnerProductSpace ℝ V] where
  c : V
  H : V →ₗ[ℝ] V
  a : ι → V
  b : ι → ℝ
  E : Set ι

namespace QProb

variable {V ι : Type*} [NormedAddCommGroup V] [InnerProductSpace ℝ V] [FiniteDimensional ℝ V]
  [Fintype ι] (P : QProb V ι)

/-- The objective `q(x) = cᵀx + ½xᵀHx`. -/
noncomputable def q (x : V) : ℝ := ⟪P.c, x⟫ + 1 / 2 * ⟪x, P.H x⟫

/-- The gradient `g = c + Hx`. -/
def grad (x : V) : V := P.c + P.H x

def Feasible (x : V) : Prop :=
  ∀ i, (i ∈ P.E → ⟪P.a i, x⟫ = P.b i) ∧ (i ∉ P.E → P.b i ≤ ⟪P.a i, x⟫)

def Active (x : V) (i : ι) : Prop := ⟪P.a i, x⟫ = P.b i

/-- A first-order KKT point with multipliers `μ` (T-CC §1). -/
def KKT (x : V) (μ : ι → ℝ) : Prop :=
  P.Feasible x ∧ P.grad x = ∑ i, μ i • P.a i ∧ (∀ i, i ∉ P.E → 0 ≤ μ i) ∧
    (∀ i, μ i ≠ 0 → P.Active x i)

/-- `p` is a (linearized) feasible direction at `x`. -/
def FeasDir (x p : V) : Prop :=
  ∀ i, P.Active x i → (i ∈ P.E → ⟪P.a i, p⟫ = 0) ∧ (i ∉ P.E → 0 ≤ ⟪P.a i, p⟫)

/-- The critical cone `C` (T-CC §1), literally. -/
def Crit (x : V) (μ : ι → ℝ) (p : V) : Prop :=
  (∀ i ∈ P.E, ⟪P.a i, p⟫ = 0) ∧
  (∀ i, i ∉ P.E → P.Active x i → 0 < μ i → ⟪P.a i, p⟫ = 0) ∧
  (∀ i, i ∉ P.E → P.Active x i → μ i = 0 → 0 ≤ ⟪P.a i, p⟫)

def IsLocalMin (x : V) : Prop :=
  P.Feasible x ∧ ∃ δ > 0, ∀ y, P.Feasible y → dist y x < δ → P.q x ≤ P.q y

def IsStrictLocalMin (x : V) : Prop :=
  P.Feasible x ∧ ∃ δ > 0, ∀ y, P.Feasible y → dist y x < δ → y ≠ x → P.q x < P.q y

def IsGlobalMin (x : V) : Prop := P.Feasible x ∧ ∀ y, P.Feasible y → P.q x ≤ P.q y

variable {P}

/-! ### The exact expansion -/

/-- **The key enabler** (T-CC §1, T0s proof): `q(x+p) − q(x) = gᵀp + ½pᵀHp` exactly. -/
theorem q_add_sub (hH : P.H.IsSymmetric) (x p : V) :
    P.q (x + p) - P.q x = ⟪P.grad x, p⟫ + 1 / 2 * ⟪p, P.H p⟫ := by
  have hs : ⟪x, P.H p⟫ = ⟪P.H x, p⟫ := (hH x p).symm
  have hs2 : ⟪p, P.H x⟫ = ⟪P.H x, p⟫ := real_inner_comm _ _
  simp only [q, grad, map_add, inner_add_left, inner_add_right, hs, hs2]
  ring

theorem q_add_smul_sub (hH : P.H.IsSymmetric) (x p : V) (s : ℝ) :
    P.q (x + s • p) - P.q x = s * ⟪P.grad x, p⟫ + 1 / 2 * s ^ 2 * ⟪p, P.H p⟫ := by
  rw [q_add_sub hH, inner_smul_right, map_smul, inner_smul_left, inner_smul_right]
  simp only [RCLike.conj_to_real]
  ring

theorem grad_inner_of_KKT {x : V} {μ : ι → ℝ} (h : P.KKT x μ) (p : V) :
    ⟪P.grad x, p⟫ = ∑ i, μ i * ⟪P.a i, p⟫ := by
  rw [h.2.1, sum_inner]
  simp [inner_smul_left]

theorem feasDir_of_feasible {x y : V} (hy : P.Feasible y) : P.FeasDir x (y - x) := by
  intro i hi
  have := hy i
  refine ⟨fun hE => ?_, fun hE => ?_⟩
  · rw [inner_sub_right, (this.1 hE), hi, sub_self]
  · rw [inner_sub_right, hi]; linarith [this.2 hE]

theorem feasDir_smul {x p : V} (h : P.FeasDir x p) {s : ℝ} (hs : 0 ≤ s) : P.FeasDir x (s • p) := by
  intro i hi
  refine ⟨fun hE => ?_, fun hE => ?_⟩
  · rw [inner_smul_right, (h i hi).1 hE, mul_zero]
  · rw [inner_smul_right]; exact mul_nonneg hs ((h i hi).2 hE)

/-- At a KKT point, `gᵀp ≥ 0` along every feasible direction. -/
theorem grad_inner_nonneg {x : V} {μ : ι → ℝ} (h : P.KKT x μ) {p : V} (hp : P.FeasDir x p) :
    0 ≤ ⟪P.grad x, p⟫ := by
  rw [grad_inner_of_KKT h]
  refine Finset.sum_nonneg fun i _ => ?_
  by_cases hμ : μ i = 0
  · simp [hμ]
  · have hact := h.2.2.2 i hμ
    by_cases hE : i ∈ P.E
    · rw [(hp i hact).1 hE, mul_zero]
    · exact mul_nonneg (h.2.2.1 i hE) ((hp i hact).2 hE)

/-- **T-CC §1, the equivalent form of `C`**: at a KKT point, `p ∈ C` iff `p` is a feasible direction
with `gᵀp = 0` (so `C` does not depend on the choice of `μ`). -/
theorem crit_iff {x : V} {μ : ι → ℝ} (h : P.KKT x μ) (p : V) :
    P.Crit x μ p ↔ P.FeasDir x p ∧ ⟪P.grad x, p⟫ = 0 := by
  constructor
  · rintro ⟨hE, hpos, hzero⟩
    have hfd : P.FeasDir x p := by
      intro i hi
      refine ⟨fun hiE => hE i hiE, fun hiE => ?_⟩
      rcases (h.2.2.1 i hiE).eq_or_lt with h0 | h0
      · exact hzero i hiE hi h0.symm
      · exact (hpos i hiE hi h0).ge
    refine ⟨hfd, ?_⟩
    rw [grad_inner_of_KKT h]
    refine Finset.sum_eq_zero fun i _ => ?_
    by_cases hμ : μ i = 0
    · simp [hμ]
    · have hact := h.2.2.2 i hμ
      by_cases hiE : i ∈ P.E
      · rw [hE i hiE, mul_zero]
      · rw [hpos i hiE hact (lt_of_le_of_ne (h.2.2.1 i hiE) (Ne.symm hμ)), mul_zero]
  · rintro ⟨hfd, hg⟩
    rw [grad_inner_of_KKT h] at hg
    have hterm : ∀ i, μ i * ⟪P.a i, p⟫ = 0 := by
      have hnn : ∀ i ∈ Finset.univ, 0 ≤ μ i * ⟪P.a i, p⟫ := fun i _ => by
        by_cases hμ : μ i = 0
        · simp [hμ]
        · have hact := h.2.2.2 i hμ
          by_cases hE : i ∈ P.E
          · rw [(hfd i hact).1 hE, mul_zero]
          · exact mul_nonneg (h.2.2.1 i hE) ((hfd i hact).2 hE)
      exact fun i => (Finset.sum_eq_zero_iff_of_nonneg hnn).1 hg i (Finset.mem_univ _)
    refine ⟨fun i hiE => ?_, fun i hiE hact hpos => ?_, fun i hiE hact _ => (hfd i hact).2 hiE⟩
    · by_cases hμ : μ i = 0
      · -- an equality row is always active at a feasible point
        have hact : P.Active x i := (h.1 i).1 hiE
        exact (hfd i hact).1 hiE
      · exact (hfd i (h.2.2.2 i hμ)).1 hiE
    · have := hterm i
      rcases mul_eq_zero.mp this with h0 | h0
      · exact absurd h0 hpos.ne'
      · exact h0

/-! ### Necessity (T-CC §1 T0, T0s; §6 item 4) -/

/-- Along a linearized feasible direction, small positive steps stay feasible. -/
theorem eventually_feasible {x p : V} (hx : P.Feasible x) (hp : P.FeasDir x p) :
    ∀ᶠ s in 𝓝[>] (0 : ℝ), P.Feasible (x + s • p) := by
  have hall : ∀ i, ∀ᶠ s in 𝓝[>] (0 : ℝ),
      (i ∈ P.E → ⟪P.a i, x + s • p⟫ = P.b i) ∧ (i ∉ P.E → P.b i ≤ ⟪P.a i, x + s • p⟫) := by
    intro i
    by_cases hact : P.Active x i
    · filter_upwards [self_mem_nhdsWithin] with s hs
      have hs' : (0 : ℝ) ≤ s := le_of_lt hs
      refine ⟨fun hE => ?_, fun hE => ?_⟩
      · rw [inner_add_right, inner_smul_right, (hp i hact).1 hE, mul_zero, add_zero]; exact hact
      · rw [inner_add_right, inner_smul_right, hact]
        linarith [mul_nonneg hs' ((hp i hact).2 hE)]
    · have hE : i ∉ P.E := fun hE => hact ((hx i).1 hE)
      have hlt : P.b i < ⟪P.a i, x⟫ := lt_of_le_of_ne ((hx i).2 hE) (Ne.symm hact)
      have hcont : Tendsto (fun s : ℝ => ⟪P.a i, x + s • p⟫) (𝓝[>] 0) (𝓝 ⟪P.a i, x⟫) := by
        have : Continuous fun s : ℝ => ⟪P.a i, x + s • p⟫ := by fun_prop
        simpa using (this.tendsto 0).mono_left nhdsWithin_le_nhds
      filter_upwards [hcont.eventually (lt_mem_nhds hlt)] with s hs
      exact ⟨fun h => absurd h hE, fun _ => hs.le⟩
  filter_upwards [eventually_all.2 hall] with s hs i
  exact hs i

theorem eventually_dist_lt (x p : V) {δ : ℝ} (hδ : 0 < δ) :
    ∀ᶠ s in 𝓝[>] (0 : ℝ), dist (x + s • p) x < δ := by
  have hcont : Tendsto (fun s : ℝ => dist (x + s • p) x) (𝓝[>] 0) (𝓝 0) := by
    have : Continuous fun s : ℝ => dist (x + s • p) x := by fun_prop
    simpa using (this.tendsto 0).mono_left nhdsWithin_le_nhds
  exact hcont.eventually (gt_mem_nhds hδ)

/-- **T0, necessity** (T-CC §1; FGM §2.6 C2): at a KKT point that is a local minimizer, `pᵀHp ≥ 0`
on the critical cone. Proved (statement under review). -/
theorem curv_nonneg_of_localMin (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (hmin : P.IsLocalMin x) {p : V} (hp : P.Crit x μ p) : 0 ≤ ⟪p, P.H p⟫ := by
  obtain ⟨hx, δ, hδ, hloc⟩ := hmin
  obtain ⟨hfd, hg⟩ := (crit_iff hK p).1 hp
  obtain ⟨s, ⟨hfeas, hdist⟩, hs⟩ :=
    ((eventually_feasible hx hfd).and (eventually_dist_lt x p hδ)).and
      self_mem_nhdsWithin |>.exists
  have h1 := hloc _ hfeas hdist
  have h2 := q_add_smul_sub hH x p s
  rw [hg, mul_zero, zero_add] at h2
  have hs2 : 0 < s ^ 2 := by have : (0 : ℝ) < s := hs; positivity
  nlinarith

/-- **O5 / T0 contrapositive** (T-CC §6 item 4, `not_min_of_negcurv_feasible`): a feasible
direction of zero slope and negative curvature refutes local minimality. -/
theorem not_localMin_of_negcurv (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    {p : V} (hp : P.Crit x μ p) (hneg : ⟪p, P.H p⟫ < 0) : ¬ P.IsLocalMin x :=
  fun hmin => absurd (curv_nonneg_of_localMin hH hK hmin hp) (not_le.mpr hneg)

/-- **T0s, necessity** (T-CC §1; §6 item 4 `not_strict_of_flat_critical`): at a strict local
minimizer, `pᵀHp > 0` for every nonzero critical `p`. Proved (statement under review). -/
theorem curv_pos_of_strictLocalMin (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (hmin : P.IsStrictLocalMin x) {p : V} (hp : P.Crit x μ p) (hp0 : p ≠ 0) :
    0 < ⟪p, P.H p⟫ := by
  obtain ⟨hx, δ, hδ, hloc⟩ := hmin
  obtain ⟨hfd, hg⟩ := (crit_iff hK p).1 hp
  by_contra hle
  push Not at hle
  obtain ⟨s, ⟨hfeas, hdist⟩, hs⟩ :=
    ((eventually_feasible hx hfd).and (eventually_dist_lt x p hδ)).and
      self_mem_nhdsWithin |>.exists
  have hs0 : (0 : ℝ) < s := hs
  have hne : x + s • p ≠ x := by
    intro h
    have : s • p = 0 := by simpa using congrArg (· - x) h
    rcases smul_eq_zero.mp this with h0 | h0
    · exact hs0.ne' h0
    · exact hp0 h0
  have h1 := hloc _ hfeas hdist hne
  have h2 := q_add_smul_sub hH x p s
  rw [hg, mul_zero, zero_add] at h2
  have : 1 / 2 * s ^ 2 * ⟪p, P.H p⟫ ≤ 0 :=
    mul_nonpos_of_nonneg_of_nonpos (by positivity) hle
  linarith

/-! ### Strict sufficiency (T-CC §1 T0s) -/

theorem isClosed_imp {A : Prop} {S : Set V} (h : IsClosed S) : IsClosed {p | A → p ∈ S} := by
  by_cases hA : A
  · simpa [hA] using h
  · simp [hA]

theorem isClosed_feasDir (x : V) : IsClosed {p : V | P.FeasDir x p} := by
  have : {p : V | P.FeasDir x p} = ⋂ i,
      ({p | P.Active x i ∧ i ∈ P.E → p ∈ {p : V | ⟪P.a i, p⟫ = 0}} ∩
       {p | P.Active x i ∧ i ∉ P.E → p ∈ {p : V | 0 ≤ ⟪P.a i, p⟫}}) := by
    ext p
    simp only [FeasDir, Set.mem_ofPred_eq, Set.mem_iInter, Set.mem_inter_iff, and_imp]
    exact ⟨fun h i => ⟨fun ha he => (h i ha).1 he, fun ha he => (h i ha).2 he⟩,
      fun h i ha => ⟨fun he => (h i).1 ha he, fun he => (h i).2 ha he⟩⟩
  rw [this]
  exact isClosed_iInter fun i =>
    (isClosed_imp (isClosed_eq (by fun_prop) continuous_const)).inter
      (isClosed_imp (isClosed_le continuous_const (by fun_prop)))

theorem abs_inner_H_le (H : V →ₗ[ℝ] V) (u : V) :
    |⟪u, H u⟫| ≤ ‖LinearMap.toContinuousLinearMap H‖ * ‖u‖ ^ 2 := by
  calc |⟪u, H u⟫| ≤ ‖u‖ * ‖H u‖ := abs_real_inner_le_norm _ _
    _ = ‖u‖ * ‖LinearMap.toContinuousLinearMap H u‖ := rfl
    _ ≤ ‖u‖ * (‖LinearMap.toContinuousLinearMap H‖ * ‖u‖) := by
        gcongr; exact ContinuousLinearMap.le_opNorm _ _
    _ = _ := by ring

/-- **T0s, sufficiency** (T-CC §1; GMSW (2.2) is its special case): a KKT point with `pᵀHp > 0` on
`C \ {0}` is a strict local minimizer. No closedness or extra hypothesis is needed: the proof is a
compactness argument on the unit sphere of the (closed) feasible-direction cone. Proved (statement
under review). -/
theorem strictLocalMin_of_curv_pos (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (hpos : ∀ p, P.Crit x μ p → p ≠ 0 → 0 < ⟪p, P.H p⟫) : P.IsStrictLocalMin x := by
  set g := P.grad x
  set M := ‖LinearMap.toContinuousLinearMap P.H‖
  have hM : 0 ≤ M := norm_nonneg _
  set K := {u : V | P.FeasDir x u} ∩ Metric.sphere 0 1 ∩ {u | ⟪u, P.H u⟫ ≤ 0}
  have hHc : Continuous fun u : V => ⟪u, P.H u⟫ := by
    have : Continuous P.H := LinearMap.continuous_of_finiteDimensional _
    fun_prop
  have hKc : IsCompact K :=
    ((isCompact_sphere 0 1).inter_left (isClosed_feasDir x)).inter_right
      (isClosed_le hHc continuous_const)
  -- the margin m: g is bounded below by m > 0 on K (or K is empty)
  obtain ⟨m, hm, hmK⟩ : ∃ m > 0, ∀ u ∈ K, m ≤ ⟪g, u⟫ := by
    rcases K.eq_empty_or_nonempty with hE | hne
    · exact ⟨1, one_pos, by simp [hE]⟩
    · obtain ⟨u0, hu0, hmin⟩ := hKc.exists_isMinOn hne (by fun_prop : Continuous fun u : V => ⟪g, u⟫).continuousOn
      refine ⟨⟪g, u0⟫, ?_, fun u hu => hmin hu⟩
      obtain ⟨⟨hfd, hsph⟩, hq⟩ := hu0
      rcases (grad_inner_nonneg hK hfd).eq_or_lt with h0 | h0
      · exfalso
        have hcrit := (crit_iff hK u0).2 ⟨hfd, h0.symm⟩
        have hne0 : u0 ≠ 0 := by
          intro h; rw [h] at hsph; simp at hsph
        exact absurd hq (not_le.mpr (hpos u0 hcrit hne0))
      · exact h0
  refine ⟨hK.1, 2 * m / (M + 1), by positivity, fun y hy hdist hne => ?_⟩
  set p := y - x
  have hp0 : p ≠ 0 := sub_ne_zero.mpr hne
  set s := ‖p‖
  have hs : 0 < s := norm_pos_iff.mpr hp0
  have hsδ : s < 2 * m / (M + 1) := by rw [dist_eq_norm] at hdist; exact hdist
  set u := s⁻¹ • p
  have hpu : p = s • u := by rw [smul_smul, mul_inv_cancel₀ hs.ne', one_smul]
  have hu1 : ‖u‖ = 1 := by
    rw [norm_smul, norm_inv, Real.norm_eq_abs, abs_of_pos hs, inv_mul_cancel₀ hs.ne']
  have hfd : P.FeasDir x u := feasDir_smul (feasDir_of_feasible hy) (inv_nonneg.mpr hs.le)
  have hyx : y = x + s • u := by rw [← hpu]; exact (add_sub_cancel x y).symm
  have hchange := q_add_smul_sub hH x u s
  rw [← hyx] at hchange
  have hL := grad_inner_nonneg hK hfd
  rcases lt_or_ge 0 ⟪u, P.H u⟫ with hq | hq
  · have : 0 < 1 / 2 * s ^ 2 * ⟪u, P.H u⟫ := by positivity
    nlinarith [mul_nonneg hs.le hL]
  · have huK : u ∈ K := ⟨⟨hfd, by simpa using hu1⟩, hq⟩
    have hLm := hmK u huK
    have hqM : -M ≤ ⟪u, P.H u⟫ := by
      have := abs_inner_H_le P.H u
      rw [hu1] at this
      linarith [neg_abs_le ⟪u, P.H u⟫]
    -- s·m − ½s²M > 0 because s < 2m/(M+1)
    have hsM : s * M < 2 * m := by
      rw [lt_div_iff₀ (by linarith)] at hsδ
      nlinarith
    nlinarith [mul_le_mul_of_nonneg_left hLm hs.le, mul_le_mul_of_nonneg_left hqM (sq_nonneg s)]

/-- **T0s** (T-CC §1) as an equivalence at a KKT point. Proved (statement under review). -/
theorem strictLocalMin_iff (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ) :
    P.IsStrictLocalMin x ↔ ∀ p, P.Crit x μ p → p ≠ 0 → 0 < ⟪p, P.H p⟫ :=
  ⟨fun h _ hp hp0 => curv_pos_of_strictLocalMin hH hK h hp hp0, strictLocalMin_of_curv_pos hH hK⟩

/-! ### GMSW (2.2): O1 and O2 (T-CC §3.2; §6 item 2) -/

/-- **GMSW (2.2)** (T-CC §1 "tractable sufficient condition"; §6 item 2
`strict_min_of_pd_on_strong_null`): at a KKT point, if for some index set `Pset` every non-equality
member has a positive multiplier and `H` is positive definite on `{p : a_iᵀp = 0, i ∈ Pset}`, the
point is a strict local minimizer. (Multipliers outside `Pset` are allowed; `Pset` need not contain
the equalities.) Proved (statement under review). -/
theorem strictLocalMin_of_pd_on_null (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ}
    (hK : P.KKT x μ) (Pset : Set ι) (hμP : ∀ i ∈ Pset, i ∉ P.E → 0 < μ i)
    (hpd : ∀ p, (∀ i ∈ Pset, ⟪P.a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, P.H p⟫) :
    P.IsStrictLocalMin x := by
  refine strictLocalMin_of_curv_pos hH hK fun p hp hp0 => hpd p (fun i hi => ?_) hp0
  by_cases hE : i ∈ P.E
  · exact hp.1 i hE
  · have hμ := hμP i hi hE
    exact hp.2.1 i hE (hK.2.2.2 i hμ.ne') hμ

/-- **5b, strict-complementarity variant of O1**: every ACTIVE inequality (idle ones outside the
working set included) has a positive multiplier and `H` is positive definite on the null space of
the active rows ⇒ strict local minimizer. This hypothesis is STRONGER than design O1; the design's
O1 is `O1_strictLocalMin_design`. Proved (statement under review). -/
theorem O1_strictLocalMin (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (hsc : ∀ i, i ∉ P.E → P.Active x i → 0 < μ i)
    (hpd : ∀ p, (∀ i, P.Active x i → ⟪P.a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, P.H p⟫) :
    P.IsStrictLocalMin x :=
  strictLocalMin_of_pd_on_null hH hK {i | P.Active x i} (fun i hi hE => hsc i hE hi)
    (fun p hp hp0 => hpd p hp hp0)

/-- **O1 as the design states it** (T-CC §3.2 O1): first-order certificate (KKT, multipliers supported
on the working set `W`), `t = 0` (every inequality member of `W` has a positive multiplier), and `H`
positive definite on `null(A_W)` ⇒ strict local minimizer (GMSW (2.2) with `P = W`). Idle active
constraints outside `W` need no positive multiplier. Proved (statement under review). -/
theorem O1_strictLocalMin_design (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (W : Set ι) (ht0 : ∀ i ∈ W, i ∉ P.E → 0 < μ i)
    (hpd : ∀ p, (∀ i ∈ W, ⟪P.a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, P.H p⟫) :
    P.IsStrictLocalMin x :=
  strictLocalMin_of_pd_on_null hH hK W ht0 hpd

/-- The strongly active members `W₊` of a working set `W` (T-CC §3.2): equalities and members with a
nonzero multiplier. The weak members `W₀` are the non-equality members with `μ_i = 0`. -/
def strongPart (W : Set ι) (μ : ι → ℝ) : Set ι := {i ∈ W | i ∈ P.E ∨ μ i ≠ 0}

/-- **5d / O2 exactly as T-CC §3.2 states it**: first-order certificate (KKT, multipliers supported
on the working set `W`), `t = |W₀| > 0`, and `H` positive definite on the enlarged face
`null(A_{W₊})` obtained by releasing ALL weak members simultaneously ⇒ strict local minimizer.
TRUE as stated (the hypothesis `t > 0` is not used; A2 is not needed). Proved (statement under
review). -/
theorem O2_strictLocalMin (hH : P.H.IsSymmetric) {x : V} {μ : ι → ℝ} (hK : P.KKT x μ)
    (W : Set ι) (_hsupp : ∀ i, μ i ≠ 0 → i ∈ W)
    (_ht : ∃ j ∈ W, j ∉ P.E ∧ μ j = 0)
    (hpd : ∀ p, (∀ i ∈ P.strongPart W μ, ⟪P.a i, p⟫ = 0) → p ≠ 0 → 0 < ⟪p, P.H p⟫) :
    P.IsStrictLocalMin x := by
  refine strictLocalMin_of_pd_on_null hH hK (P.strongPart W μ) (fun i hi hE => ?_) hpd
  rcases hi.2 with h | h
  · exact absurd h hE
  · exact lt_of_le_of_ne (hK.2.2.1 i hE) (Ne.symm h)

/-! ### O3: convexity (T-CC §3.2 O3; §6 item 3) -/

/-- **5c / O3** (T-CC §3.2 O3; §6 item 3 `global_min_of_convex_kkt`): if `H` is positive semidefinite
on the whole space, every KKT point is a global minimizer, whatever the multipliers (and whatever
`t`). Proved (statement under review). -/
theorem O3_globalMin (hH : P.H.IsSymmetric) (hpsd : ∀ p, 0 ≤ ⟪p, P.H p⟫) {x : V} {μ : ι → ℝ}
    (hK : P.KKT x μ) : P.IsGlobalMin x := by
  refine ⟨hK.1, fun y hy => ?_⟩
  have h1 := q_add_sub hH x (y - x)
  rw [add_sub_cancel] at h1
  have h2 := grad_inner_nonneg hK (feasDir_of_feasible (x := x) hy)
  have h3 := hpsd (y - x)
  linarith

/-! ### Lemma BW: the backward statement (T-CC §3.1; §6 item 1) -/

/-- The perturbed QP `QP(r)` of T-CC §3.1: `c` replaced by `c − r`, `r := (c + Hx) − Σ μ̃_i a_i`, and
each working row's right-hand side replaced by its value at `x`. -/
noncomputable def perturbed (P : QProb V ι) (x : V) (μ : ι → ℝ) (W : Set ι) : QProb V ι :=
  open Classical in
  { P with
    c := P.c - (P.grad x - ∑ i, μ i • P.a i)
    b := fun i => if i ∈ W then ⟪P.a i, x⟫ else P.b i }

/-- **Lemma BW** (T-CC §3.1; §6 item 1 `kkt_perturbed`): if `x` satisfies every non-working row, and
the stored multiplier vector `μ̃` is non-negative off `E` and supported on the working set `W`, then
`x` is an EXACT KKT point of the perturbed QP `QP(r)` with multipliers `μ̃`. (Zeroing weak entries of
`μ̃` is covered: any such `μ̃` qualifies.) Proved (statement under review). -/
theorem kkt_perturbed (P : QProb V ι) {x : V} {μ : ι → ℝ} (W : Set ι)
    (hrest : ∀ i, i ∉ W → (i ∈ P.E → ⟪P.a i, x⟫ = P.b i) ∧ (i ∉ P.E → P.b i ≤ ⟪P.a i, x⟫))
    (hsign : ∀ i, i ∉ P.E → 0 ≤ μ i) (hsupp : ∀ i, μ i ≠ 0 → i ∈ W) :
    (P.perturbed x μ W).KKT x μ := by
  classical
  refine ⟨fun i => ?_, ?_, hsign, fun i hi => ?_⟩
  · by_cases hW : i ∈ W
    · simp [perturbed, hW]
    · simpa [perturbed, hW] using hrest i hW
  · simp only [perturbed, grad]
    abel
  · simp [Active, perturbed, hsupp i hi]

/-! ### Lemma KKT-DEC and the two driver claims (T-CC §4, §5.2; §6 item 9) -/

/-- **Lemma KKT-DEC** (T-CC §4 "the curvature conjunct"; §6 item 9 `kkt_model_decrease`): for the step
QP `min gᵀd + ½dᵀHd` s.t. `Ad ≥ b` (equality rows allowed), at ANY KKT point `(d, μ)` at which the
zero step is feasible, the model change is `m(d) = q(d) − q(0) ≤ −½dᵀHd`. (`H` need not be
symmetric.) Proved (statement under
review). -/
theorem kkt_model_decrease {d : V} {μ : ι → ℝ} (hK : P.KKT d μ)
    (h0 : P.Feasible 0) : P.q d - P.q 0 ≤ -(1 / 2 * ⟪d, P.H d⟫) := by
  have hq0 : P.q 0 = 0 := by simp [q]
  -- gᵀd + dᵀHd = Σ μ_i b_i ≤ 0
  have hsum : ⟪P.grad d, d⟫ = ∑ i, μ i * P.b i := by
    rw [grad_inner_of_KKT hK]
    refine Finset.sum_congr rfl fun i _ => ?_
    by_cases hμ : μ i = 0
    · simp [hμ]
    · rw [hK.2.2.2 i hμ]
  have hneg : ∑ i, μ i * P.b i ≤ 0 := by
    refine Finset.sum_nonpos fun i _ => ?_
    by_cases hE : i ∈ P.E
    · have := (h0 i).1 hE; rw [inner_zero_right] at this; rw [← this, mul_zero]
    · have hb : P.b i ≤ 0 := by have := (h0 i).2 hE; rwa [inner_zero_right] at this
      exact mul_nonpos_of_nonneg_of_nonpos (hK.2.2.1 i hE) hb
  have hg : ⟪P.grad d, d⟫ = ⟪P.c, d⟫ + ⟪d, P.H d⟫ := by
    simp only [grad, inner_add_left]
    rw [real_inner_comm (P.H d) d]
  rw [hq0, q]
  linarith

/-- **First driver claim** (T-CC §4): the curvature conjunct `dᵀHd ≥ 0` guarantees a non-ascent step
at any KKT point of a linearized-feasible step QP, whatever its second-order class. TRUE. -/
theorem kkt_nonascent_of_curv_nonneg {d : V} {μ : ι → ℝ}
    (hK : P.KKT d μ) (h0 : P.Feasible 0) (hcurv : 0 ≤ ⟪d, P.H d⟫) : P.q d ≤ P.q 0 := by
  have := kkt_model_decrease hK h0
  linarith

end QProb

/-! ### 5e: the one-at-a-time release test is not sufficient (T-CC §4; FGM §2.5) -/

section Fixtures

open QProb

local notation "R2" => EuclideanSpace ℝ (Fin 2)

/-- `e₀`, `e₁` in `ℝ²`. -/
noncomputable abbrev e (i : Fin 2) : R2 := EuclideanSpace.single i 1

@[simp] theorem inner_single_one (i : Fin 2) (v : R2) :
    ⟪EuclideanSpace.single i (1 : ℝ), v⟫ = v i := by
  rw [EuclideanSpace.inner_single_left]; simp

theorem inner_e (i : Fin 2) (v : R2) : ⟪e i, v⟫ = v i := inner_single_one i v

/-- The FGM §2.5 / GMSW §2.1 dead point: `min −x₁x₂` s.t. `0 ≤ x₁ ≤ 1`, `0 ≤ x₂ ≤ 1` (rows `x₁ ≥ 0`,
`x₂ ≥ 0`, `−x₁ ≥ −1`, `−x₂ ≥ −1`), `H = [[0,−1],[−1,0]]`, `c = 0`. -/
noncomputable def deadPointQP : QProb R2 (Fin 4) where
  c := 0
  H := Matrix.toEuclideanLin !![0, -1; -1, 0]
  a := ![e 0, e 1, -e 0, -e 1]
  b := ![0, 0, -1, -1]
  E := ∅

theorem deadPointQP_curv (p : R2) : ⟪p, deadPointQP.H p⟫ = -2 * (p 0 * p 1) := by
  simp [deadPointQP, Matrix.toEuclideanLin, PiLp.inner_apply, Fin.sum_univ_two,
    Matrix.mulVec, dotProduct]
  ring

theorem deadPointQP_symm : deadPointQP.H.IsSymmetric := by
  intro u v
  simp [deadPointQP, Matrix.toEuclideanLin, PiLp.inner_apply, Fin.sum_univ_two,
    Matrix.mulVec, dotProduct]
  ring

/-- **5e: one-at-a-time release is not sufficient** (T-CC §4; FGM §2.5; GMSW §2.4 strategy Z2; the
shipped engine's zero-multiplier probe "One-at-a-time is the KNOWN REMAINING approximation"). For
`min −x₁x₂` on `[0,1]²` at the origin:
1. the origin is a KKT point with BOTH multipliers zero (`g = 0`);
2. releasing `x₁ ≥ 0` alone leaves the face `{p₂ = 0}`, on which `pᵀHp` is identically `0`;
3. releasing `x₂ ≥ 0` alone leaves `{p₁ = 0}`, on which `pᵀHp` is identically `0`;
4. yet `x = (t, t)` is feasible for `0 < t ≤ 1` with `q = −t² < 0 = q(0)`;
5. so the origin is NOT a local minimizer (`(1,1)` is a critical direction of curvature `−2`).
Proved (statement under review). -/
theorem one_at_a_time_release_insufficient :
    deadPointQP.H.IsSymmetric ∧ deadPointQP.KKT 0 0 ∧
    (∀ p : R2, ⟪deadPointQP.a 1, p⟫ = 0 → ⟪p, deadPointQP.H p⟫ = 0) ∧
    (∀ p : R2, ⟪deadPointQP.a 0, p⟫ = 0 → ⟪p, deadPointQP.H p⟫ = 0) ∧
    (∀ t : ℝ, 0 < t → t ≤ 1 →
      deadPointQP.Feasible (t • (e 0 + e 1)) ∧ deadPointQP.q (t • (e 0 + e 1)) = -t ^ 2) ∧
    ¬ deadPointQP.IsLocalMin 0 := by
  have hfeas0 : deadPointQP.Feasible 0 := by
    intro i; fin_cases i <;> simp [deadPointQP]
  have hK : deadPointQP.KKT 0 0 := by
    refine ⟨hfeas0, ?_, fun i _ => le_rfl, fun i h => absurd rfl h⟩
    simp [deadPointQP, QProb.grad]
  refine ⟨deadPointQP_symm, hK, fun p hp => ?_, fun p hp => ?_, fun t ht ht1 => ⟨?_, ?_⟩, ?_⟩
  · have : p 1 = 0 := by simpa [deadPointQP, inner_e] using hp
    rw [deadPointQP_curv, this]; ring
  · have : p 0 = 0 := by simpa [deadPointQP, inner_e] using hp
    rw [deadPointQP_curv, this]; ring
  · intro i
    fin_cases i <;> simp [deadPointQP, e] <;> linarith
  · simp only [QProb.q, deadPointQP_curv]
    simp [deadPointQP, e]
    ring
  · refine QProb.not_localMin_of_negcurv deadPointQP_symm hK (p := e 0 + e 1) ?_ ?_
    · refine ⟨fun i hi => by simp [deadPointQP] at hi, fun i _ _ h => absurd h (lt_irrefl 0),
        fun i _ hact _ => ?_⟩
      fin_cases i <;> simp [deadPointQP, e] <;> simp [QProb.Active, deadPointQP] at hact
    · rw [deadPointQP_curv]; simp [e]

/-- The second T-CC §4 fixture: `H = [[1,−2],[−2,1]]`, `x ≥ 0`, `c = 0`, at the origin. -/
noncomputable def posDiagQP : QProb R2 (Fin 2) where
  c := 0
  H := Matrix.toEuclideanLin !![1, -2; -2, 1]
  a := ![e 0, e 1]
  b := ![0, 0]
  E := ∅

theorem posDiagQP_curv (p : R2) : ⟪p, posDiagQP.H p⟫ = p 0 ^ 2 + p 1 ^ 2 - 4 * (p 0 * p 1) := by
  simp [posDiagQP, Matrix.toEuclideanLin, PiLp.inner_apply, Fin.sum_univ_two,
    Matrix.mulVec, dotProduct]
  ring

theorem posDiagQP_symm : posDiagQP.H.IsSymmetric := by
  intro u v
  simp [posDiagQP, Matrix.toEuclideanLin, PiLp.inner_apply, Fin.sum_univ_two,
    Matrix.mulVec, dotProduct]
  ring

/-- **5e, second fixture** (T-CC §4, §3.3 oracle list): even an EXACT single-release test sees
POSITIVE curvature on each single-release face (`pᵀHp = p₁²`, resp. `p₂²`), yet `(1,1)` is a critical
direction with curvature `−2`: the origin is not a local minimizer. Proved (statement under
review). -/
theorem single_release_positive_but_not_min :
    posDiagQP.KKT 0 0 ∧
    (∀ p : R2, ⟪posDiagQP.a 1, p⟫ = 0 → p ≠ 0 → 0 < ⟪p, posDiagQP.H p⟫) ∧
    (∀ p : R2, ⟪posDiagQP.a 0, p⟫ = 0 → p ≠ 0 → 0 < ⟪p, posDiagQP.H p⟫) ∧
    ¬ posDiagQP.IsLocalMin 0 := by
  have hK : posDiagQP.KKT 0 0 := by
    refine ⟨fun i => by fin_cases i <;> simp [posDiagQP], ?_, fun i _ => le_rfl,
      fun i h => absurd rfl h⟩
    simp [posDiagQP, QProb.grad]
  have hne : ∀ p : R2, p ≠ 0 → p 0 ≠ 0 ∨ p 1 ≠ 0 := by
    intro p hp
    by_contra h
    push Not at h
    apply hp
    ext i; fin_cases i <;> simp [h.1, h.2]
  refine ⟨hK, fun p hp hp0 => ?_, fun p hp hp0 => ?_, ?_⟩
  · have h1 : p 1 = 0 := by simpa [posDiagQP, inner_e] using hp
    have h0 : p 0 ≠ 0 := by rcases hne p hp0 with h | h; exact h; exact absurd h1 h
    rw [posDiagQP_curv, h1]; simp; positivity
  · have h0 : p 0 = 0 := by simpa [posDiagQP, inner_e] using hp
    have h1 : p 1 ≠ 0 := by rcases hne p hp0 with h | h; exact absurd h0 h; exact h
    rw [posDiagQP_curv, h0]; simp; positivity
  · refine QProb.not_localMin_of_negcurv posDiagQP_symm hK (p := e 0 + e 1) ?_ ?_
    · refine ⟨fun i hi => by simp [posDiagQP] at hi, fun i _ _ h => absurd h (lt_irrefl 0),
        fun i _ _ _ => ?_⟩
      fin_cases i <;> simp [posDiagQP, e]
    · rw [posDiagQP_curv]; simp [e]; norm_num

/-! ### 5g, second claim: a certified strict minimizer can be an ascent step (T-CC §4) -/

/-- The T-CC §4 / rev9 6.4 step QP `q(d) = −d − ½d²` on `|d| ≤ Δ` (rows `d ≥ −Δ`, `−d ≥ −Δ`). -/
noncomputable def ascentQP (Δ : ℝ) : QProb ℝ (Fin 2) where
  c := -1
  H := -LinearMap.id
  a := ![1, -1]
  b := ![-Δ, -Δ]
  E := ∅

/-- **Second driver claim** (T-CC §4: "a certified strict local minimizer can be an ascent step"):
for `1 < Δ < 2`, `d = −Δ` is a KKT point with strictly complementary multiplier `Δ − 1 > 0` that
satisfies GMSW (2.2) (O1: the face `{p : p = 0}` is trivially positive definite), hence a STRICT local
minimizer; the zero step is feasible; and yet `q(−Δ) = Δ − Δ²/2 > 0 = q(0)`: an ascent step. TRUE.
Proved (statement under review). -/
theorem strict_min_can_ascend {Δ : ℝ} (h1 : 1 < Δ) (h2 : Δ < 2) :
    (ascentQP Δ).IsStrictLocalMin (-Δ) ∧ (ascentQP Δ).Feasible 0 ∧
      (ascentQP Δ).q 0 < (ascentQP Δ).q (-Δ) := by
  have hsymm : (ascentQP Δ).H.IsSymmetric := by
    intro u v; simp [ascentQP]
  have hK : (ascentQP Δ).KKT (-Δ) ![Δ - 1, 0] := by
    refine ⟨fun i => ?_, ?_, fun i _ => ?_, fun i hi => ?_⟩
    · fin_cases i <;> simp [ascentQP]
      linarith
    · simp [ascentQP, QProb.grad, Fin.sum_univ_two]; ring
    · fin_cases i <;> simp
      linarith
    · fin_cases i
      · simp [QProb.Active, ascentQP]
      · simp at hi
  refine ⟨?_, fun i => ?_, ?_⟩
  · refine QProb.strictLocalMin_of_pd_on_null hsymm hK {0} (fun i hi _ => ?_) (fun p hp hp0 => ?_)
    · rw [Set.mem_singleton_iff] at hi; subst hi; simp; linarith
    · exfalso; apply hp0
      have := hp 0 rfl
      simpa [ascentQP] using this
  · fin_cases i <;> simp [ascentQP] <;> linarith
  · simp [QProb.q, ascentQP]
    nlinarith

end Fixtures

end QpKernelProofs

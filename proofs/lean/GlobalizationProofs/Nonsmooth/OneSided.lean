import Mathlib

/-!
# Nonsmooth composites, file 1: one-sided second-order expansions

The nonsmooth-composite module for SR-5 (menu entry
`proofs/lean/notes/globalization-menu.md` §10, "NEEDS A MODEL FIRST"). Code pinned at
`m8-api-round` @ f651ed1f8. The arc-vs-ray decision and its code evidence are
`proofs/lean/notes/nonsmooth-arc-decision.md`: the predicate is defined along PARABOLIC ARCS
`t ↦ x + t·d + (t²/2)·w` from the start, because the SQP SOC trial is `x + p + s` with `s`
second order in `p` (`src/sqp/sqp_solver.cpp:11652`, `soc.h:41-48`). The judged point itself
IS a ray point — `x_soc = x + d_soc` is the `t = 1` point of the ray in direction
`d_soc = p + s` — but the SCALING FAMILY of such corrected trials (correction second order in
the step) is not a ray through `x`, and its second coefficient carries the `∇φ·w` term no ray
predicate represents; a ray is the `w = 0` case. Everything analytic lives at the ONE-VARIABLE
level: `HasRightExpansionAt ψ p q` says `ψ : ℝ → ℝ` admits
`ψ(t) = ψ(0) + p·t + (q/2)·t² + o(t²)` as `t → 0⁺`, and the arc layer is a definitional
wrapper over `ψ = φ ∘ arc`.

PER-ARC DISCIPLINE (condition 4 of the module's approval): every statement here is for one
fixed function of one real variable — equivalently one fixed `(x, d, w)`. No uniformity in
the direction or the arc curvature is claimed anywhere in this module.

Contents:
* `HasRightExpansionAt` — the predicate, as an `IsLittleO` against `t²` on `𝓝[>] 0`;
* `coeff_zero_of_isLittleO` / `HasRightExpansionAt.unique` — coefficient uniqueness;
* `add` / `const_mul` / `neg` / `sub` / `const` / `poly` — the expansion algebra;
* `tendsto` / `eventually_pos_of_pos` / `eventually_pos_of_slope_pos` — the value limit and
  the sign lemmas files 2–3 case on;
* `hasRightExpansionAt_of_hasDerivAt` — the Taylor step (the `corrected_27b`
  `Convex.norm_image_sub_le_of_norm_hasDerivWithin_le` route): a derivative on `[0, δ]` that
  is itself differentiable at `0` yields the expansion with `p = ψ′(0)`, `q = (ψ′)′(0)`;
* `ContDiffAt.hasRightExpansionAt` (+ `_iteratedDeriv`, `eq_deriv`) — agreement with
  `deriv`/`iteratedDeriv` for C² functions;
* `arcPath` / `HasArcExpansionAt` — the arc layer (ray = `w = 0`).
-/

namespace GlobalizationProofs

namespace Nonsmooth

open Filter Topology Asymptotics

/-- **The one-sided (right) second-order expansion at `0⁺`**:
`ψ(t) = ψ(0) + p·t + (q/2)·t² + o(t²)` as `t → 0⁺`. This is the module's currency; `p` is the
one-sided first directional derivative and `q` the one-sided second, along whichever arc
produced `ψ`. -/
def HasRightExpansionAt (ψ : ℝ → ℝ) (p q : ℝ) : Prop :=
  (fun t => ψ t - ψ 0 - p * t - q / 2 * t ^ 2) =o[𝓝[>] (0 : ℝ)] fun t => t ^ 2

/-- The predicate, unfolded (definitional). -/
theorem HasRightExpansionAt.isLittleO {ψ : ℝ → ℝ} {p q : ℝ} (h : HasRightExpansionAt ψ p q) :
    (fun t => ψ t - ψ 0 - p * t - q / 2 * t ^ 2) =o[𝓝[>] (0 : ℝ)] (fun t => t ^ 2) := h

/-- The `ε`-form: every `ε > 0` eventually bounds the remainder by `ε·t²` on `0⁺`. -/
theorem hasRightExpansionAt_iff {ψ : ℝ → ℝ} {p q : ℝ} :
    HasRightExpansionAt ψ p q ↔
      ∀ ε : ℝ, 0 < ε →
        ∀ᶠ t in 𝓝[>] (0 : ℝ), |ψ t - ψ 0 - p * t - q / 2 * t ^ 2| ≤ ε * t ^ 2 := by
  constructor
  · intro h ε hε
    filter_upwards [isLittleO_iff.mp h.isLittleO hε] with t ht
    simpa [Real.norm_eq_abs, abs_of_nonneg (sq_nonneg t)] using ht
  · intro h
    rw [HasRightExpansionAt, isLittleO_iff]
    intro ε hε
    filter_upwards [h ε hε] with t ht
    simpa [Real.norm_eq_abs, abs_of_nonneg (sq_nonneg t)] using ht

/-! ## Transfer lemmas -/

/-- Transfer along a function equal on the right neighbourhood and at `0`. -/
theorem HasRightExpansionAt.congr_right {ψ ψ' : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt ψ p q) (hev : ψ' =ᶠ[𝓝[>] (0 : ℝ)] ψ) (h0 : ψ' 0 = ψ 0) :
    HasRightExpansionAt ψ' p q := by
  refine h.isLittleO.congr' ?_ EventuallyEq.rfl
  filter_upwards [hev] with t ht
  rw [ht, h0]

/-- Transfer along a pointwise-equal function. -/
theorem HasRightExpansionAt.congr_fun {ψ ψ' : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt ψ p q) (he : ∀ t, ψ' t = ψ t) :
    HasRightExpansionAt ψ' p q :=
  h.congr_right (Eventually.of_forall he) (he 0)

/-- Transfer along coefficient equalities. -/
theorem HasRightExpansionAt.imp_coeff {ψ : ℝ → ℝ} {p q p' q' : ℝ}
    (h : HasRightExpansionAt ψ p q) (hp : p = p') (hq : q = q') :
    HasRightExpansionAt ψ p' q' := hp ▸ hq ▸ h

/-! ## Uniqueness of the coefficients -/

/-- A linear-quadratic that is `o(t²)` on `0⁺` is identically zero in both coefficients. -/
theorem coeff_zero_of_isLittleO {a b : ℝ}
    (h : (fun t => a * t + b * t ^ 2) =o[𝓝[>] (0 : ℝ)] fun t => t ^ 2) : a = 0 ∧ b = 0 := by
  have ha : a = 0 := by
    by_contra ha
    have hapos : 0 < |a| := abs_pos.mpr ha
    have h1 : ∀ᶠ t in 𝓝[>] (0 : ℝ), |a * t + b * t ^ 2| ≤ t ^ 2 := by
      filter_upwards [isLittleO_iff.mp h one_pos] with t ht
      simpa [Real.norm_eq_abs, abs_of_nonneg (sq_nonneg t)] using ht
    have hc : (0 : ℝ) < |a| / (2 * (1 + |b|)) := by positivity
    obtain ⟨t, hbt, ht0, htc⟩ :=
      (h1.and (eventually_mem_set.mpr (Ioo_mem_nhdsGT hc))).exists
    -- |a|·t ≤ |a·t + b·t²| + |b|·t² ≤ (1 + |b|)·t², yet (1 + |b|)·t < |a|/2.
    have htri : |a * t| ≤ |a * t + b * t ^ 2| + |b * t ^ 2| := by
      have h5 := abs_add_le (a * t + b * t ^ 2) (-(b * t ^ 2))
      rw [add_neg_cancel_right, abs_neg] at h5
      exact h5
    rw [abs_mul a t, abs_of_pos ht0] at htri
    rw [abs_mul b (t ^ 2), abs_of_nonneg (sq_nonneg t)] at htri
    have hD : (0 : ℝ) < 1 + |b| := by positivity
    have h4 : t * (1 + |b|) < |a| / 2 := by
      calc t * (1 + |b|) < |a| / (2 * (1 + |b|)) * (1 + |b|) :=
            mul_lt_mul_of_pos_right htc hD
        _ = |a| / 2 := by
            rw [div_mul_eq_mul_div, mul_comm (2 : ℝ) (1 + |b|), ← div_div,
              mul_div_assoc, div_self hD.ne', mul_one]
    nlinarith [mul_pos ht0 ht0, mul_lt_mul_of_pos_left h4 ht0, mul_pos hapos ht0]
  refine ⟨ha, ?_⟩
  by_contra hb
  have hbpos : 0 < |b| := abs_pos.mpr hb
  have h1 : ∀ᶠ t in 𝓝[>] (0 : ℝ), |a * t + b * t ^ 2| ≤ |b| / 2 * t ^ 2 := by
    filter_upwards [isLittleO_iff.mp h (by linarith : (0 : ℝ) < |b| / 2)] with t ht
    simpa [Real.norm_eq_abs, abs_of_nonneg (sq_nonneg t)] using ht
  obtain ⟨t, hbt, ht0⟩ := (h1.and (eventually_mem_set.mpr self_mem_nhdsWithin)).exists
  rw [ha, zero_mul, zero_add, abs_mul b (t ^ 2), abs_of_nonneg (sq_nonneg t)] at hbt
  have ht2 : (0 : ℝ) < t ^ 2 := pow_pos ht0 2
  nlinarith

/-- **Uniqueness**: the one-sided expansion's coefficients are unique — `p` and `q` are
well-defined per arc. -/
theorem HasRightExpansionAt.unique {ψ : ℝ → ℝ} {p q p' q' : ℝ}
    (h : HasRightExpansionAt ψ p q) (h' : HasRightExpansionAt ψ p' q') : p = p' ∧ q = q' := by
  have hd : (fun t => (p' - p) * t + (q' - q) / 2 * t ^ 2) =o[𝓝[>] (0 : ℝ)]
      fun t => t ^ 2 :=
    (h.isLittleO.sub h'.isLittleO).congr (fun t => by ring) fun t => rfl
  obtain ⟨hp, hq⟩ := coeff_zero_of_isLittleO hd
  constructor
  · linarith
  · have hq2 : q' - q = 0 := by
      have h2 : (q' - q) / 2 = 0 := hq
      linarith
    linarith

/-! ## The expansion algebra -/

/-- Sum rule. -/
theorem HasRightExpansionAt.add {ψ₁ ψ₂ : ℝ → ℝ} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasRightExpansionAt ψ₁ p₁ q₁) (h₂ : HasRightExpansionAt ψ₂ p₂ q₂) :
    HasRightExpansionAt (fun t => ψ₁ t + ψ₂ t) (p₁ + p₂) (q₁ + q₂) :=
  (h₁.isLittleO.add h₂.isLittleO).congr (fun t => by ring) fun t => rfl

/-- Scalar rule (`ρ·h` in the composite `φ = f + ρ·h∘c`). -/
theorem HasRightExpansionAt.const_mul {ψ : ℝ → ℝ} {p q : ℝ} (c : ℝ)
    (h : HasRightExpansionAt ψ p q) :
    HasRightExpansionAt (fun t => c * ψ t) (c * p) (c * q) :=
  (h.isLittleO.const_mul_left c).congr (fun t => by ring) fun t => rfl

/-- Negation. -/
theorem HasRightExpansionAt.neg {ψ : ℝ → ℝ} {p q : ℝ} (h : HasRightExpansionAt ψ p q) :
    HasRightExpansionAt (fun t => -ψ t) (-p) (-q) := by
  have h1 := h.const_mul (-1)
  have h2 : HasRightExpansionAt (fun t => -ψ t) (-1 * p) (-1 * q) :=
    h1.congr_fun fun t => by show -ψ t = -1 * ψ t; ring
  exact h2.imp_coeff (by ring) (by ring)

/-- Difference rule. -/
theorem HasRightExpansionAt.sub {ψ₁ ψ₂ : ℝ → ℝ} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasRightExpansionAt ψ₁ p₁ q₁) (h₂ : HasRightExpansionAt ψ₂ p₂ q₂) :
    HasRightExpansionAt (fun t => ψ₁ t - ψ₂ t) (p₁ - p₂) (q₁ - q₂) := by
  have h3 := h₁.add h₂.neg
  have h4 : HasRightExpansionAt (fun t => ψ₁ t - ψ₂ t) (p₁ + -p₂) (q₁ + -q₂) :=
    h3.congr_fun fun t => by show ψ₁ t - ψ₂ t = ψ₁ t + -ψ₂ t; ring
  exact h4.imp_coeff (by ring) (by ring)

/-- A constant has the zero expansion. -/
theorem hasRightExpansionAt_const (a : ℝ) : HasRightExpansionAt (fun _ => a) 0 0 := by
  have h0 : (fun _ : ℝ => (0 : ℝ)) =o[𝓝[>] (0 : ℝ)] fun t : ℝ => t ^ 2 :=
    isLittleO_zero _ _
  exact h0.congr (fun t => by ring) fun t => rfl

/-- A quadratic polynomial is its own expansion, exactly. -/
theorem hasRightExpansionAt_poly (a p q : ℝ) :
    HasRightExpansionAt (fun t => a + p * t + q / 2 * t ^ 2) p q := by
  have h0 : (fun _ : ℝ => (0 : ℝ)) =o[𝓝[>] (0 : ℝ)] fun t : ℝ => t ^ 2 :=
    isLittleO_zero _ _
  exact h0.congr (fun t => by ring_nf) fun t => rfl

/-! ## The value limit and the sign lemmas -/

/-- The expansion forces the right limit of `ψ` at `0` to be `ψ 0`. -/
theorem HasRightExpansionAt.tendsto {ψ : ℝ → ℝ} {p q : ℝ} (h : HasRightExpansionAt ψ p q) :
    Tendsto ψ (𝓝[>] (0 : ℝ)) (𝓝 (ψ 0)) := by
  have hsq : Tendsto (fun t : ℝ => t ^ 2) (𝓝[>] (0 : ℝ)) (𝓝 0) := by
    have h1 : Tendsto (fun t : ℝ => t ^ 2) (𝓝 (0 : ℝ)) (𝓝 ((0 : ℝ) ^ 2)) :=
      (continuous_pow 2).tendsto 0
    simpa using h1.mono_left nhdsWithin_le_nhds
  have hr : Tendsto (fun t => ψ t - ψ 0 - p * t - q / 2 * t ^ 2) (𝓝[>] (0 : ℝ)) (𝓝 0) :=
    h.isLittleO.isBigO.trans_tendsto hsq
  have hpoly : Tendsto (fun t : ℝ => ψ 0 + p * t + q / 2 * t ^ 2) (𝓝[>] (0 : ℝ))
      (𝓝 (ψ 0)) := by
    have hc : Continuous fun t : ℝ => ψ 0 + p * t + q / 2 * t ^ 2 := by continuity
    have h0 : ψ 0 + p * 0 + q / 2 * (0 : ℝ) ^ 2 = ψ 0 := by ring
    simpa [h0] using (hc.tendsto 0).mono_left (nhdsWithin_le_nhds : 𝓝[>] (0 : ℝ) ≤ 𝓝 0)
  have hsum := hr.add hpoly
  rw [zero_add] at hsum
  exact hsum.congr fun t => by ring

/-- A positive value at `0` is eventually positive on `0⁺`. -/
theorem HasRightExpansionAt.eventually_pos_of_pos {ψ : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt ψ p q) (h0 : 0 < ψ 0) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), 0 < ψ t := by
  have hopen : ∀ᶠ y in 𝓝 (ψ 0), 0 < y := by
    have ho : IsOpen {y : ℝ | 0 < y} := isOpen_lt continuous_const continuous_id
    exact ho.eventually_mem h0
  exact h.tendsto.eventually hopen

/-- **The sign lemma**: a vanishing value with a strictly positive one-sided slope is
eventually strictly positive on `0⁺`. This is the engine behind every strict-separation and
split-in-slope case of files 2–3. -/
theorem HasRightExpansionAt.eventually_pos_of_slope_pos {ψ : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt ψ p q) (h0 : ψ 0 = 0) (hp : 0 < p) :
    ∀ᶠ t in 𝓝[>] (0 : ℝ), 0 < ψ t := by
  have hb := (hasRightExpansionAt_iff.mp h) (p / 4) (by positivity)
  have hcpos : (0 : ℝ) < p / (|q| / 2 + p / 4 + 1) := by positivity
  filter_upwards [hb, eventually_mem_set.mpr (Ioo_mem_nhdsGT hcpos)] with t hbt ht
  obtain ⟨ht0, htc⟩ := ht
  rw [h0, sub_zero] at hbt
  have h1 : t * (|q| / 2 + p / 4 + 1) < p := by
    have hD : (0 : ℝ) < |q| / 2 + p / 4 + 1 := by positivity
    calc t * (|q| / 2 + p / 4 + 1)
        < p / (|q| / 2 + p / 4 + 1) * (|q| / 2 + p / 4 + 1) := mul_lt_mul_of_pos_right htc hD
      _ = p := by field_simp
  have h2 : -(p / 4 * t ^ 2) ≤ ψ t - p * t - q / 2 * t ^ 2 := (abs_le.mp hbt).1
  nlinarith [neg_abs_le q, sq_nonneg t, mul_pos ht0 ht0, mul_pos ht0 (sub_pos.mpr h1)]

/-! ## Agreement with `deriv` / `iteratedDeriv` for C² functions -/

/-- **The Taylor step** (the `corrected_27b` route, `Convex.norm_image_sub_le` mean value): a
function with derivative `ψ'` on `[0, δ]` whose derivative is itself differentiable AT `0`
(with value `q`) has the one-sided expansion with `p = ψ' 0` and that `q` — the Peano form,
one-sided, with no continuity assumption on the second derivative. -/
theorem hasRightExpansionAt_of_hasDerivAt {ψ ψ' : ℝ → ℝ} {δ q : ℝ} (hδ : 0 < δ)
    (hf : ∀ t ∈ Set.Icc (0 : ℝ) δ, HasDerivAt ψ (ψ' t) t)
    (hq : HasDerivAt ψ' q 0) :
    HasRightExpansionAt ψ (ψ' 0) q := by
  rw [hasRightExpansionAt_iff]
  intro ε hε
  -- the derivative's own first-order bound at 0
  have hlin : (fun u => ψ' u - ψ' 0 - (u - 0) • q) =o[𝓝 (0 : ℝ)] fun u => u - 0 :=
    hasDerivAt_iff_isLittleO.mp hq
  have hev : ∀ᶠ u in 𝓝 (0 : ℝ), |ψ' u - ψ' 0 - q * u| ≤ ε * |u| := by
    filter_upwards [isLittleO_iff.mp hlin hε] with u hu
    simpa [Real.norm_eq_abs, smul_eq_mul, sub_zero, mul_comm] using hu
  obtain ⟨r, hr, hball⟩ := Metric.eventually_nhds_iff.mp hev
  have hα : (0 : ℝ) < min δ (r / 2) := lt_min hδ (by positivity)
  filter_upwards [eventually_mem_set.mpr (Ioo_mem_nhdsGT hα)] with t ht
  obtain ⟨ht0, htα⟩ := ht
  have htδ : t ≤ δ := le_of_lt (lt_of_lt_of_le htα (min_le_left _ _))
  have htr : t < r := lt_of_lt_of_le htα ((min_le_right _ _).trans (by linarith))
  -- g s := ψ s − ψ'(0)·s − (q/2)·s², with |g'| ≤ ε·t on [0, t]
  set g : ℝ → ℝ := fun s => ψ s - ψ' 0 * s - q / 2 * s ^ 2 with hg
  have hgd : ∀ u ∈ Set.Icc (0 : ℝ) t,
      HasDerivWithinAt g (ψ' u - ψ' 0 - q * u) (Set.Icc (0 : ℝ) t) u := by
    intro u hu
    have huδ : u ∈ Set.Icc (0 : ℝ) δ := ⟨hu.1, hu.2.trans htδ⟩
    have h1 := ((hf u huδ).sub ((hasDerivAt_id u).const_mul (ψ' 0))).sub
      ((hasDerivAt_pow 2 u).const_mul (q / 2))
    have h2 : HasDerivAt g (ψ' u - ψ' 0 - q * u) u := by
      convert h1 using 1
      · funext s
        simp only [hg, Pi.sub_apply, id]
      · push_cast
        norm_num
        ring
    exact h2.hasDerivWithinAt
  have hbound : ∀ u ∈ Set.Icc (0 : ℝ) t, ‖ψ' u - ψ' 0 - q * u‖ ≤ ε * t := by
    intro u hu
    have hur : dist u 0 < r := by
      rw [Real.dist_eq, sub_zero, abs_of_nonneg hu.1]
      exact lt_of_le_of_lt hu.2 htr
    rw [Real.norm_eq_abs]
    calc |ψ' u - ψ' 0 - q * u| ≤ ε * |u| := hball hur
      _ ≤ ε * t := by
          have hut : |u| ≤ t := by rw [abs_of_nonneg hu.1]; exact hu.2
          exact mul_le_mul_of_nonneg_left hut hε.le
  have hkey := (convex_Icc (0 : ℝ) t).norm_image_sub_le_of_norm_hasDerivWithin_le hgd hbound
    (Set.left_mem_Icc.mpr ht0.le) (Set.right_mem_Icc.mpr ht0.le)
  rw [Real.norm_eq_abs, Real.norm_eq_abs] at hkey
  have hgt : g t - g 0 = ψ t - ψ 0 - ψ' 0 * t - q / 2 * t ^ 2 := by
    simp only [hg]
    ring
  rw [hgt] at hkey
  calc |ψ t - ψ 0 - ψ' 0 * t - q / 2 * t ^ 2| ≤ ε * t * |t - 0| := hkey
    _ = ε * t ^ 2 := by rw [sub_zero, abs_of_pos ht0]; ring

/-- **Agreement with `deriv` for C² functions**: a function `ContDiffAt ℝ 2` at `0` has the
one-sided expansion with `p = deriv ψ 0`, `q = deriv (deriv ψ) 0` — the predicate recovers
the classical coefficients whenever they exist, so it extends the classical calculus rather
than competing with it. -/
theorem _root_.ContDiffAt.hasRightExpansionAt {ψ : ℝ → ℝ} (h : ContDiffAt ℝ 2 ψ 0) :
    HasRightExpansionAt ψ (deriv ψ 0) (deriv (deriv ψ) 0) := by
  -- differentiability on a neighbourhood, from C² at the point
  have h1 : ∀ᶠ t in 𝓝 (0 : ℝ), ContDiffAt ℝ 2 ψ t := h.eventually (by simp)
  have h2 : ∀ᶠ t in 𝓝 (0 : ℝ), HasDerivAt ψ (deriv ψ t) t := by
    filter_upwards [h1] with t ht
    exact (ht.differentiableAt (by norm_num)).hasDerivAt
  obtain ⟨r, hr, hball⟩ := Metric.eventually_nhds_iff.mp h2
  have hf : ∀ t ∈ Set.Icc (0 : ℝ) (r / 2), HasDerivAt ψ (deriv ψ t) t := by
    intro t ht
    refine hball ?_
    rw [Real.dist_eq, sub_zero, abs_of_nonneg ht.1]
    linarith [ht.2]
  -- the derivative is differentiable at 0, from C² at the point
  have hd1 : ContDiffAt ℝ 1 (deriv ψ) 0 := h.derivWithin (by norm_num)
  have hd2 : DifferentiableAt ℝ (deriv ψ) 0 := hd1.differentiableAt (by norm_num)
  exact hasRightExpansionAt_of_hasDerivAt (by positivity : (0 : ℝ) < r / 2) hf hd2.hasDerivAt

/-- Agreement restated against `iteratedDeriv`: `q = iteratedDeriv 2 ψ 0`. -/
theorem _root_.ContDiffAt.hasRightExpansionAt_iteratedDeriv {ψ : ℝ → ℝ}
    (h : ContDiffAt ℝ 2 ψ 0) :
    HasRightExpansionAt ψ (deriv ψ 0) (iteratedDeriv 2 ψ 0) := by
  have h1 := h.hasRightExpansionAt
  have h2 : iteratedDeriv 2 ψ = deriv (deriv ψ) := by
    rw [iteratedDeriv_succ, iteratedDeriv_one]
  rwa [h2]

/-- Uniqueness against the classical coefficients: any one-sided expansion of a C² function
IS the classical one. -/
theorem HasRightExpansionAt.eq_deriv {ψ : ℝ → ℝ} {p q : ℝ}
    (hexp : HasRightExpansionAt ψ p q) (h : ContDiffAt ℝ 2 ψ 0) :
    p = deriv ψ 0 ∧ q = iteratedDeriv 2 ψ 0 :=
  hexp.unique h.hasRightExpansionAt_iteratedDeriv

/-! ## The arc layer

The parabolic arc `t ↦ x + t·d + (t²/2)·w` (decision note
`proofs/lean/notes/nonsmooth-arc-decision.md`): the SQP SOC trial `x + p + s`
(`src/sqp/sqp_solver.cpp:11652`) lies on such an arc with `w` carrying the correction; the
straight line of the certificate's REFUTE mode (`second_order_certificate.h:19-24`) is the
`w = 0` case. Everything above applies to `φ ∘ arc` unchanged. -/

variable {E : Type*} [NormedAddCommGroup E] [NormedSpace ℝ E]

/-- The parabolic arc through `x` with velocity `d` and acceleration `w`. -/
noncomputable def arcPath (x d w : E) (t : ℝ) : E := x + t • d + (t ^ 2 / 2) • w

@[simp] theorem arcPath_zero (x d w : E) : arcPath x d w 0 = x := by
  simp [arcPath]

/-- A ray is the `w = 0` arc. -/
@[simp] theorem arcPath_ray (x d : E) (t : ℝ) : arcPath x d 0 t = x + t • d := by
  simp [arcPath]

/-- **The arc expansion** (the predicate the module is named for): `φ` admits a one-sided
second-order expansion along the arc `(x, d, w)` with coefficients `p, q`. Per-arc: one fixed
`(x, d, w)`, no uniformity claimed. -/
def HasArcExpansionAt (φ : E → ℝ) (x d w : E) (p q : ℝ) : Prop :=
  HasRightExpansionAt (fun t => φ (arcPath x d w t)) p q

/-- The ray (straight-line) reading: along `w = 0` the predicate is exactly the one-sided
expansion of `t ↦ φ (x + t·d)` — the certificate's REFUTE-mode object. -/
theorem hasArcExpansionAt_ray_iff {φ : E → ℝ} {x d : E} {p q : ℝ} :
    HasArcExpansionAt φ x d 0 p q ↔
      HasRightExpansionAt (fun t => φ (x + t • d)) p q := by
  unfold HasArcExpansionAt
  constructor <;> intro h <;> exact h.congr_fun fun t => by simp

/-- Arc expansions add (the composite `φ = f + ρ·h∘c` assembles along one arc). -/
theorem HasArcExpansionAt.add {φ₁ φ₂ : E → ℝ} {x d w : E} {p₁ q₁ p₂ q₂ : ℝ}
    (h₁ : HasArcExpansionAt φ₁ x d w p₁ q₁) (h₂ : HasArcExpansionAt φ₂ x d w p₂ q₂) :
    HasArcExpansionAt (fun y => φ₁ y + φ₂ y) x d w (p₁ + p₂) (q₁ + q₂) :=
  HasRightExpansionAt.add h₁ h₂

/-- Arc expansions scale. -/
theorem HasArcExpansionAt.const_mul {φ : E → ℝ} {x d w : E} {p q : ℝ} (c : ℝ)
    (h : HasArcExpansionAt φ x d w p q) :
    HasArcExpansionAt (fun y => c * φ y) x d w (c * p) (c * q) :=
  HasRightExpansionAt.const_mul c h

/-- Arc-expansion coefficients are unique (per arc). -/
theorem HasArcExpansionAt.unique {φ : E → ℝ} {x d w : E} {p q p' q' : ℝ}
    (h : HasArcExpansionAt φ x d w p q) (h' : HasArcExpansionAt φ x d w p' q') :
    p = p' ∧ q = q' :=
  HasRightExpansionAt.unique h h'

end Nonsmooth

end GlobalizationProofs

import Mathlib

/-!
# SQ-1 layers 1+2: the Cauchy-decrease safeguard contract and the Δ° reset well-ordering

Menu entry SQ-1 (`proofs/lean/notes/globalization-menu.md` §2), the strat-audit F12 program.
Code pinned at `m8-api-round` @ f651ed1f8. These are statements about the v0.2.1 REPAIR
(disposition LABEL+SAFEGUARD: ship the Cauchy safeguard and the Δ° reset with these statements),
not proofs that the shipped code has the properties — the shipped code is the GAP:

* Gap (i), no decrease condition on any offered step class: the funnel judge applies only the
  non-finite guard and Eqs. (8)/(10)/(11)/(12)/(13) (`src/sqp/globalization/funnel.cpp:47-114`);
  the inexact-QP acceptance checks residuals/signs/curvature at κ = 0.1 but no decrease
  (`include/hven/detail/sqp/qp_inexact_acceptance.h:39-64`); the failed-QP gate asks only
  `pred > 0` OR violation-halving (`src/sqp/sqp_solver.cpp:11236-11238`,
  `kFailureStepViolationFactor = 0.5`, `include/hven/detail/sqp/globalization/trust_region.h:67`).
* Gap (ii), no start-of-major radius reset to a floor Δ°: the radius only shrinks
  (`trust_region.h:28`, `kTrShrinkFactor = 0.5`) or conditionally grows (`trust_region.h:37-55`);
  `trust_region_min` is an exit floor (`sqp_solver.cpp:12449`, `shrink_hits_floor`), not Δ°.
  0.2.1 adds the reset behind the experimental key `sqp.trust_region_reset` (off by default):
  `max(Δ_carried, Δ°)` with `Δ° = max(trust_region_min, 0.1·trust_region_initial)`
  (`SqpSolverImpl::start_of_iteration_radius`), i.e. C3 with a per-solve constant Δ°; the gap
  stands for the default.

**Published reference.** KLV26 Theorem 2 / Lemmas 4-5 and Remark 1 (the global-QP-solution
hypothesis may be replaced by a Cauchy-point decrease); FLT02 Lemma 5 / Theorem 7 (the lineage);
GT 2010 (2.24) — re-verified in the held PDF by this pass: the modified Cauchy condition reads
`δ_k^{f,t} = m_k(x_k+n_k) − m_k(x_k+n_k+t_k) ≥ κ_tC · π_k · min(π_k/(1+‖G_k‖), Δ_k)` with
`κ_tC ∈ (0,1)` and `π_k` the (projected-gradient) optimality measure. The contract below is
exactly that form, with `π_k ↦ gΔ` (the criticality measure the safeguard reads) and
`‖G_k‖ ↦ Hb` (a bound on the model Hessian's norm).

## Layer 1 — the contract (`CauchyContract`): a 1-D proof plus an UNPROVED code contract

`cauchy_ray_value` is the classical computation: the quadratic model along the steepest-descent
ray achieves the contract with `c₁ = 1/2` at the Cauchy step `t_C = min(gΔ/(1+Hb), Δ)`.
`dominating_pred_contract` is the safeguard's acceptance route: ANY offered step whose predicted
decrease dominates the Cauchy value satisfies the contract. `qp1d_global_contract` is the
menu's "global QP solution satisfies it" in the ONE-dimensional model only (the dimension of
F12's witness). The multidimensional and all-step-class content — feasibility of the projected
Cauchy point and dominance by the returned kernel step — lives in code hypotheses C1–C2 below,
which are the MAIN solver obligations the menu requested, not plumbing; they are NOT proved
here. The F12 witness (`q(d) = −d − d²/2` on `|d| ≤ Δ`, `1 < Δ < 2`, at `d = −Δ`) is a
certified LOCAL minimizer (`f12_witness_local_min`) with NEGATIVE predicted decrease
(`f12_witness_pred_neg`), and the contract excludes it for every `c₁ > 0`
(`f12_witness_excluded`) while the global solution of the same QP passes (`f12_global_min`,
`f12_global_contract`). **F12 classification: a genuine CONDITIONAL code-path vulnerability,
not an exhibited solver run** — the shipped judge would accept it (switching fails at
`pred_df < 0`, `funnel.cpp:86`; a sufficiently feasible trial passes the h-type test
`:98-110`), but nothing here proves the shipped QP kernel reaches that boundary local
minimizer from a shipped seed.

## Layer 2 — the Δ° reset well-ordering, CONDITIONAL on a uniform acceptance radius

The inner loop (trial radii `Δ0·γ^j`, first acceptance taken — the driver's reject/shrink loop,
`trust_region.h:28`) is modelled by a per-major acceptance predicate with a positive acceptance
radius `Δacc` (every positive radius `≤ Δacc` is accepted). **That positive, ultimately uniform
`Δacc` is essentially KLV26 Lemma 5's obligation ("for Δ sufficiently small", p.340; FLT02
Lemma 5) — the hard analytic result. It is a HYPOTHESIS of every theorem below, not something
they establish; consequently the Δ° reset is NOT a proved solver repair until C1–C2 and the
uniform acceptance radius are established, and the reset theorems give a conditional lower
bound only.** Then:
* `inner_loop_finite`: each major's loop accepts after finitely many shrinks;
* `accepted_radius_lb`: the accepted radius is at least `min(Δ0, γ·Δacc)` — with the Δ° reset
  (`Δ0 ≥ Δ°`) a HISTORY-INDEPENDENT per-major lower bound `min(Δ°, γ·Δacc)`;
* `reset_radii_not_vanishing` / `reset_radii_not_summable`: under the reset and a uniform
  acceptance radius, accepted radii are bounded below by a positive constant, so they neither
  tend to 0 nor form a summable series — the structural fact FLT02 Theorem 7's proof draws from
  its Lemma 5 neighbourhood argument (the contradiction there starts from radii summable-forced
  to 0);
* `carry_forward_vanishing_run`: WITHOUT the reset (start radius carried from the previous
  major, hven's shipped policy), a legal run exists — every major's inner loop finite, every
  per-major acceptance radius positive — whose accepted radii tend to 0 and are summable. The
  per-major bound is lost because the start radius inherits the whole history. This is the
  justification for the reset as a repair, not a statement that hven reaches this run.

## Code hypotheses (asserts/tests once the safeguard and reset ship)

C1. The safeguard evaluates `pred(d) ≥ c₁·gΔ·min(gΔ/(1+Hb), Δ)` with ONE `(c₁, gΔ, Hb)`
    convention on every offered step class — kOptimal, kInexact
    (`qp_inexact_acceptance.h:39-64`), and the failed-QP trial (`sqp_solver.cpp:11236-11238`) —
    with `pred` the same `ctx.pred_df` the funnel reads (`sqp_solver.cpp:11415-11416`).
C2. `gΔ` and `Hb` are computed so that the Cauchy ray value is dominated by the kernel's
    accepted step: a global QP solution dominates every QP-feasible step, so C2 holds whenever
    the projected Cauchy step is QP-feasible; for inexact/failed classes the safeguard itself is
    the gate (an offered step failing it is rejected, not repaired).
C3. The Δ° reset sets the start-of-major radius to `max(Δ_carried, Δ°)` (or `Δ°` exactly) with
    a compile-time `Δ° > trust_region_min > 0`; the shrink factor stays `γ = 1/2`
    (`trust_region.h:28`).
C4. Exact arithmetic (as everywhere in this tree): IEEE rounding and overflow are not modelled.
-/

namespace GlobalizationProofs

namespace SqpCauchy

open Filter Topology

/-! ## Layer 1: the Cauchy-decrease safeguard contract -/

/-- The safeguard contract, GT 2010 (2.24) form (display re-verified in the held PDF): the
predicted decrease of an offered step is at least `c₁ · gΔ · min(gΔ/(1+Hb), Δ)`, with `gΔ ≥ 0`
the criticality measure (GT's `π_k`), `Hb ≥ 0` a bound on the model Hessian norm (GT's
`‖G_k‖`), and `Δ` the trust-region radius. Nondecreasing in `Δ` by construction. -/
def CauchyContract (c₁ gΔ Hb Δ pred : ℝ) : Prop :=
  c₁ * (gΔ * min (gΔ / (1 + Hb)) Δ) ≤ pred

/-- The contract's threshold is positive at a non-critical iterate (`gΔ > 0`, `Δ > 0`,
`c₁ > 0`) — so the contract genuinely excludes zero- and negative-pred steps there. -/
theorem contract_threshold_pos {c₁ gΔ Hb Δ : ℝ} (hc : 0 < c₁) (hg : 0 < gΔ) (hH : 0 ≤ Hb)
    (hΔ : 0 < Δ) : 0 < c₁ * (gΔ * min (gΔ / (1 + Hb)) Δ) := by
  have h1 : (0 : ℝ) < 1 + Hb := by linarith
  exact mul_pos hc (mul_pos hg (lt_min (div_pos hg h1) hΔ))

/-- **The Cauchy-ray value.** The exact quadratic model along the steepest-descent ray,
`t ↦ gΔ·t − (t²/2)·Hb` (decrease form), evaluated at the Cauchy step
`t_C = min(gΔ/(1+Hb), Δ)`, is at least `(1/2)·gΔ·t_C` — the contract value at `c₁ = 1/2`.
The classical computation behind CGT 2000 Theorem 6.3.1 / GT 2010 (2.20)→(2.24). -/
theorem cauchy_ray_value {gΔ Hb Δ : ℝ} (hg : 0 ≤ gΔ) (hH : 0 ≤ Hb) (hΔ : 0 ≤ Δ) :
    (1 / 2) * (gΔ * min (gΔ / (1 + Hb)) Δ) ≤
      gΔ * min (gΔ / (1 + Hb)) Δ - (min (gΔ / (1 + Hb)) Δ) ^ 2 / 2 * Hb := by
  set t := min (gΔ / (1 + Hb)) Δ with ht
  have h1 : (0 : ℝ) < 1 + Hb := by linarith
  have ht0 : 0 ≤ t := le_min (div_nonneg hg h1.le) hΔ
  have htle : t ≤ gΔ / (1 + Hb) := min_le_left _ _
  -- t·(1+Hb) ≤ gΔ, hence t·Hb ≤ gΔ, hence t²·Hb ≤ t·gΔ
  have key : t * (1 + Hb) ≤ gΔ := (le_div_iff₀ h1).mp htle
  nlinarith [mul_le_mul_of_nonneg_left key ht0]

/-- **The safeguard's acceptance route**: any offered step whose predicted decrease dominates
the Cauchy-ray value satisfies the contract with `c₁ = 1/2`. (With code hypothesis C2 this is
"the global QP solution satisfies the contract" in any dimension: a global solution dominates
every QP-feasible step, the projected Cauchy step included.) -/
theorem dominating_pred_contract {gΔ Hb Δ pred : ℝ} (hg : 0 ≤ gΔ) (hH : 0 ≤ Hb) (hΔ : 0 ≤ Δ)
    (hdom : gΔ * min (gΔ / (1 + Hb)) Δ - (min (gΔ / (1 + Hb)) Δ) ^ 2 / 2 * Hb ≤ pred) :
    CauchyContract (1 / 2) gΔ Hb Δ pred :=
  le_trans (cauchy_ray_value hg hH hΔ) hdom

/-- **The global QP solution satisfies the contract — one-dimensional model** (the dimension of
F12's witness). If `d*` globally minimizes `q(d) = g·d + (d²/2)·h` over `|d| ≤ Δ`, then its
predicted decrease `pred = −q(d*)` satisfies the contract at `c₁ = 1/2`, `gΔ = |g|`,
`Hb = |h|`. -/
theorem qp1d_global_contract {g h Δ dstar : ℝ} (hΔ : 0 ≤ Δ) (_hball : |dstar| ≤ Δ)
    (hglob : ∀ d, |d| ≤ Δ → g * dstar + dstar ^ 2 / 2 * h ≤ g * d + d ^ 2 / 2 * h) :
    CauchyContract (1 / 2) |g| |h| Δ (-(g * dstar + dstar ^ 2 / 2 * h)) := by
  set t := min (|g| / (1 + |h|)) Δ with htdef
  have h1 : (0 : ℝ) < 1 + |h| := by positivity
  have ht0 : 0 ≤ t := le_min (div_nonneg (abs_nonneg g) h1.le) hΔ
  have htΔ : t ≤ Δ := min_le_right _ _
  -- the Cauchy trial point: d = −sign(g)·t, realized by case analysis on the sign of g
  obtain ⟨d, hdball, hdval⟩ : ∃ d, |d| ≤ Δ ∧ g * d = -(|g| * t) ∧ d ^ 2 ≤ t ^ 2 := by
    rcases le_or_gt 0 g with hgpos | hgneg
    · exact ⟨-t, by rwa [abs_neg, abs_of_nonneg ht0], by rw [abs_of_nonneg hgpos]; ring,
        by rw [neg_pow]; norm_num⟩
    · exact ⟨t, by rwa [abs_of_nonneg ht0], by rw [abs_of_neg hgneg]; ring, le_rfl⟩
  have hq : g * d + d ^ 2 / 2 * h ≤ -(|g| * t) + t ^ 2 / 2 * |h| := by
    have habs : d ^ 2 / 2 * h ≤ t ^ 2 / 2 * |h| := by
      calc d ^ 2 / 2 * h ≤ d ^ 2 / 2 * |h| := by
            exact mul_le_mul_of_nonneg_left (le_abs_self h) (by positivity)
        _ ≤ t ^ 2 / 2 * |h| := by
            exact mul_le_mul_of_nonneg_right (by linarith [hdval.2]) (abs_nonneg h)
    linarith [hdval.1]
  have hchain := le_trans (hglob d hdball) hq
  have hray := cauchy_ray_value (abs_nonneg g) (abs_nonneg h) hΔ
  unfold CauchyContract
  rw [← htdef] at hray ⊢
  linarith

/-! ### The F12 witness, stated against the shipped model

`q(d) = −d − d²/2` on `|d| ≤ Δ`, `1 < Δ < 2` (so `g = −1`, `h = −1`, `gΔ = 1`, `Hb = 1`),
at `d = −Δ`: a certified local minimizer of the QP whose predicted decrease is NEGATIVE, and
which the shipped funnel accepts as an h-type step when `h_new ≤ βτ` (the switching test
`pred_df ≥ δh²` fails at `pred_df < 0`, `funnel.cpp:86`, and nothing else reads `pred_df` —
gap (i)). The contract excludes it; the same QP's global solution passes. -/

/-- The F12 witness's predicted decrease is negative: `pred(−Δ) = Δ²/2 − Δ < 0` for `Δ < 2`. -/
theorem f12_witness_pred_neg {Δ : ℝ} (h1 : 1 < Δ) (h2 : Δ < 2) :
    -((-1) * (-Δ) + (-Δ) ^ 2 / 2 * (-1)) < 0 := by nlinarith

/-- The F12 witness is a local minimizer: `q(−Δ) ≤ q(d)` for every `d` in the (nonempty, since
`Δ > 1`) left-end neighbourhood `[−Δ, Δ−2]` of the ball. -/
theorem f12_witness_local_min {Δ : ℝ} (h1 : 1 < Δ) (_h2 : Δ < 2) :
    -Δ < Δ - 2 ∧ ∀ d, -Δ ≤ d → d ≤ Δ - 2 →
      (-1) * (-Δ) + (-Δ) ^ 2 / 2 * (-1) ≤ (-1) * d + d ^ 2 / 2 * (-1) := by
  refine ⟨by linarith, fun d hd1 hd2 => ?_⟩
  nlinarith [mul_nonneg (by linarith : (0:ℝ) ≤ d + Δ) (by linarith : (0:ℝ) ≤ Δ - d - 2)]

/-- **The contract excludes the F12 witness** for every `c₁ > 0`: at `gΔ = 1`, `Hb = 1` the
threshold is `c₁·min(1/2, Δ) > 0` while the witness's `pred` is negative. -/
theorem f12_witness_excluded {Δ c₁ : ℝ} (h1 : 1 < Δ) (h2 : Δ < 2) (hc : 0 < c₁) :
    ¬ CauchyContract c₁ 1 1 Δ (-((-1) * (-Δ) + (-Δ) ^ 2 / 2 * (-1))) := by
  unfold CauchyContract
  push Not
  have hmin : min ((1 : ℝ) / (1 + 1)) Δ = 1 / 2 := by
    rw [show (1 : ℝ) / (1 + 1) = 1 / 2 by norm_num]
    exact min_eq_left (by linarith)
  rw [hmin]
  have hpred : -((-1) * (-Δ) + (-Δ) ^ 2 / 2 * (-1)) < 0 := by nlinarith
  have hthr : 0 < c₁ * (1 * (1 / 2 : ℝ)) := by positivity
  linarith

/-- The same QP's global solution is `d = Δ` (it minimizes `q` over the ball)… -/
theorem f12_global_min {Δ : ℝ} (_h1 : 1 < Δ) {d : ℝ} (hd : |d| ≤ Δ) :
    (-1) * Δ + Δ ^ 2 / 2 * (-1) ≤ (-1) * d + d ^ 2 / 2 * (-1) := by
  rw [abs_le] at hd
  nlinarith [mul_nonneg (by linarith : (0:ℝ) ≤ Δ - d) (by linarith : (0:ℝ) ≤ 1 + (d + Δ) / 2)]

/-- …and it SATISFIES the contract (via `qp1d_global_contract` at `g = h = −1`): the exclusion
is of the spurious local answer, not of the step class. -/
theorem f12_global_contract {Δ : ℝ} (h0 : 0 ≤ Δ) (h1 : 1 < Δ) :
    CauchyContract (1 / 2) 1 1 Δ (-((-1) * Δ + Δ ^ 2 / 2 * (-1))) := by
  have := qp1d_global_contract (g := -1) (h := -1) (Δ := Δ) (dstar := Δ) h0
    (le_of_eq (abs_of_nonneg h0)) (fun d hd => f12_global_min h1 hd)
  simpa using this

/-! ## Layer 2: the Δ° reset well-ordering -/

/-- **Inner-loop finiteness.** With shrink factor `γ ∈ (0,1)`, start radius `Δ0 > 0` and a
positive acceptance radius `Δacc` (every positive trial radius `≤ Δacc` is accepted — the
analytic hypothesis layer 3 must discharge, FLT02 Lemma 5 / KLV26 Lemma 5), the reject/shrink
loop (`trust_region.h:28`) accepts after finitely many shrinks. -/
theorem inner_loop_finite {γ Δ0 Δacc : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) (hΔ0 : 0 < Δ0)
    (hacc : 0 < Δacc) (Acc : ℝ → Prop) (hAcc : ∀ Δ, 0 < Δ → Δ ≤ Δacc → Acc Δ) :
    ∃ j, Acc (Δ0 * γ ^ j) := by
  obtain ⟨n, hn⟩ := exists_pow_lt_of_lt_one (div_pos hacc hΔ0) hγ1
  exact ⟨n, hAcc _ (mul_pos hΔ0 (pow_pos hγ0 n))
    (le_of_lt (by rwa [← lt_div_iff₀' hΔ0]))⟩

/-- **The accepted radius's history-independent lower bound.** If the inner loop accepts at the
FIRST accepted rung `j` (`hleast`), the accepted radius `Δ0·γ^j` is at least
`min(Δ0, γ·Δacc)`: either no shrink happened (`j = 0`, radius `= Δ0`), or the last rejected
rung exceeded `Δacc`, so the accepted one exceeds `γ·Δacc`. With the Δ° reset (`Δ0 ≥ Δ°`) this
is `min(Δ°, γ·Δacc)` — independent of every earlier major. -/
theorem accepted_radius_lb {γ Δ0 Δacc : ℝ} (hγ0 : 0 < γ) (hΔ0 : 0 < Δ0) (Acc : ℝ → Prop)
    (hAcc : ∀ Δ, 0 < Δ → Δ ≤ Δacc → Acc Δ) {j : ℕ}
    (hleast : ∀ i < j, ¬ Acc (Δ0 * γ ^ i)) :
    min Δ0 (γ * Δacc) ≤ Δ0 * γ ^ j := by
  cases j with
  | zero => simp
  | succ i =>
    have hrej := hleast i (Nat.lt_succ_self i)
    have hpos : 0 < Δ0 * γ ^ i := mul_pos hΔ0 (pow_pos hγ0 i)
    have hbig : Δacc < Δ0 * γ ^ i := by
      by_contra hle
      exact hrej (hAcc _ hpos (not_lt.mp hle))
    calc min Δ0 (γ * Δacc) ≤ γ * Δacc := min_le_right _ _
      _ ≤ γ * (Δ0 * γ ^ i) := by nlinarith
      _ = Δ0 * γ ^ (i + 1) := by ring

/-- **Under the reset, accepted radii cannot vanish**: if every major starts at `≥ Δ° > 0`,
accepts at its first accepted rung against a uniform acceptance radius `Δacc > 0`, then every
accepted radius is `≥ min(Δ°, γ·Δacc) > 0`, so the accepted-radius sequence does not tend
to 0. -/
theorem reset_radii_not_vanishing {γ Δfloor Δacc : ℝ} (hγ0 : 0 < γ) (hfl : 0 < Δfloor)
    (hacc : 0 < Δacc) (Δstart rad : ℕ → ℝ) (Acc : ℕ → ℝ → Prop)
    (hreset : ∀ k, Δfloor ≤ Δstart k)
    (hAcc : ∀ k Δ, 0 < Δ → Δ ≤ Δacc → Acc k Δ)
    (hrad : ∀ k, ∃ j, rad k = Δstart k * γ ^ j ∧ ∀ i < j, ¬ Acc k (Δstart k * γ ^ i)) :
    ¬ Tendsto rad atTop (𝓝 0) := by
  have hlb : ∀ k, min Δfloor (γ * Δacc) ≤ rad k := by
    intro k
    obtain ⟨j, hj, hleast⟩ := hrad k
    rw [hj]
    calc min Δfloor (γ * Δacc) ≤ min (Δstart k) (γ * Δacc) :=
          min_le_min (hreset k) le_rfl
      _ ≤ Δstart k * γ ^ j :=
          accepted_radius_lb hγ0 (lt_of_lt_of_le hfl (hreset k)) (Acc k) (hAcc k) hleast
  intro htend
  have hc : 0 < min Δfloor (γ * Δacc) := lt_min hfl (mul_pos hγ0 hacc)
  obtain ⟨N, hN⟩ := (Metric.tendsto_atTop.mp htend) (min Δfloor (γ * Δacc)) hc
  have := hN N le_rfl
  rw [Real.dist_eq, sub_zero] at this
  exact absurd (lt_of_le_of_lt (le_abs_self _) this) (not_lt.mpr (hlb N))

/-- **Under the reset, accepted radii are not summable** (the premise FLT02 Theorem 7's
contradiction starts from — radii summable-forced to 0 — is structurally unreachable). -/
theorem reset_radii_not_summable {γ Δfloor Δacc : ℝ} (hγ0 : 0 < γ) (hfl : 0 < Δfloor)
    (hacc : 0 < Δacc) (Δstart rad : ℕ → ℝ) (Acc : ℕ → ℝ → Prop)
    (hreset : ∀ k, Δfloor ≤ Δstart k)
    (hAcc : ∀ k Δ, 0 < Δ → Δ ≤ Δacc → Acc k Δ)
    (hrad : ∀ k, ∃ j, rad k = Δstart k * γ ^ j ∧ ∀ i < j, ¬ Acc k (Δstart k * γ ^ i)) :
    ¬ Summable rad := fun hsum =>
  reset_radii_not_vanishing hγ0 hfl hacc Δstart rad Acc hreset hAcc hrad hsum.tendsto_atTop_zero

/-- **Without the reset the bound is lost** (the carry-forward policy, hven as shipped: the next
major starts at the radius the last one accepted — shrink-only across rejections,
`trust_region.h:28`, no Δ°). A legal run exists — every major's acceptance radius positive,
every inner loop finite (exactly one shrink), the accepted radius carried forward — whose
accepted radii tend to 0 and are summable. The per-major acceptance radii decay with the
history; nothing in the shipped policy forbids that (bounding them below uniformly is exactly
layer 3's Lemma 5 argument, which gap (i) blocks for unguarded steps). Rule-level (kind B):
this is the justification for the Δ° reset as a repair, not a reachability claim about a
shipped solve. -/
theorem carry_forward_vanishing_run :
    ∃ (Δstart Δacc rad : ℕ → ℝ) (Acc : ℕ → ℝ → Prop),
      (∀ k, 0 < Δacc k) ∧
      (∀ k Δ, 0 < Δ → Δ ≤ Δacc k → Acc k Δ) ∧
      (∀ k, ∃ j, rad k = Δstart k * (1/2 : ℝ) ^ j ∧ Acc k (Δstart k * (1/2) ^ j) ∧
        ∀ i < j, ¬ Acc k (Δstart k * (1/2) ^ i)) ∧
      (Δstart 0 = 1 ∧ ∀ k, Δstart (k + 1) = rad k) ∧
      Tendsto rad atTop (𝓝 0) ∧ Summable rad := by
  refine ⟨fun k => (1/2 : ℝ) ^ k, fun k => (1/2 : ℝ) ^ (k + 1), fun k => (1/2 : ℝ) ^ (k + 1),
    fun k Δ => Δ ≤ (1/2 : ℝ) ^ (k + 1), fun k => by positivity, fun k Δ _ h => h,
    fun k => ⟨1, by ring, by rw [show (1/2:ℝ)^k * (1/2)^1 = (1/2)^(k+1) by ring], ?_⟩,
    ⟨by norm_num, fun k => rfl⟩, ?_, ?_⟩
  · intro i hi
    interval_cases i
    show ¬ ((1/2 : ℝ) ^ k * (1/2) ^ 0 ≤ (1/2) ^ (k + 1))
    push Not
    rw [pow_zero, mul_one, pow_succ]
    nlinarith [pow_pos (by norm_num : (0:ℝ) < 1/2) k]
  · have := tendsto_pow_atTop_nhds_zero_of_lt_one (by norm_num : (0:ℝ) ≤ 1/2)
      (by norm_num : (1/2 : ℝ) < 1)
    exact this.comp (tendsto_add_atTop_nat 1)
  · exact (summable_geometric_of_lt_one (by norm_num) (by norm_num)).comp_injective
      (add_left_injective 1)

end SqpCauchy

end GlobalizationProofs

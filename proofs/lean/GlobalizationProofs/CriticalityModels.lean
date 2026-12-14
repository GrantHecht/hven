import GlobalizationProofs.SqpCriticality
import GlobalizationProofs.FilterCriticality

/-!
# Consistency models for the criticality headlines (N4, lead's standing requirement 2026-12-14)

The hypothesis sets of `sq1_trichotomy` / `sq1_trichotomy_with_hb` (SQ-1, funnel) and
`wb_theorem2` (IF-2, filter) are large; this file shows each set is CONSISTENT by exhibiting a
small concrete `CriticalityRun` satisfying EVERY hypothesis and invoking the theorem on it, so
the headlines are demonstrably non-vacuous.

* **SQ-1 model** (`sqRun`): the stationary feasible-critical run on `Unit` — every measure 0,
  `pred ≡ 0`, `crit ≡ 0`, every major an accepted f-step at radius 1. The funnel switching
  (KLV24 (10)) is non-strict with no `m < 0` clause, so a zero-progress f-step is genuinely
  acceptable; all seven L-rows hold with constants 1 (and `γ = 1/2`). The trichotomy's second
  disjunct is realized with `crit ≡ 0 < ε` on the all-f run.
* **IF-2 model** (`ifRun`): a genuinely DESCENDING run on `ℝ` — a stationary run cannot
  satisfy IF-2's rows (`hL4` forces `m < 0` at `θ = 0`, and IL7φ's quadratic upper bound
  fails for a constant `φ` with positive `pred`), so the model halves the iterate each major:
  `x_k = 2^{-k}`, `θ ≡ 0`, `φ = x²`, `pred(x, α) = x²·α`, `crit = x²`, every major a full
  f-step. WB05's (9) is strict, which is why descent is forced; `s_φ = 1` keeps the rpow
  arithmetic closed.

Both models are committed and audited (three standard axioms); neither weakened any
hypothesis — had a set been unsatisfiable, that would have been a finding for the lead, not a
patch. The only finding of the exercise is the structural one recorded above: IF-2's rows
exclude stationary models while SQ-1's admit them, which is exactly the strict-vs-non-strict
switching difference between WB05 (9) and KLV24 (10).

**Classification (lead's standing rule, 2026-12-14): RULE-LEVEL, both models** — each is a
property of the acceptance relation and the run predicate only, on toy oracle data no shipped
solver produces (a `Unit` problem; an exact-halving scalar recursion). They demonstrate the
hypothesis sets are consistent (the headline theorems are non-vacuous); they claim NOTHING
about any solver run reaching such data, and nothing about the shipped system satisfying the
IL/L rows.
-/

namespace GlobalizationProofs

namespace CriticalityModels

open Filter Topology SqpQuadratic SqpCriticality FilterCriticality

/-! ## The SQ-1 (funnel) model: stationary and feasible-critical -/

/-- The trivial oracle on `Unit`: everything 0. -/
noncomputable def sqD : CritData Unit where
  meas _ := ⟨0, 0, le_rfl⟩
  trial _ _ := ()
  pred _ _ := 0
  crit _ := 0
  crit_nonneg _ := le_rfl

/-- Funnel constants: `τ̄ = 1`, `κ̄ = 2`, `β = κ = 1/2`, `δ = 1`. -/
noncomputable def sqP : FunnelParams where
  τbar := 1
  κbar := 2
  β := 1/2
  κ := 1/2
  δ := 1
  hτbar := one_pos
  hκbar := one_lt_two
  hβ0 := by norm_num
  hβ1 := by norm_num
  hκ0 := by norm_num
  hκ1 := by norm_num
  hδ := one_pos

/-- The stationary run: constant state, every major an accepted f-step at radius 1. The funnel
switching (non-strict, no `m < 0` clause) accepts the zero-progress step: `δ·0² ≤ −(−0)`. -/
noncomputable def sqRun : CriticalityRun (sqP.strategy sqP.klvUpdate) (1/2 : ℝ) sqD where
  seq _ := ⟨(), sqP.initWidth 0⟩
  kind _ := .fStep
  Δ _ := 1
  Δ_pos _ := one_pos
  f_coh k _ := by
    refine ⟨⟨?_, ?_, ?_⟩, rfl⟩
    · show (0:ℝ) ≤ sqP.initWidth 0
      exact le_max_of_le_left zero_le_one
    · show (1:ℝ) * (0:ℝ) ^ 2 ≤ -(-(0:ℝ))
      norm_num
    · show (0:ℝ) ≤ (0:ℝ) + (1/2 : ℝ) * -(0:ℝ)
      norm_num
  h_coh _ h := nomatch h
  r_coh _ h := nomatch h

/-- **N4 for `sq1_trichotomy`**: the full (re-gated, 2026-12-14) hypothesis set is
satisfiable — the theorem applies to `sqRun` with `L = 0`, `κH = 0`,
`Δfl = 1, γ = 1/2, Δstart ≡ 1, K₀ = 0, μ₆ = 1`, and all three per-ε packages VACUOUS:
`crit ≡ 0`, so the gate `ε ≤ χ_k` is false for every `ε > 0`. -/
theorem sq1_trichotomy_consistent :
    Tendsto (hSeq sqD.toLS sqRun.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, sqRun.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
          sqRun.kind k = .fStep ∧ sqD.crit (sqRun.seq k).x < ε) := by
  exact sq1_trichotomy sqP sqD sqRun (by norm_num) (by norm_num) rfl
    (L := 0) (fun _ => le_rfl)
    (κH := 0) le_rfl
    (fun ε hε => ⟨0, 1, 1, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0)
    (fun _ _ => le_rfl)
    (μ₆ := 1) one_pos
    (fun k => ⟨0, by show (1:ℝ) = 1 * ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)

/-- **N4 for `sq1_trichotomy_with_hb`**: with `degenerate := fun _ => False`, `hHB` holds
vacuously (the run has no h-steps) and the restore cap holds with `Kr = 0`. -/
theorem sq1_trichotomy_with_hb_consistent :
    Tendsto (hSeq sqD.toLS sqRun.seq) atTop (𝓝 0) ∧
      ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
        (sqRun.kind k = .fStep ∧ sqD.crit (sqRun.seq k).x < ε) ∨
        (sqRun.kind k = .hStep ∧
          (sqD.crit (sqRun.seq k).x < ε ∨ (fun _ => False) (sqRun.seq k).x)) := by
  refine sq1_trichotomy_with_hb sqP sqD sqRun (by norm_num) (by norm_num) rfl
    (L := 0) (fun _ => le_rfl)
    (κH := 0) le_rfl
    (fun ε hε => ⟨0, 1, 1, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0)
    (fun _ _ => le_rfl)
    (μ₆ := 1) one_pos
    (fun k => ⟨0, by show (1:ℝ) = 1 * ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (degenerate := fun _ => False) (fun hfreq => ?_) (Kr := 0)
    (fun k _ h => by simp [sqRun] at h)
  · -- hHB: the premise (frequent h-steps) is false on an all-f run
    exfalso
    obtain ⟨b, -, hb⟩ := Filter.frequently_atTop.mp hfreq 0
    simp [sqRun] at hb

/-! ## The carry-forward countermodel (finding C of the faithfulness review, 2026-12-14) -/

/-- The carry-forward countermodel's oracle on `ℝ`: `θ(x) = 3·|x|`, `φ ≡ 0`, the trial map
HALVES the iterate at every radius (`trial x _ = x/2` — radius-independent), `pred ≡ 0`,
`crit ≡ 0`. -/
noncomputable def cfD : CritData ℝ where
  meas x := ⟨3 * |x|, 0, by positivity⟩
  trial x _ := x / 2
  pred _ _ := 0
  crit _ := 0
  crit_nonneg _ := le_rfl

/-- Every trial of the carry-forward countermodel is h-acceptable at EVERY radius: the trial
map ignores the radius, `pred ≡ 0` defeats the (non-strict) funnel switching, and the width
recursion `τ_k = 3(k+2)·2^{-(k+1)}` keeps the funnel wide enough for both membership and
β-progress. -/
theorem cf_hstep (k : ℕ) (Δ : ℝ) :
    HStep (sqP.strategy sqP.klvUpdate) cfD.toLS
      (⟨(1/2 : ℝ) ^ k, 3 * ((k : ℝ) + 2) * (1/2 : ℝ) ^ (k + 1)⟩ : St ℝ ℝ) Δ := by
  have hx : (0 : ℝ) < (1/2 : ℝ) ^ k := pow_pos (by norm_num) k
  have hk : (0 : ℝ) ≤ (k : ℝ) := Nat.cast_nonneg k
  refine ⟨?_, ?_, ?_⟩
  · -- member: (3/2)·(1/2)^k ≤ 3(k+2)·(1/2)^{k+1}
    show 3 * |(1/2 : ℝ) ^ k / 2| ≤ 3 * ((k : ℝ) + 2) * (1/2 : ℝ) ^ (k + 1)
    rw [abs_of_nonneg (by positivity), pow_succ]
    nlinarith [mul_nonneg hk hx.le]
  · -- ¬switching: δ·θ² > 0 = −m
    show ¬ ((1 : ℝ) * (3 * |(1/2 : ℝ) ^ k|) ^ 2 ≤ -(-(0 : ℝ)))
    rw [abs_of_nonneg hx.le]
    intro h
    nlinarith [mul_pos hx hx]
  · -- hProgress: (3/2)·(1/2)^k ≤ β·τ_k
    show 3 * |(1/2 : ℝ) ^ k / 2| ≤ 1/2 * (3 * ((k : ℝ) + 2) * (1/2 : ℝ) ^ (k + 1))
    rw [abs_of_nonneg (by positivity), pow_succ]
    nlinarith [mul_nonneg hk hx.le]

/-- The carry-forward countermodel's run: `x_k = 2^{-k}`, width `τ_k = 3(k+2)·2^{-(k+1)}`
(the exact `klvUpdate` recursion at `κ = 1/2`), every major an accepted h-step committed at
radius `Δ_k = 2^{-k}`. -/
noncomputable def cfRun : CriticalityRun (sqP.strategy sqP.klvUpdate) (1/2 : ℝ) cfD where
  seq k := ⟨(1/2 : ℝ) ^ k, 3 * ((k : ℝ) + 2) * (1/2 : ℝ) ^ (k + 1)⟩
  kind _ := .hStep
  Δ k := (1/2 : ℝ) ^ k
  Δ_pos k := pow_pos (by norm_num) k
  f_coh _ h := nomatch h
  h_coh k _ := by
    refine ⟨cf_hstep k _, ?_⟩
    show (⟨(1/2 : ℝ) ^ (k + 1), 3 * (((k + 1 : ℕ) : ℝ) + 2) * (1/2 : ℝ) ^ (k + 1 + 1)⟩
        : St ℝ ℝ) =
      ⟨(1/2 : ℝ) ^ k / 2,
        (1 - 1/2) * (3 * |(1/2 : ℝ) ^ k / 2|) +
          1/2 * (3 * ((k : ℝ) + 2) * (1/2 : ℝ) ^ (k + 1))⟩
    rw [abs_of_nonneg (by positivity : (0:ℝ) ≤ (1/2 : ℝ) ^ k / 2)]
    congr 1
    · rw [pow_succ]; ring
    · push_cast
      rw [pow_succ, pow_succ]
      ring
  r_coh _ h := nomatch h

/-- **The C-item countermodel (faithfulness review, 2026-12-14): `hNoSub` is genuinely
load-bearing in SQ1-T6.** There EXISTS a classified funnel run satisfying ALL of T6's other
rows — carry-forward `hcf` (with equality: `Δstart (k+1) = Δ_k`), positive start radii, the
UNIFORM acceptance window `hAcc` (at fixed `Δacc = 1`, which excludes
`SqpCauchy.carry_forward_vanishing_run`'s shrinking-threshold escape), the gap `hgap`, and
the gated ladder `hL6` (vacuously least: every pre-committed rung sits BELOW the
compatibility gate) — on which `hNoSub` fails at EVERY major (`Δ_k = 2^{-k} < 3·2^{-k} =
μ·h_k`) and the committed radii VANISH. So T6's floor genuinely needs `hNoSub`: the remaining
rows cannot replace it, and without the Δ° reset (or `hNoSub`), carry-forward + uniform
window acceptance + gap admit vanishing radii once commits run below the compatibility
scale. Consequence for the lead's reset-vs-guard decision: the reset (or something enforcing
the floor) is doing real work; it is not implied by the rest of the row set.

**Classification (lead's standing rule): RULE-LEVEL** — a property of the acceptance relation
and the run predicate on toy oracle data (`θ = 3|x|`, radius-ignoring halving trial,
`pred ≡ 0`) that no shipped solver produces; it proves a LOGICAL fact about T6's hypothesis
set (independence of `hNoSub` from the other rows), not a claim about any solver run. All
constants are ordinary interior values (γ = 1/2, μ = Δacc = 1, funnel params `sqP`);
no option-validation-excluded value is used. -/
theorem carry_forward_vanishing_without_floor :
    ∃ (R : CriticalityRun (sqP.strategy sqP.klvUpdate) (1/2 : ℝ) cfD)
      (γ : ℝ) (Δstart : ℕ → ℝ) (μ Δacc : ℝ) (K₀ : ℕ),
      0 < γ ∧ γ < 1 ∧ 0 ≤ μ ∧ 0 < Δacc ∧
      (∀ k, K₀ ≤ k → 0 < Δstart k) ∧
      (∀ k, K₀ ≤ k → R.Δ k ≤ Δstart (k + 1)) ∧
      (∀ k, K₀ ≤ k → ∀ Δ, 0 < Δ → μ * (curM cfD.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
        Acceptable (sqP.strategy sqP.klvUpdate) (1/2) cfD.toLS (R.seq k) Δ) ∧
      (∀ k, K₀ ≤ k → μ * (curM cfD.toLS (R.seq k)).θ ≤ γ * Δacc) ∧
      (∀ k, K₀ ≤ k → ∃ j, R.Δ k = Δstart k * γ ^ j ∧
        ∀ i < j, μ * (curM cfD.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
          ¬ Acceptable (sqP.strategy sqP.klvUpdate) (1/2) cfD.toLS (R.seq k)
            (Δstart k * γ ^ i)) ∧
      (∀ k, K₀ ≤ k → R.Δ k < μ * (curM cfD.toLS (R.seq k)).θ) ∧
      (∀ ε, 0 < ε → ∃ k, K₀ ≤ k ∧ R.Δ k < ε) := by
  have hhalf : (0 : ℝ) < 1/2 := by norm_num
  have hx : ∀ k : ℕ, (0 : ℝ) < (1/2 : ℝ) ^ k := fun k => pow_pos hhalf k
  have hθ : ∀ k : ℕ, (curM cfD.toLS (cfRun.seq k)).θ = 3 * (1/2 : ℝ) ^ k := fun k => by
    show 3 * |(1/2 : ℝ) ^ k| = 3 * (1/2 : ℝ) ^ k
    rw [abs_of_nonneg (hx k).le]
  refine ⟨cfRun, 1/2, fun k => (1/2 : ℝ) ^ (k - 1), 1, 1, 3,
    hhalf, by norm_num, zero_le_one, one_pos,
    fun k _ => pow_pos hhalf _,
    fun k _ => le_rfl,
    fun k _ Δ _ _ _ => Or.inr (cf_hstep k Δ),
    ?_, ?_, ?_, ?_⟩
  · -- hgap: 3·(1/2)^k ≤ (1/2)·1 for k ≥ 3
    intro k hk
    rw [one_mul, hθ k]
    have h8 : (1/2 : ℝ) ^ k ≤ (1/2 : ℝ) ^ 3 := by
      rw [show k = 3 + (k - 3) by omega, pow_add]
      exact mul_le_of_le_one_right (by positivity)
        (pow_le_one₀ hhalf.le (by norm_num))
    norm_num at h8 ⊢
    linarith
  · -- gated hL6: j = 1, the one earlier rung is BELOW the gate
    intro k hk
    refine ⟨1, ?_, ?_⟩
    · show (1/2 : ℝ) ^ k = (1/2 : ℝ) ^ (k - 1) * ((1:ℝ)/2) ^ 1
      rw [← pow_add]
      congr 1
      omega
    · intro i hi hgi
      interval_cases i
      exfalso
      rw [hθ k] at hgi
      have hsplit : (1/2 : ℝ) ^ (k - 1) = 2 * (1/2 : ℝ) ^ k := by
        have h1 : (1/2 : ℝ) ^ k = (1/2 : ℝ) ^ (k - 1) * (1/2 : ℝ) := by
          rw [← pow_succ]
          congr 1
          omega
        linarith
      norm_num at hgi
      rw [hsplit] at hgi
      linarith [hx k]
  · -- ¬hNoSub at every major: Δ_k = (1/2)^k < 3·(1/2)^k = μ·h_k
    intro k hk
    rw [one_mul, hθ k]
    show (1/2 : ℝ) ^ k < 3 * (1/2 : ℝ) ^ k
    nlinarith [hx k]
  · -- vanishing committed radii
    intro ε hε
    obtain ⟨n, hn⟩ := exists_pow_lt_of_lt_one hε (by norm_num : (1/2 : ℝ) < 1)
    refine ⟨n + 3, by omega, ?_⟩
    show (1/2 : ℝ) ^ (n + 3) < ε
    calc (1/2 : ℝ) ^ (n + 3) = (1/2 : ℝ) ^ n * (1/2 : ℝ) ^ 3 := pow_add _ _ _
      _ ≤ (1/2 : ℝ) ^ n * 1 := by
          exact mul_le_mul_of_nonneg_left (by norm_num) (by positivity)
      _ = (1/2 : ℝ) ^ n := mul_one _
      _ < ε := hn

/-! ## The IF-2 (filter) model: genuinely descending -/

/-- The halving oracle on `ℝ`: `θ ≡ 0`, `φ = x²`, `trial(x, α) = (1 − α/2)·x`,
`pred(x, α) = x²·α`, `crit = x²`. -/
noncomputable def ifD : CritData ℝ where
  meas x := ⟨0, x ^ 2, le_rfl⟩
  trial x α := (1 - α / 2) * x
  pred x α := x ^ 2 * α
  crit x := x ^ 2
  crit_nonneg x := sq_nonneg x

/-- Filter constants: `γθ = γφ = 1/2`, `δ = 1`, `s_θ = 2`, `s_φ = 1`, `θmax = 1`. -/
noncomputable def ifP : FilterParams where
  γθ := 1/2
  γφ := 1/2
  δ := 1
  sθ := 2
  sφ := 1
  θmax := 1
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := one_pos
  hsθ := one_lt_two
  hsφ := le_rfl

/-- The halving run: `x_k = 2^{-k}`, every major a FULL accepted f-step (`α = 1`), filter
frozen at `F₀`. (9) holds strictly because the model genuinely descends (`m = −x² < 0`). -/
noncomputable def ifRun : CriticalityRun (ifP.strategy ifP.openRegion) (1/2 : ℝ) ifD where
  seq k := ⟨(1/2 : ℝ) ^ k, ifP.F0⟩
  kind _ := .fStep
  Δ _ := 1
  Δ_pos _ := one_pos
  f_coh k _ := by
    have hx0 : (0:ℝ) < (1/2 : ℝ) ^ k := pow_pos (by norm_num) k
    refine ⟨⟨?_, ⟨?_, ?_⟩, ?_⟩, ?_⟩
    · -- member: the trial's θ = 0 clears F₀'s ceiling θmax = 1
      intro h
      exact absurd h (by norm_num : ¬((1:ℝ) ≤ (0:ℝ)))
    · -- switching, m < 0 clause
      show -(((1/2 : ℝ) ^ k) ^ 2 * 1) < 0
      have h := pow_pos hx0 2
      linarith
    · -- switching, (9): 1·0^2 < (x²·1)^1 · 1^(1−1)
      show (1:ℝ) * (0:ℝ) ^ (2:ℝ) <
        (-(-(((1/2 : ℝ) ^ k) ^ 2 * 1))) ^ (1:ℝ) * (1:ℝ) ^ (1 - (1:ℝ))
      rw [Real.zero_rpow two_ne_zero, mul_zero, neg_neg, Real.rpow_one, Real.one_rpow,
        mul_one]
      positivity
    · -- Armijo: (x/2)² ≤ x² + ½·(−x²·1)
      show ((1 - 1 / 2) * ((1/2 : ℝ) ^ k)) ^ 2 ≤
        ((1/2 : ℝ) ^ k) ^ 2 + (1/2 : ℝ) * -(((1/2 : ℝ) ^ k) ^ 2 * 1)
      nlinarith [sq_nonneg ((1/2 : ℝ) ^ k)]
    · -- state coherence: x_{k+1} = (1 − 1/2)·x_k, filter untouched
      show (⟨(1/2 : ℝ) ^ (k + 1), ifP.F0⟩ : St ℝ (Set (ℝ × ℝ))) =
        ⟨(1 - 1 / 2) * ((1/2 : ℝ) ^ k), ifP.F0⟩
      congr 1
      rw [pow_succ]
      ring
  h_coh _ h := nomatch h
  r_coh _ h := nomatch h

/-- **N4 for `wb_theorem2`**: the full IL row set is satisfiable — the theorem applies to
`ifRun` with `L = 0`, `M = 1`, slope `s(x) = −x²`, `Cθ = Cφ = 1`, `r = 1/2`,
`αmin ≡ 0`, and the per-ε package `ε₁ = 1`, `ε₂ = ε`. -/
theorem wb_theorem2_consistent :
    Tendsto (hSeq ifD.toLS ifRun.seq) atTop (𝓝 0) ∧
      Filter.liminf ifRun.critSeq Filter.atTop = 0 := by
  have hx0 : ∀ k : ℕ, (0:ℝ) < (1/2 : ℝ) ^ k := fun k => pow_pos (by norm_num) k
  have hx1 : ∀ k : ℕ, (1/2 : ℝ) ^ k ≤ 1 :=
    fun k => pow_le_one₀ (by norm_num) (by norm_num)
  refine wb_theorem2 ifP ifD (by norm_num) (by norm_num) ifRun
    ⟨rfl, show (0:ℝ) < 1 by norm_num⟩
    (L := 0) (fun k => ?_)
    (M := 1) one_pos (s := fun x => -(x ^ 2)) (fun x α => ?_) (fun k => ?_)
    (fun k _ α hα0 _ => ?_)
    (αmin := fun _ => 0) (fun ε hε => ⟨1, ε, one_pos, hε, fun k α hχ _ hα0 _ => ?_,
      fun k _ _ => ?_⟩)
    (Cθ := 1) (Cφ := 1) one_pos one_pos
    (fun k α hα0 hα1 => ?_) (fun k α hα0 hα1 => ?_)
    (r := 1/2) (by norm_num) (by norm_num)
    (fun k => ⟨0, by show (1:ℝ) = ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    (fun k h => by simp [ifRun] at h)
  · -- hL1: 0 ≤ φ_k = x_k²
    show (0:ℝ) ≤ ((1/2 : ℝ) ^ k) ^ 2
    positivity
  · -- hlin: m(x, α) = −(x²·α) = α·(−x²)
    show -(x ^ 2 * α) = α * -(x ^ 2)
    ring
  · -- hslope: |−x_k²| ≤ 1
    show |-(((1/2 : ℝ) ^ k) ^ 2)| ≤ 1
    rw [abs_neg, abs_of_nonneg (sq_nonneg _)]
    nlinarith [hx0 k, hx1 k]
  · -- hL4 (gated): m = −(x²·α) < 0 for α > 0
    show -(((1/2 : ℝ) ^ k) ^ 2 * α) < 0
    have h := mul_pos (pow_pos (hx0 k) 2) hα0
    linarith
  · -- IL2 certificate: ε ≤ x_k² gives ε·α ≤ x_k²·α
    show ε * α ≤ ((1/2 : ℝ) ^ k) ^ 2 * α
    have hχ' : ε ≤ ((1/2 : ℝ) ^ k) ^ 2 := hχ
    exact mul_le_mul_of_nonneg_right hχ' hα0.le
  · -- IL2 αmin bound: 0 ≤ δ·θ^{s_θ}/ε₂^{s_φ}
    show (0:ℝ) ≤ (1:ℝ) * (0:ℝ) ^ (2:ℝ) / ε ^ (1:ℝ)
    positivity
  · -- IL7θ: 0 ≤ (1 − α)·0 + 1·α²
    show (0:ℝ) ≤ (1 - α) * 0 + 1 * α ^ 2
    nlinarith [sq_nonneg α]
  · -- IL7φ: ((1 − α/2)·x)² ≤ x² − x²·α + 1·α²
    show ((1 - α / 2) * ((1/2 : ℝ) ^ k)) ^ 2 ≤
      ((1/2 : ℝ) ^ k) ^ 2 - ((1/2 : ℝ) ^ k) ^ 2 * α + 1 * α ^ 2
    have hx2 : ((1/2 : ℝ) ^ k) ^ 2 ≤ 1 := by nlinarith [hx0 k, hx1 k]
    nlinarith [sq_nonneg α, mul_le_mul_of_nonneg_right hx2 (sq_nonneg α)]

end CriticalityModels

end GlobalizationProofs

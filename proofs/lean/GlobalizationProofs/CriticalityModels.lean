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

/-- **N4 for `sq1_trichotomy`**: the full hypothesis set is satisfiable — the theorem applies
to `sqRun` with `L = 0`, `c₁ = κH' = 0/1`-free constants `c₁ = 1, κH = 0, μc = 1`,
`Δfl = 1, γ = 1/2, Δstart ≡ 1, K₀ = 0`, `n = m = M = 1`. -/
theorem sq1_trichotomy_consistent :
    Tendsto (hSeq sqD.toLS sqRun.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, sqRun.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
          sqRun.kind k = .fStep ∧ sqD.crit (sqRun.seq k).x < ε) := by
  refine sq1_trichotomy sqP sqD sqRun (by norm_num) (by norm_num) rfl
    (L := 0) (fun _ => le_rfl)
    (c₁ := 1) (κH := 0) (μc := 1) one_pos le_rfl one_pos
    (fun k Δ _ _ => ?_)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0)
    (fun _ _ => le_rfl)
    (fun k => ⟨0, by show (1:ℝ) = 1 * ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    (n := 1) (m := 1) (M := 1) one_pos one_pos one_pos
    (fun k Δ _ _ => ?_) (fun k Δ _ _ => ?_)
  · -- hL3: the Cauchy contract at χ = 0, pred = 0
    show (1:ℝ) * ((0:ℝ) * min ((0:ℝ) / (1 + 0)) Δ) ≤ 0
    simp
  · -- hL7f: 0 − 1·1·Δ² ≤ 0 − 0
    show (0:ℝ) - 1 * 1 * Δ ^ 2 ≤ (0:ℝ) - (0:ℝ)
    nlinarith [sq_nonneg Δ]
  · -- hL7h: 0 ≤ ½·1·1·1·Δ²
    show (0:ℝ) ≤ 1 / 2 * 1 * 1 * 1 * Δ ^ 2
    positivity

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
    (c₁ := 1) (κH := 0) (μc := 1) one_pos le_rfl one_pos
    (fun k Δ _ _ => ?_)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0)
    (fun _ _ => le_rfl)
    (fun k => ⟨0, by show (1:ℝ) = 1 * ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    (n := 1) (m := 1) (M := 1) one_pos one_pos one_pos
    (fun k Δ _ _ => ?_) (fun k Δ _ _ => ?_)
    (degenerate := fun _ => False) (fun hfreq => ?_) (Kr := 0)
    (fun k _ h => by simp [sqRun] at h)
  · show (1:ℝ) * ((0:ℝ) * min ((0:ℝ) / (1 + 0)) Δ) ≤ 0
    simp
  · show (0:ℝ) - 1 * 1 * Δ ^ 2 ≤ (0:ℝ) - (0:ℝ)
    nlinarith [sq_nonneg Δ]
  · show (0:ℝ) ≤ 1 / 2 * 1 * 1 * 1 * Δ ^ 2
    positivity
  · -- hHB: the premise (frequent h-steps) is false on an all-f run
    exfalso
    obtain ⟨b, -, hb⟩ := Filter.frequently_atTop.mp hfreq 0
    simp [sqRun] at hb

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

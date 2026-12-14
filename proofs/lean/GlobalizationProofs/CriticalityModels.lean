import GlobalizationProofs.SqpCriticality
import GlobalizationProofs.FilterCriticality

/-!
# Consistency models for the criticality headlines (N4, lead's standing requirement 2026-12-14)

The hypothesis sets of `sq1_trichotomy` / `sq1_trichotomy_with_hb` (SQ-1, funnel) and
`wb_theorem2` (IF-2, filter) are large; this file shows each set is CONSISTENT by exhibiting a
small concrete `CriticalityRun` satisfying EVERY hypothesis and invoking the theorem on it, so
the headlines are demonstrably non-vacuous.

* **SQ-1 model, consistent (DEGENERATE witness)** (`sqRun`): the stationary feasible-critical
  run on `Unit` — every measure 0, `pred ≡ 0`, `crit ≡ 0`, every major an accepted f-step at
  radius 1. The funnel switching (KLV26 (10)) is non-strict with no `m < 0` clause, so a
  zero-progress f-step is genuinely acceptable. NOT exercised by this witness (faithfulness
  review, 2026-12-14): `θ ≡ 0`, `pred ≡ 0`, `crit ≡ 0` — the switching gate is vacuous, the
  re-gated hL3/hL7 packages hold vacuously (the ε-gate `ε ≤ χ_k` is false for every `ε > 0`),
  and `HBranchCriticality` is vacuous — exactly the region where finding A lived. It shows
  bare consistency only.
* **SQ-1 model, positive** (`sq2Run`, added 2026-12-14 per the review): `h_k > 0` AND
  `χ_k > 0` at EVERY major under the RE-GATED hypotheses — `θ = 3·|x|`, `χ = |x|`,
  `x_k = 2^{-k}`, all-h run with the exact `klvUpdate` width recursion
  `τ_k = 3(k+4)·2^{-(k+1)}` and `FunnelInit`. The per-ε packages hold with a NONTRIVIAL tail
  index: for each ε the gate closes at `K₀(ε)` with `2^{-K₀} < ε` (the packaged form admits
  THIS run, with `χ_k → 0` and `χ_k > 0`; the old ungated rows were unsatisfiable on it, since
  `pred ≡ 0` certifies nothing at `χ_k > 0`). NOT exercised by this witness (scoped
  re-review, 2026-12-14): the hL3/hL7f/hL7h packages are VACUOUS on their tails (the gate
  never opens past `K₀(ε)`, so no certificate or accuracy bound is ever used); `pred ≡ 0` and
  `φ ≡ 0`; `hL6` is met at `j = 0` (no rung rejected); every major is an h-step, so T3 ends in
  its FIRST disjunct and the f-branch argument (T2, T2b, the radius and pred floors) is never
  reached. It does not show that ordinary runs, where the packages fire, are admitted.
* **IF-2 model, consistent (DEGENERATE witness)** (`ifRun`): a genuinely DESCENDING run on
  `ℝ` — a stationary run cannot satisfy IF-2's rows (`hL4` forces `m < 0` at `θ = 0`, and
  IL7φ's quadratic upper bound fails for a constant `φ` with positive `pred`), so the model
  halves the iterate each major: `x_k = 2^{-k}`, `θ ≡ 0`, `φ = x²`, `pred(x, α) = x²·α`,
  `crit = x²`, every major a full f-step. WB05's (9) is strict, which is why descent is
  forced; `s_φ = 1` keeps the rpow arithmetic closed. NOT exercised by this witness
  (faithfulness review, 2026-12-14): `θ ≡ 0` (the filter's θ-side and IL7θ's contraction are
  vacuous at 0) and `α ≡ 1` (no backtrack — hIL6's least clause is vacuous).
* **IF-2 model, positive with a backtrack** (`if2Run`, added 2026-12-14 per the review):
  `θ_k = |x_k| > 0` at every major, and major 0 commits `α = 1/2` AFTER a genuine rejection
  of the full step `α = 1` (the trial at `α = 1` violates the filter's `θmax` ceiling — both
  acceptance branches fail on membership), realized by the trial map
  `trial(x, α) = (1 − α)·x + 3·x³·max(2α − 1, 0)` with `θmax = 2`, `Cθ = Cφ = 4`,
  `δ = 1/4`, `s_θ = 2`, `s_φ = 1`. NOT exercised by this witness (scoped re-review,
  2026-12-14): the IL2 certificate clause is VACUOUS (`χ = θ = |x|` makes the gates
  `ε ≤ χ_k` and `θ_k ≤ ε/2` contradictory); `hL4` is vacuous (`θ_k > 0`, so its `θ = 0` gate
  never opens); `αmin ≡ 0`; `hIL6R` is vacuous (no restores); every major is an f-step with
  the filter frozen at `F₀`; the one backtrack is a membership (`θmax`) rejection.

All models are committed and audited (three standard axioms); none weakened any hypothesis —
had a set been unsatisfiable, that would have been a finding for the lead, not a patch. Two
findings of the exercise: (i) the structural one — IF-2's rows exclude stationary models
while SQ-1's admit them, which is exactly the strict-vs-non-strict switching difference
between WB05 (9) and KLV26 (10); (ii) the re-gating one — the positive SQ model type-checks
ONLY under the per-ε-packaged rows (finding A's fix), never under the old global ungated
form.

**Classification (lead's standing rule, 2026-12-14): RULE-LEVEL, all models and the
carry-forward countermodel** — each is a property of the acceptance relation and the run
predicate only, on toy oracle data no shipped solver produces (a `Unit` problem; exact
halving/cubing scalar recursions). They demonstrate the hypothesis sets are consistent (the
headline theorems are non-vacuous) or logically independent (`hNoSub`); they claim NOTHING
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
`crit ≡ 0`, so the gate `ε ≤ χ_k` is false for every `ε > 0`. [CHANGED 2026-12-14, P-3:
instantiated at the ceilinged rows, with `ν = 1`; all clauses, the above-`ν` one included,
remain vacuous.] -/
theorem sq1_trichotomy_consistent :
    Tendsto (hSeq sqD.toLS sqRun.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, sqRun.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
          sqRun.kind k = .fStep ∧ sqD.crit (sqRun.seq k).x < ε) := by
  exact sq1_trichotomy sqP sqD sqRun (by norm_num) (by norm_num) rfl
    (L := 0) (fun _ => le_rfl)
    (κH := 0) le_rfl
    (fun ε hε => ⟨0, 1, 1, 1, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε), fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0)
    (fun _ _ => le_rfl)
    (μ₆ := 1) one_pos
    (fun k => ⟨0, by show (1:ℝ) = 1 * ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)

/-- **N4 for `sq1_trichotomy_with_hb`**: with `degenerate := fun _ => False`, `hHB` holds
vacuously (the run has no h-steps) and the restore cap holds with `Kr = 0`. [CHANGED 2026-12-14,
P-3: instantiated at the ceilinged rows, with `ν = 1`; the packages remain vacuous.] -/
theorem sq1_trichotomy_with_hb_consistent :
    Tendsto (hSeq sqD.toLS sqRun.seq) atTop (𝓝 0) ∧
      ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
        (sqRun.kind k = .fStep ∧ sqD.crit (sqRun.seq k).x < ε) ∨
        (sqRun.kind k = .hStep ∧
          (sqD.crit (sqRun.seq k).x < ε ∨ (fun _ => False) (sqRun.seq k).x)) := by
  refine sq1_trichotomy_with_hb sqP sqD sqRun (by norm_num) (by norm_num) rfl
    (L := 0) (fun _ => le_rfl)
    (κH := 0) le_rfl
    (fun ε hε => ⟨0, 1, 1, 1, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε), fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0)
    (fun _ _ => le_rfl)
    (μ₆ := 1) one_pos
    (fun k => ⟨0, by show (1:ℝ) = 1 * ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (fun ε hε => ⟨0, 1, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos, one_pos, fun k _ hχ =>
      absurd (show ε ≤ (0:ℝ) from hχ) (not_le.mpr hε)⟩)
    (degenerate := fun _ => False) (fun hfreq => ?_) (Kr := 0)
    (fun k _ h => by simp [sqRun] at h)
  · -- hHB: the premise (frequent h-steps) is false on an all-f run
    exfalso
    obtain ⟨b, -, hb⟩ := Filter.frequently_atTop.mp hfreq 0
    simp [sqRun] at hb

/-! ## The positive SQ-1 model: h > 0 and χ > 0 at every major (re-gated rows) -/

/-- The positive SQ model's oracle on `ℝ`: `θ(x) = 3·|x|`, `φ ≡ 0`, halving trial at every
radius, `pred ≡ 0`, `crit(x) = |x|` — so `χ_k = 2^{-k} > 0` along the run. -/
noncomputable def sq2D : CritData ℝ where
  meas x := ⟨3 * |x|, 0, by positivity⟩
  trial x _ := x / 2
  pred _ _ := 0
  crit x := |x|
  crit_nonneg x := abs_nonneg x

/-- Every trial of the positive SQ model is h-acceptable at every radius (same shape as
`cf_hstep`, with the `FunnelInit`-compatible width `τ_k = 3(k+4)·2^{-(k+1)}`). -/
theorem sq2_hstep (k : ℕ) (Δ : ℝ) :
    HStep (sqP.strategy sqP.klvUpdate) sq2D.toLS
      (⟨(1/2 : ℝ) ^ k, 3 * ((k : ℝ) + 4) * (1/2 : ℝ) ^ (k + 1)⟩ : St ℝ ℝ) Δ := by
  have hx : (0 : ℝ) < (1/2 : ℝ) ^ k := pow_pos (by norm_num) k
  have hk : (0 : ℝ) ≤ (k : ℝ) := Nat.cast_nonneg k
  refine ⟨?_, ?_, ?_⟩
  · show 3 * |(1/2 : ℝ) ^ k / 2| ≤ 3 * ((k : ℝ) + 4) * (1/2 : ℝ) ^ (k + 1)
    rw [abs_of_nonneg (by positivity), pow_succ]
    nlinarith [mul_nonneg hk hx.le]
  · show ¬ ((1 : ℝ) * (3 * |(1/2 : ℝ) ^ k|) ^ 2 ≤ -(-(0 : ℝ)))
    rw [abs_of_nonneg hx.le]
    intro h
    nlinarith [mul_pos hx hx]
  · show 3 * |(1/2 : ℝ) ^ k / 2| ≤ 1/2 * (3 * ((k : ℝ) + 4) * (1/2 : ℝ) ^ (k + 1))
    rw [abs_of_nonneg (by positivity), pow_succ]
    nlinarith [mul_nonneg hk hx.le]

/-- The positive SQ run: `x_k = 2^{-k}`, width `τ_k = 3(k+4)·2^{-(k+1)}` (the exact
`klvUpdate` recursion at `κ = 1/2`, started at `FunnelInit`'s
`initWidth θ₀ = max(1, 2·3) = 6`), every major an accepted h-step at radius 1. -/
noncomputable def sq2Run : CriticalityRun (sqP.strategy sqP.klvUpdate) (1/2 : ℝ) sq2D where
  seq k := ⟨(1/2 : ℝ) ^ k, 3 * ((k : ℝ) + 4) * (1/2 : ℝ) ^ (k + 1)⟩
  kind _ := .hStep
  Δ _ := 1
  Δ_pos _ := one_pos
  f_coh _ h := nomatch h
  h_coh k _ := by
    refine ⟨sq2_hstep k 1, ?_⟩
    show (⟨(1/2 : ℝ) ^ (k + 1), 3 * (((k + 1 : ℕ) : ℝ) + 4) * (1/2 : ℝ) ^ (k + 1 + 1)⟩
        : St ℝ ℝ) =
      ⟨(1/2 : ℝ) ^ k / 2,
        (1 - 1/2) * (3 * |(1/2 : ℝ) ^ k / 2|) +
          1/2 * (3 * ((k : ℝ) + 4) * (1/2 : ℝ) ^ (k + 1))⟩
    rw [abs_of_nonneg (by positivity : (0:ℝ) ≤ (1/2 : ℝ) ^ k / 2)]
    congr 1
    · rw [pow_succ]; ring
    · push_cast
      rw [pow_succ, pow_succ]
      ring
  r_coh _ h := nomatch h

/-- For every level `ε > 0` the gate `ε ≤ χ_k = 2^{-k}` CLOSES on a tail: the per-ε packages
of the re-gated rows hold with the nontrivial tail index `K₀(ε)` (any `n` with
`2^{-n} < ε`). -/
theorem sq2_gate_closes (ε : ℝ) (hε : 0 < ε) :
    ∃ K : ℕ, ∀ k, K ≤ k → ¬ (ε ≤ sq2D.crit (sq2Run.seq k).x) := by
  obtain ⟨n, hn⟩ := exists_pow_lt_of_lt_one hε (by norm_num : (1/2 : ℝ) < 1)
  refine ⟨n, fun k hk hεk => ?_⟩
  have h1 : (1/2 : ℝ) ^ k ≤ (1/2 : ℝ) ^ n := by
    rw [show k = n + (k - n) by omega, pow_add]
    exact mul_le_of_le_one_right (by positivity)
      (pow_le_one₀ (by norm_num) (by norm_num))
  have h2 : ε ≤ |(1/2 : ℝ) ^ k| := hεk
  rw [abs_of_nonneg (by positivity)] at h2
  linarith

/-- **The positive-data consistency witness for the RE-GATED `sq1_trichotomy`** (added
2026-12-14 per the faithfulness review): the full re-gated hypothesis set is satisfied by a
run with `h_k = 3·2^{-k} > 0` and `χ_k = 2^{-k} > 0` at EVERY major — the per-ε packages hold
with genuinely nontrivial tail indices (`sq2_gate_closes`), not by `crit ≡ 0`. The UNGATED
rows excluded this run (pred ≡ 0 certifies nothing at χ > 0); the re-gated rows admit it.
NOT exercised (scoped re-review, 2026-12-14): the hL3/hL7f/hL7h packages are vacuous on their
tails (the certificate and accuracy bounds are never used); `hL6` is met at `j = 0`; every
major is an h-step, so T3 ends in its first disjunct and its f-branch is never reached. It
does not witness that ordinary `χ → 0` runs, where the packages fire, are admitted.
[CHANGED 2026-12-14, P-3: instantiated at the ceilinged rows, with `ν = 1`; the packages,
including the above-`ν` clause, remain vacuous on their tails. The firing witness is
`CriticalityFiringModels.sq1_trichotomy_fires_consistent`.]

RULE-LEVEL (module header): toy oracle data; no solver-run claim. -/
theorem sq1_trichotomy_pos_consistent :
    Tendsto (hSeq sq2D.toLS sq2Run.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, sq2Run.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
          sq2Run.kind k = .fStep ∧ sq2D.crit (sq2Run.seq k).x < ε) := by
  refine sq1_trichotomy sqP sq2D sq2Run (by norm_num) (by norm_num) ?_
    (L := 0) (fun _ => le_rfl)
    (κH := 0) le_rfl
    ?_
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0) (fun _ _ => le_rfl)
    (μ₆ := 1) one_pos
    (fun k => ⟨0, by show (1:ℝ) = 1 * ((1:ℝ)/2) ^ 0; norm_num,
      fun i hi => absurd hi (Nat.not_lt_zero i)⟩)
    ?_ ?_
  · -- FunnelInit: τ₀ = 6 = max 1 (2·(3·|1|))
    show 3 * (((0 : ℕ) : ℝ) + 4) * (1/2 : ℝ) ^ (0 + 1) =
      max 1 (2 * (3 * |(1/2 : ℝ) ^ (0 : ℕ)|))
    rw [pow_zero, abs_one]
    rw [max_eq_right (by norm_num : (1:ℝ) ≤ 2 * (3 * 1))]
    norm_num
  · -- hL3 package: vacuous on the ε-tail (the gate closes)
    intro ε hε
    obtain ⟨K, hK⟩ := sq2_gate_closes ε hε
    exact ⟨K, 1, 1, 1, one_pos, one_pos, one_pos, fun k hk hχ => absurd hχ (hK k hk),
      fun k hk hχ => absurd hχ (hK k hk)⟩
  · intro ε hε
    obtain ⟨K, hK⟩ := sq2_gate_closes ε hε
    exact ⟨K, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos,
      fun k hk hχ => absurd hχ (hK k hk)⟩
  · intro ε hε
    obtain ⟨K, hK⟩ := sq2_gate_closes ε hε
    exact ⟨K, 1, 1, 1, 1, 1, one_pos, one_pos, one_pos, one_pos, one_pos,
      fun k hk hχ => absurd hχ (hK k hk)⟩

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
scale. Scope (scoped re-review, 2026-12-14): this shows `hNoSub` independent of the other
rows WITHIN T6's row set only. The run is all h-steps with `χ ≡ 0`, `pred ≡ 0` and a
radius-ignoring trial, so it says nothing about the f-branch regime (f-steps, `χ ≥ ε`,
`pred > 0`, radius-dependent trials). Whether the reset (or some floor-enforcing guard) does
real work there is NOT settled by this model.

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

/-! ## The positive IF-2 model: θ > 0 at every major, with a genuine backtrack -/

/-- Filter constants for the positive model: `γθ = γφ = 1/2`, `δ = 1/4`, `s_θ = 2`,
`s_φ = 1`, `θmax = 2`. -/
noncomputable def if2P : FilterParams where
  γθ := 1/2
  γφ := 1/2
  δ := 1/4
  sθ := 2
  sφ := 1
  θmax := 2
  hγθ0 := by norm_num
  hγθ1 := by norm_num
  hγφ0 := by norm_num
  hγφ1 := by norm_num
  hδ := by norm_num
  hsθ := one_lt_two
  hsφ := le_rfl

/-- The positive IF oracle: `θ = |x|`, `φ = x`, `pred(x, α) = x²·α`, `crit = |x|`, and the
trial map `trial(x, α) = (1 − α)·x + 3·x³·max(2α − 1, 0)` — descending for small α, but with
a cubic bump active above `α = 1/2` that makes the FULL step at `x₀ = 1` overshoot the
filter's `θmax` ceiling (trial value 3 ≥ θmax = 2), forcing one genuine backtrack. -/
noncomputable def if2D : CritData ℝ where
  meas x := ⟨|x|, x, abs_nonneg x⟩
  trial x α := (1 - α) * x + 3 * x ^ 3 * max (2 * α - 1) 0
  pred x α := x ^ 2 * α
  crit x := |x|
  crit_nonneg x := abs_nonneg x

/-- The committed rung ladder: major 0 commits `α = (1/2)^1` after rejecting `α = 1`; every
later major commits the full step `α = (1/2)^0 = 1`. -/
noncomputable def if2Δ : ℕ → ℝ := fun k => if k = 0 then 1/2 else 1

/-- The iterate recursion driven by `if2D.trial` at the committed rungs. -/
noncomputable def if2x : ℕ → ℝ
  | 0 => 1
  | k + 1 => (1 - if2Δ k) * if2x k + 3 * (if2x k) ^ 3 * max (2 * if2Δ k - 1) 0

theorem if2Δ_succ (k : ℕ) : if2Δ (k + 1) = 1 := by
  unfold if2Δ
  rw [if_neg (Nat.succ_ne_zero k)]

theorem if2x_one : if2x 1 = 1/2 := by
  show (1 - if2Δ 0) * if2x 0 + 3 * (if2x 0) ^ 3 * max (2 * if2Δ 0 - 1) 0 = 1/2
  show (1 - 1/2) * 1 + 3 * (1:ℝ) ^ 3 * max (2 * (1/2) - 1) 0 = 1/2
  rw [max_eq_right (by norm_num : 2 * (1/2 : ℝ) - 1 ≤ 0)]
  norm_num

theorem if2x_succ (k : ℕ) (hk : k ≠ 0) : if2x (k + 1) = 3 * if2x k ^ 3 := by
  have hΔ : if2Δ k = 1 := by unfold if2Δ; rw [if_neg hk]
  show (1 - if2Δ k) * if2x k + 3 * (if2x k) ^ 3 * max (2 * if2Δ k - 1) 0 = 3 * if2x k ^ 3
  rw [hΔ, max_eq_left (by norm_num : (0:ℝ) ≤ 2 * 1 - 1)]
  ring

/-- Iterate bounds: `0 < x_k ≤ 1` always, and `x_k ≤ 1/2` from major 1 on (so the cubing
recursion `x_{k+1} = 3·x_k³` contracts). -/
theorem if2x_bounds : ∀ k, (0 < if2x k ∧ if2x k ≤ 1) ∧ (k ≠ 0 → if2x k ≤ 1/2)
  | 0 => ⟨⟨one_pos, le_rfl⟩, fun h => absurd rfl h⟩
  | 1 => by
    rw [show if2x 1 = 1/2 from if2x_one]
    exact ⟨⟨by norm_num, by norm_num⟩, fun _ => by norm_num⟩
  | (k + 2) => by
    have ih := if2x_bounds (k + 1)
    have hp := ih.1.1
    have hhalf := ih.2 (Nat.succ_ne_zero k)
    have hs := if2x_succ (k + 1) (Nat.succ_ne_zero k)
    rw [hs]
    have h1 : (0:ℝ) ≤ 1/2 - if2x (k + 1) := by linarith
    refine ⟨⟨by positivity, ?_⟩, fun _ => ?_⟩
    · nlinarith [mul_nonneg h1 (sq_nonneg (if2x (k + 1))), mul_nonneg h1 hp.le]
    · nlinarith [mul_nonneg h1 (sq_nonneg (if2x (k + 1))), mul_nonneg h1 hp.le]

/-- The cubic bump is dominated by the IL7 quadratic: `3·x³·max(2α−1, 0) ≤ 4·α²` for
`x ∈ [0, 1]` (discriminant: `4α² − 6α + 3 = (2α − 3/2)² + 3/4 > 0`). -/
theorem if2_bump_le (x α : ℝ) (hx0 : 0 ≤ x) (hx1 : x ≤ 1) :
    3 * x ^ 3 * max (2 * α - 1) 0 ≤ 4 * α ^ 2 := by
  rcases le_total (2 * α - 1) 0 with h | h
  · rw [max_eq_right h, mul_zero]
    positivity
  · rw [max_eq_left h]
    have hx3 : x ^ 3 ≤ 1 := pow_le_one₀ hx0 hx1
    nlinarith [sq_nonneg (2 * α - 3/2), mul_le_mul_of_nonneg_right hx3 h]

theorem if2_trial_nonneg (x α : ℝ) (hx0 : 0 ≤ x) (hα1 : α ≤ 1) :
    0 ≤ (1 - α) * x + 3 * x ^ 3 * max (2 * α - 1) 0 := by
  have h1 : 0 ≤ (1 - α) * x := mul_nonneg (by linarith) hx0
  have h2 : 0 ≤ 3 * x ^ 3 * max (2 * α - 1) 0 :=
    mul_nonneg (by positivity) (le_max_right _ _)
  linarith

/-- Every COMMITTED rung of the positive IF model is a full f-type acceptance: at major 0 the
committed rung is `α = 1/2` (member under `θmax`, strict (9) at `δ = 1/4`, Armijo at
`η = 1/2`); at majors `k ≥ 1` the committed rung is `α = 1` with trial `3·x³` (Armijo is the
factorization `x − x²/2 − 3x³ = x(1/2 − x)(3x + 2) ≥ 0` on `(0, 1/2]`). -/
theorem if2_fstep (k : ℕ) :
    FStep (if2P.strategy if2P.openRegion) (1/2) if2D.toLS
      (⟨if2x k, if2P.F0⟩ : St ℝ (Set (ℝ × ℝ))) (if2Δ k) := by
  rcases k with _ | n
  · -- major 0: x = 1, α = 1/2
    refine ⟨?_, ⟨?_, ?_⟩, ?_⟩
    · intro hmem
      have h2 : (2:ℝ) ≤ |(1 - 1/2) * (1:ℝ) + 3 * (1:ℝ) ^ 3 * max (2 * (1/2) - 1) 0| := hmem
      rw [max_eq_right (by norm_num : 2 * (1/2 : ℝ) - 1 ≤ 0)] at h2
      have h3 : ((1:ℝ) - 1/2) * 1 + 3 * (1:ℝ) ^ 3 * 0 = 1/2 := by norm_num
      rw [h3, abs_of_nonneg (by norm_num : (0:ℝ) ≤ 1/2)] at h2
      linarith
    · show -((1:ℝ) ^ 2 * (1/2)) < 0
      norm_num
    · show (1/4 : ℝ) * |(1:ℝ)| ^ (2:ℝ) <
        (-(-((1:ℝ) ^ 2 * (1/2)))) ^ (1:ℝ) * ((1/2 : ℝ)) ^ (1 - (1:ℝ))
      rw [abs_one, Real.one_rpow, neg_neg, Real.rpow_one,
        show (1:ℝ) - 1 = 0 by norm_num, Real.rpow_zero]
      norm_num
    · show (1 - 1/2) * (1:ℝ) + 3 * (1:ℝ) ^ 3 * max (2 * (1/2) - 1) 0 ≤
        1 + (1/2) * (-((1:ℝ) ^ 2 * (1/2)))
      rw [max_eq_right (by norm_num : 2 * (1/2 : ℝ) - 1 ≤ 0)]
      norm_num
  · -- majors k ≥ 1: x ∈ (0, 1/2], α = 1
    rw [if2Δ_succ n]
    have hb := if2x_bounds (n + 1)
    have hp := hb.1.1
    have hhalf := hb.2 (Nat.succ_ne_zero n)
    have htr : if2D.trial (if2x (n + 1)) 1 = 3 * if2x (n + 1) ^ 3 := by
      show (1 - 1) * if2x (n + 1) + 3 * if2x (n + 1) ^ 3 * max (2 * 1 - 1) 0 =
        3 * if2x (n + 1) ^ 3
      rw [max_eq_left (by norm_num : (0:ℝ) ≤ 2 * 1 - 1)]
      ring
    have hfac : (0:ℝ) ≤ if2x (n + 1) * (1/2 - if2x (n + 1)) * (3 * if2x (n + 1) + 2) :=
      mul_nonneg (mul_nonneg hp.le (by linarith)) (by linarith)
    refine ⟨?_, ⟨?_, ?_⟩, ?_⟩
    · intro hmem
      have h2 : (2:ℝ) ≤ |if2D.trial (if2x (n + 1)) 1| := hmem
      rw [htr, abs_of_nonneg (by positivity)] at h2
      nlinarith [mul_nonneg (mul_nonneg (by linarith : (0:ℝ) ≤ 1/2 - if2x (n + 1))
        hp.le) hp.le]
    · show -(if2x (n + 1) ^ 2 * 1) < 0
      nlinarith [pow_pos hp 2]
    · show (1/4 : ℝ) * |if2x (n + 1)| ^ (2:ℝ) <
        (-(-(if2x (n + 1) ^ 2 * 1))) ^ (1:ℝ) * (1:ℝ) ^ (1 - (1:ℝ))
      rw [abs_of_nonneg hp.le, neg_neg, Real.rpow_one,
        show (1:ℝ) - 1 = 0 by norm_num, Real.rpow_zero, mul_one,
        show (2:ℝ) = ((2:ℕ):ℝ) by norm_num, Real.rpow_natCast]
      nlinarith [pow_pos hp 2]
    · show if2D.trial (if2x (n + 1)) 1 ≤ if2x (n + 1) + (1/2) * (-(if2x (n + 1) ^ 2 * 1))
      rw [htr]
      nlinarith [hfac]

/-- The positive IF run: `x_k` by `if2x`, filter frozen at `F₀`, every major an accepted
f-step at the committed rung `if2Δ k` (`α = 1/2` at major 0 — the backtrack — and `α = 1`
after). -/
noncomputable def if2Run : CriticalityRun (if2P.strategy if2P.openRegion) (1/2 : ℝ) if2D where
  seq k := ⟨if2x k, if2P.F0⟩
  kind _ := .fStep
  Δ := if2Δ
  Δ_pos k := by unfold if2Δ; split <;> norm_num
  f_coh k _ := ⟨if2_fstep k, rfl⟩
  h_coh _ h := nomatch h
  r_coh _ h := nomatch h

/-- **The positive-data consistency witness for `wb_theorem2`** (added 2026-12-14 per the
faithfulness review): the full IL row set is satisfied by a run with `θ_k = |x_k| > 0` at
EVERY major AND at least one genuine backtrack — major 0's ladder is `j = 1` with the full
step `α = 1` REJECTED (its trial value 3 violates the filter's `θmax = 2` ceiling, so BOTH
acceptance branches fail on membership) and `α = 1/2` committed. The per-ε IL2 package holds
with `ε₁ := ε/2`: the gates `ε ≤ χ_k = |x_k|` and `θ_k = |x_k| ≤ ε/2` are jointly
unsatisfiable, so the certificate clause is VACUOUS. Each gate alone holds at some index (χ
and θ coincide and decrease through every level), but never both at once, so the
certificate itself is never used. NOT exercised (scoped re-review, 2026-12-14): the IL2
certificate clause; `hL4` (vacuous at `θ_k > 0`); `αmin ≡ 0`; `hIL6R` (no restores); h-steps
and filter growth (filter frozen at `F₀`); any rejection other than the `θmax` membership
one.

RULE-LEVEL (module header): toy oracle data; no solver-run claim. -/
theorem wb_theorem2_pos_consistent :
    Tendsto (hSeq if2D.toLS if2Run.seq) atTop (𝓝 0) ∧
      Filter.liminf if2Run.critSeq Filter.atTop = 0 := by
  have hb : ∀ k : ℕ, 0 < if2x k ∧ if2x k ≤ 1 := fun k => (if2x_bounds k).1
  refine wb_theorem2 if2P if2D (by norm_num) (by norm_num) if2Run
    ⟨rfl, ?_⟩
    (L := 0) (fun k => ?_)
    (M := 1) one_pos (s := fun x => -(x ^ 2)) (fun x α => ?_) (fun k => ?_)
    (fun k hθ0 α hα0 _ => ?_)
    (αmin := fun _ => 0)
    (fun ε hε => ⟨ε/2, 1, by positivity, one_pos, fun k α hχ hθ _ _ => ?_,
      fun k _ _ => ?_⟩)
    (Cθ := 4) (Cφ := 4) (by norm_num) (by norm_num)
    (fun k α hα0 hα1 => ?_) (fun k α hα0 hα1 => ?_)
    (r := 1/2) (by norm_num) (by norm_num)
    ?_
    (fun k h => by simp [if2Run] at h)
  · -- FilterInit: θ₀ = |1| < θmax = 2
    show |(1:ℝ)| < 2
    rw [abs_one]
    norm_num
  · -- hL1: 0 ≤ φ_k = x_k
    exact (hb k).1.le
  · -- hlin: −(x²·α) = α·(−x²)
    show -(x ^ 2 * α) = α * -(x ^ 2)
    ring
  · -- hslope: |−x_k²| ≤ 1
    show |-(if2x k ^ 2)| ≤ 1
    rw [abs_neg, abs_of_nonneg (sq_nonneg _)]
    nlinarith [(hb k).1, (hb k).2]
  · -- hL4 (gated): θ_k = |x_k| > 0, so the gate never opens
    have h0 : |if2x k| = 0 := hθ0
    rw [abs_of_nonneg (hb k).1.le] at h0
    exact absurd h0 (ne_of_gt (hb k).1)
  · -- IL2 certificate clause: the gates ε ≤ |x_k| and |x_k| ≤ ε/2 are jointly unsatisfiable
    have h1 : ε ≤ |if2x k| := hχ
    have h2 : |if2x k| ≤ ε/2 := hθ
    linarith
  · -- IL2 αmin bound: 0 ≤ δ·θ^{s_θ}/ε₂^{s_φ}
    show (0:ℝ) ≤ 1/4 * |if2x k| ^ (2:ℝ) / (1:ℝ) ^ (1:ℝ)
    positivity
  · -- IL7θ: |trial| ≤ (1 − α)·|x_k| + 4·α²
    have hx := hb k
    have ht := if2_trial_nonneg (if2x k) α hx.1.le hα1
    show |(1 - α) * if2x k + 3 * if2x k ^ 3 * max (2 * α - 1) 0| ≤
      (1 - α) * |if2x k| + 4 * α ^ 2
    rw [abs_of_nonneg ht, abs_of_nonneg hx.1.le]
    have hbump := if2_bump_le (if2x k) α hx.1.le hx.2
    linarith
  · -- IL7φ: trial ≤ x − x²·α + 4·α²
    have hx := hb k
    have hbump := if2_bump_le (if2x k) α hx.1.le hx.2
    show (1 - α) * if2x k + 3 * if2x k ^ 3 * max (2 * α - 1) 0 ≤
      if2x k - if2x k ^ 2 * α + 4 * α ^ 2
    nlinarith [mul_nonneg (mul_nonneg hα0.le hx.1.le) (sub_nonneg.mpr hx.2)]
  · -- hIL6: major 0 commits rung 1 after a GENUINE rejection of rung 0; later majors commit
    -- rung 0
    intro k
    rcases k with _ | n
    · refine ⟨1, ?_, ?_⟩
      · show (1/2 : ℝ) = (1/2) ^ 1
        norm_num
      · intro i hi
        interval_cases i
        rw [pow_zero]
        have hmem3 : (2:ℝ) ≤ |if2D.trial (if2x 0) 1| := by
          have htr1 : if2D.trial (if2x 0) 1 = 3 := by
            show (1 - 1) * (1:ℝ) + 3 * (1:ℝ) ^ 3 * max (2 * 1 - 1) 0 = 3
            rw [max_eq_left (by norm_num : (0:ℝ) ≤ 2 * 1 - 1)]
            norm_num
          rw [htr1, abs_of_nonneg (by norm_num : (0:ℝ) ≤ 3)]
          norm_num
        rintro (hF | hH)
        · exact hF.1 hmem3
        · exact hH.1 hmem3
    · refine ⟨0, ?_, fun i hi => absurd hi (Nat.not_lt_zero i)⟩
      show if2Δ (n + 1) = ((1:ℝ)/2) ^ 0
      rw [if2Δ_succ n, pow_zero]

end CriticalityModels

end GlobalizationProofs

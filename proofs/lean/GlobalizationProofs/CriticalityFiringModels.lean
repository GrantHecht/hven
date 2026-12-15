import GlobalizationProofs.CriticalityModels

/-!
# P-2 (2026-12-14, reviewed 2026-12-14): consistency witnesses that FIRE the certificate

**Reviewed 2026-12-14** (P-1/P-2/P-3 and their R1–R9 fix round): review by Opus at `50bb2c149`;
fix round verified by the lead's diff check at `418fcb6e7`; the R6 witness
`sq1_noSub_propagates_consistent` and the ungated-ladder lemma were checked by the lead at
statement level only. Reviewed means the statements and prose are faithful as scoped, nothing
more: not a solver-run convergence claim; a conditional schema stays conditional.

The positive models of `CriticalityModels` were reviewed (2026-12-14) as NOT exercising the
certificate rows. On `sq2Run` the hL3/hL7 packages are vacuous on their tails (all h-steps,
`pred ≡ 0`). On `if2Run` as instantiated there, the IL2 certificate clause is vacuous: the
choice `ε₁ = ε/2` with `χ = θ = |x|` makes the two gates contradictory. This file supplies
witnesses whose certificate rows are non-vacuous: their gates open.

* **SQ-1** (`sq3Run`, `sq1_trichotomy_fires_consistent`, `sq1_fTail_liminf_fires_consistent`).
  The state is `(y, z) ∈ ℝ²` with `θ = |y|`, `φ = z²`, `χ = |z|` and
  `pred((y, z), Δ) = ½·χ·min(χ, Δ)` — the Cauchy-contract form `c·χ·min(χ, Δ)`, `c = ½` —
  which is `> 0` on every f-step. The trial is RADIUS-DEPENDENT:
  `trial((y, z), Δ) = (y², z − min(z, Δ)/2 + max(2Δ − 1, 0)/2)`. The bump above `Δ = 1/2`
  makes the start rung `Δ = 1` fail Armijo at EVERY major, so every major commits `Δ = 1/2`
  after one genuine backtrack. Along the run `y_k = 2^{-2^{k+1}}` (`h_k > 0` at every major,
  quadratic contraction) and `z_k = 2^{-(k+1)}`. Every major is an accepted f-step. The hL3,
  hL7f and hL7h packages hold with tail index `K = 0` and their gates open wherever `ε ≤ χ_k`
  (`sq3_gate_opens`). hL7h genuinely needs its compatibility gate: it fails below
  `Δ = h_k/√2`.
* **IF-2** (`wb_theorem2_cert_fires`): the SAME run `if2Run` (`θ_k = |x_k| > 0`, one genuine
  backtrack), re-instantiated with the IL2 package `ε₁ = 1`, `ε₂ = ε²` and a POSITIVE
  `αmin k = δ·θ_k²`. The gate `ε ≤ χ_k ∧ θ_k ≤ ε₁` opens at major 0 for every `ε ≤ 1`
  (`if2_gate_opens`), and the certificate `ε₂·α ≤ pred` is [CHANGED 2026-12-14, flag 4; was
  "used there"] non-vacuous: the gate opens at major 0, so the row is a genuinely true inequality
  there. (`wb_theorem2` consumes the IL2 rows only inside branches this run does not realize:
  the run is all-f, so its proof takes the all-f-tail case, where the rows feed only
  `wb_fTail_crit_tendsto`'s `by_contra` branch (`χ ↛ 0`, false here since `χ_k = |x_k| → 0`);
  the T10 case — whose row uses sit in the h-step/restore `exfalso` branches — is not taken.)

**Classification: RULE-LEVEL** (PROCESS rule 4) — toy oracle data no shipped solver produces;
these models show the hypothesis sets are consistent with the certificate rows in use. They claim
nothing about any solver run or about the shipped system satisfying the L/IL rows.
-/

namespace GlobalizationProofs

namespace CriticalityModels

open Filter Topology SqpQuadratic SqpCriticality FilterCriticality

/-! ## SQ-1: the firing witness -/

/-- The firing SQ oracle on `ℝ × ℝ`: `θ = |y|`, `φ = z²`, `χ = |z|`,
`pred = ½·|z|·min(|z|, Δ)`, and the radius-dependent trial
`(y, z) ↦ (y², z − min(z, Δ)/2 + max(2Δ − 1, 0)/2)`. -/
noncomputable def sq3D : CritData (ℝ × ℝ) where
  meas x := ⟨|x.1|, x.2 ^ 2, abs_nonneg _⟩
  trial x Δ := (x.1 ^ 2, x.2 - min x.2 Δ / 2 + max (2 * Δ - 1) 0 / 2)
  pred x Δ := 1/2 * |x.2| * min |x.2| Δ
  crit x := |x.2|
  crit_nonneg x := abs_nonneg x.2

/-- Feasibility part of the run: `y_k = 2^{-2^{k+1}}` (`y₀ = 1/4`, `y_{k+1} = y_k²`). -/
noncomputable def sq3y (k : ℕ) : ℝ := (1/2 : ℝ) ^ (2 ^ (k + 1))

/-- Optimality part of the run: `z_k = 2^{-(k+1)}`. -/
noncomputable def sq3z (k : ℕ) : ℝ := (1/2 : ℝ) ^ (k + 1)

theorem sq3y_succ (k : ℕ) : sq3y (k + 1) = sq3y k ^ 2 := by
  unfold sq3y
  rw [← pow_mul, pow_succ 2 (k + 1)]

theorem sq3y_pos (k : ℕ) : 0 < sq3y k := by unfold sq3y; positivity

theorem sq3y_le (k : ℕ) : sq3y k ≤ 1/4 := by
  unfold sq3y
  have h2 : 2 ≤ 2 ^ (k + 1) := by
    have := Nat.one_lt_two_pow (Nat.succ_ne_zero k)
    omega
  calc (1/2 : ℝ) ^ (2 ^ (k + 1)) ≤ (1/2 : ℝ) ^ 2 :=
        pow_le_pow_of_le_one (by norm_num) (by norm_num) h2
    _ = 1/4 := by norm_num

theorem sq3z_pos (k : ℕ) : 0 < sq3z k := by unfold sq3z; positivity

theorem sq3z_le (k : ℕ) : sq3z k ≤ 1/2 := by
  unfold sq3z
  rw [pow_succ]
  have := pow_le_one₀ (by norm_num : (0:ℝ) ≤ 1/2) (by norm_num : (1/2 : ℝ) ≤ 1) (n := k)
  nlinarith

/-- The switching budget along the run: `y_k² ≤ ½·z_k²`, i.e.
`2^{-2^{k+2}} ≤ 2^{-(2k+3)}` (from `2k + 3 ≤ 2^{k+2}`). -/
theorem sq3_switch_budget (k : ℕ) : sq3y k ^ 2 ≤ 1/2 * sq3z k ^ 2 := by
  unfold sq3y sq3z
  rw [← pow_mul, ← pow_mul]
  have hk : k < 2 ^ k := Nat.lt_two_pow_self
  have hexp : 2 * k + 3 ≤ 2 ^ (k + 1) * 2 := by
    rw [pow_succ]
    omega
  have h1 : (1/2 : ℝ) ^ (2 ^ (k + 1) * 2) ≤ (1/2 : ℝ) ^ (2 * k + 3) :=
    pow_le_pow_of_le_one (by norm_num) (by norm_num) hexp
  have h2 : (1/2 : ℝ) ^ (2 * k + 3) = 1/2 * (1/2 : ℝ) ^ ((k + 1) * 2) := by
    rw [show (k + 1) * 2 = 2 * k + 2 by ring, pow_succ]
    ring
  linarith

/-- The run's commit at `Δ = 1/2`: no bump (`max(0, 0) = 0`), and `min(z_k, 1/2) = z_k`, so
`z ↦ z/2` and `y ↦ y²`. -/
theorem sq3_trial_half (k : ℕ) :
    sq3D.trial (sq3y k, sq3z k) (1/2) = (sq3y (k + 1), sq3z (k + 1)) := by
  show (sq3y k ^ 2, sq3z k - min (sq3z k) (1/2) / 2 + max (2 * (1/2) - 1) 0 / 2) =
    (sq3y (k + 1), sq3z (k + 1))
  rw [min_eq_left (sq3z_le k), sq3y_succ]
  congr 1
  rw [max_eq_left (by norm_num : (0:ℝ) ≤ 2 * (1/2) - 1)]
  unfold sq3z
  rw [pow_succ (1/2 : ℝ) (k + 1)]
  ring

/-- Every committed step is an accepted f-step at `Δ = 1/2` (width `τ ≡ 1`). -/
theorem sq3_fstep (k : ℕ) :
    FStep (sqP.strategy sqP.klvUpdate) (1/2) sq3D.toLS
      (⟨(sq3y k, sq3z k), 1⟩ : St (ℝ × ℝ) ℝ) (1/2) := by
  have hy := sq3y_pos k
  have hz := sq3z_pos k
  have hzle := sq3z_le k
  refine (SqpQuadratic.fStep_iff_code sqP sqP.klvUpdate (1/2) sq3D.toPredData _ _).mpr
    ⟨?_, ?_, ?_⟩
  · show |(sq3D.trial (sq3y k, sq3z k) (1/2)).1| ≤ 1
    rw [sq3_trial_half, abs_of_pos (sq3y_pos _)]
    linarith [sq3y_le (k + 1)]
  · show (1:ℝ) * |sq3y k| ^ 2 ≤ 1/2 * |sq3z k| * min |sq3z k| (1/2)
    rw [abs_of_pos hy, abs_of_pos hz, min_eq_left hzle]
    nlinarith [sq3_switch_budget k]
  · show 1/2 * (1/2 * |sq3z k| * min |sq3z k| (1/2)) ≤
      sq3z k ^ 2 - (sq3D.trial (sq3y k, sq3z k) (1/2)).2 ^ 2
    rw [sq3_trial_half, abs_of_pos hz, min_eq_left hzle]
    show 1/2 * (1/2 * sq3z k * sq3z k) ≤ sq3z k ^ 2 - sq3z (k + 1) ^ 2
    have : sq3z (k + 1) = sq3z k / 2 := by unfold sq3z; rw [pow_succ (1/2 : ℝ) (k + 1)]; ring
    rw [this]
    nlinarith

/-- **The backtrack**: at every major the start rung `Δ = 1` is REJECTED. It is not an f-step,
because the bump `max(2·1 − 1, 0)/2 = 1/2` makes Armijo fail: `φ(trial) = (z/2 + 1/2)² > z²`.
It is not an h-step, because switching HOLDS (`y² ≤ ½·z²`), so the h-branch's `¬switching`
fails. -/
theorem sq3_rung0_rejected (k : ℕ) :
    ¬ Acceptable (sqP.strategy sqP.klvUpdate) (1/2) sq3D.toLS
      (⟨(sq3y k, sq3z k), 1⟩ : St (ℝ × ℝ) ℝ) 1 := by
  have hy := sq3y_pos k
  have hz := sq3z_pos k
  have hzle := sq3z_le k
  rintro (hF | hH)
  · have harm := ((SqpQuadratic.fStep_iff_code sqP sqP.klvUpdate (1/2) sq3D.toPredData _ _).mp
      hF).2.2
    have h1 : 1/2 * (1/2 * |sq3z k| * min |sq3z k| 1) ≤
        sq3z k ^ 2 - (sq3z k - min (sq3z k) 1 / 2 + max (2 * 1 - 1) 0 / 2) ^ 2 := harm
    rw [abs_of_pos hz, min_eq_left (by linarith : sq3z k ≤ 1),
      max_eq_left (by norm_num : (0:ℝ) ≤ 2 * 1 - 1)] at h1
    nlinarith
  · apply hH.2.1
    show (1:ℝ) * |sq3y k| ^ 2 ≤ -(-(1/2 * |sq3z k| * min |sq3z k| 1))
    rw [neg_neg, abs_of_pos hy, abs_of_pos hz, min_eq_left (by linarith : sq3z k ≤ 1)]
    nlinarith [sq3_switch_budget k]

/-- The firing SQ run: `x_k = (y_k, z_k)`, width `τ ≡ 1` (= `FunnelInit`'s
`max(1, 2·y₀) = 1`), every major an accepted f-step committed at `Δ = 1/2` after rejecting
`Δ = 1`. -/
noncomputable def sq3Run : CriticalityRun (sqP.strategy sqP.klvUpdate) (1/2 : ℝ) sq3D where
  seq k := ⟨(sq3y k, sq3z k), 1⟩
  kind _ := .fStep
  Δ _ := 1/2
  Δ_pos _ := by norm_num
  f_coh k _ := by
    refine ⟨sq3_fstep k, ?_⟩
    show (⟨(sq3y (k + 1), sq3z (k + 1)), 1⟩ : St (ℝ × ℝ) ℝ) =
      ⟨sq3D.trial (sq3y k, sq3z k) (1/2), 1⟩
    rw [sq3_trial_half]
  h_coh _ h := nomatch h
  r_coh _ h := nomatch h

/-- The L3 row (`c₁ = 1/2`, `κH = 0`) holds at EVERY major and radius: the oracle's `pred` IS
the contract value. -/
theorem sq3_L3 (k : ℕ) (Δ : ℝ) :
    Sq1Cert (1/2) 0 (sq3D.crit (sq3Run.seq k).x) Δ (sq3D.pred (sq3Run.seq k).x Δ) := by
  show 1/2 * (|sq3z k| * min (|sq3z k| / (1 + 0)) Δ) ≤ 1/2 * |sq3z k| * min |sq3z k| Δ
  rw [add_zero, div_one]
  linarith

/-- The above-ceiling L3 row of P-3(b) (`ν = 1` here): `pred` is monotone in `Δ`, so above
`ν` it dominates the contract value at `ν`. -/
theorem sq3_L3_above (k : ℕ) (Δ : ℝ) (hΔ : 1 < Δ) :
    Sq1Cert (1/2) 0 (sq3D.crit (sq3Run.seq k).x) 1 (sq3D.pred (sq3Run.seq k).x Δ) := by
  show 1/2 * (|sq3z k| * min (|sq3z k| / (1 + 0)) 1) ≤ 1/2 * |sq3z k| * min |sq3z k| Δ
  rw [add_zero, div_one]
  have h := min_le_min_left |sq3z k| hΔ.le
  have ha := abs_nonneg (sq3z k)
  nlinarith [mul_le_mul_of_nonneg_left h ha]

/-- The L7f row (KLV26 Lemma 2 (18) shape, `n = 1`, `M = 4`) at EVERY radius: the bump costs
at most `max(2Δ−1,0)/2 ≤ min(Δ, Δ²)` and is absorbed by `n·M·Δ²`. -/
theorem sq3_L7f (k : ℕ) (Δ : ℝ) (hΔ : 0 < Δ) :
    sq3D.pred (sq3Run.seq k).x Δ - 1 * 4 * Δ ^ 2 ≤
      (curM sq3D.toLS (sq3Run.seq k)).φ - (trialM sq3D.toLS (sq3Run.seq k) Δ).φ := by
  have hz := sq3z_pos k
  have hzle := sq3z_le k
  show 1/2 * |sq3z k| * min |sq3z k| Δ - 1 * 4 * Δ ^ 2 ≤
    sq3z k ^ 2 - (sq3z k - min (sq3z k) Δ / 2 + max (2 * Δ - 1) 0 / 2) ^ 2
  rw [abs_of_pos hz]
  set mm := min (sq3z k) Δ with hmm
  set b := max (2 * Δ - 1) 0 / 2 with hb
  have hm0 : 0 ≤ mm := le_min hz.le hΔ.le
  have hmz : mm ≤ sq3z k := min_le_left _ _
  have hmΔ : mm ≤ Δ := min_le_right _ _
  have hb0 : 0 ≤ b := by rw [hb]; exact div_nonneg (le_max_right _ _) (by norm_num)
  have hbΔ : b ≤ Δ := by
    rw [hb]
    rcases le_total (2 * Δ - 1) 0 with h | h
    · rw [max_eq_right h]; linarith
    · rw [max_eq_left h]; linarith
  have hbΔ2 : b ≤ Δ ^ 2 := by
    rw [hb]
    rcases le_total (2 * Δ - 1) 0 with h | h
    · rw [max_eq_right h, zero_div]; positivity
    · rw [max_eq_left h]; nlinarith [sq_nonneg (Δ - 1/2)]
  nlinarith [mul_le_mul hmΔ hmΔ hm0 hΔ.le, mul_le_mul_of_nonneg_left hbΔ hb0,
    mul_nonneg hm0 hz.le, mul_nonneg (sub_nonneg.mpr hmz) hb0]

/-- The L7h row (KLV26 Lemma 2 (19) summed, `n = 1`, `m = 1`, `M = 4`) at every COMPATIBLE
radius `Δ ≥ 1·h_k`: `θ(trial) = y_k² ≤ Δ² ≤ 2·Δ²`. The gate is genuinely needed (the bound
fails for `Δ < y_k/√2`). -/
theorem sq3_L7h (k : ℕ) (Δ : ℝ) (hΔ : 0 < Δ) (hgate : 1 * (curM sq3D.toLS (sq3Run.seq k)).θ ≤ Δ) :
    (trialM sq3D.toLS (sq3Run.seq k) Δ).θ ≤ 1 / 2 * 1 * 1 * 4 * Δ ^ 2 := by
  have hy := sq3y_pos k
  have hg : sq3y k ≤ Δ := by
    have : (curM sq3D.toLS (sq3Run.seq k)).θ = sq3y k := abs_of_pos hy
    linarith
  show |sq3y k ^ 2| ≤ 1 / 2 * 1 * 1 * 4 * Δ ^ 2
  rw [abs_of_nonneg (sq_nonneg _)]
  nlinarith [mul_le_mul hg hg hy.le hΔ.le]

/-- **The gates OPEN**: for every `ε ∈ (0, 1/2]`, major 0 has `ε ≤ χ_0 = 1/2`, and the committed
radius `1/2` is compatible (`1·h_0 = 1/4 ≤ 1/2`). The rows are non-vacuous: the gates open at
major 0, so the rows are genuinely true inequalities there (T3 consumes rows only inside a
contradiction branch no consistent model realizes). More generally every major `k` with
`2^{-(k+1)} ≥ ε` is gated in. -/
theorem sq3_gate_opens (ε : ℝ) (hε : ε ≤ 1/2) :
    ε ≤ sq3D.crit (sq3Run.seq 0).x ∧
      1 * (curM sq3D.toLS (sq3Run.seq 0)).θ ≤ sq3Run.Δ 0 := by
  constructor
  · show ε ≤ |sq3z 0|
    rw [abs_of_pos (sq3z_pos 0)]
    unfold sq3z
    norm_num
    linarith
  · show 1 * |sq3y 0| ≤ 1/2
    rw [abs_of_pos (sq3y_pos 0)]
    linarith [sq3y_le 0]

/-- **P-2, SQ-1: a consistency witness that FIRES the certificate** (2026-12-14, reviewed 2026-12-14).
The full re-gated hypothesis set of `sq1_trichotomy` is satisfied by `sq3Run`:
- every major is an accepted f-step, with `pred_k = ½·χ_k·min(χ_k, 1/2) > 0`;
- `h_k > 0` at every major;
- one genuine backtrack per major (`sq3_rung0_rejected`, an Armijo rejection of the start rung
  `Δ = 1`, which is compatible: `μ₆·h_k ≤ 1`);
- the hL3/hL7f/hL7h packages hold with tail index `K = 0` and constants uniform in `ε`
  (`c₁ = 1/2`, `μc = 1`, `n = m = 1`, `M = 4`), and are non-vacuous: the gates open at major 0,
  so the rows are genuinely true inequalities there (`sq3_gate_opens`; T3 consumes rows only
  inside a contradiction branch no consistent model realizes).

T3's conclusion is reached in its SECOND disjunct (`χ_k → 0` along accepted f-steps).

NOT exercised (PROCESS rule 5):
- h-steps and restores: the width never updates, and `HBranchCriticality` and the restore cap
  are untouched;
- the hypothetical branch "`χ ≥ ε` on a tail" is never realized (inherent to any consistent
  model: T3 argues by contradiction there);
- tail indices `K > 0`, and constants depending on `ε`;
- the compatibility gate never binds at a COMMITTED or REJECTED rung (`h_k ≤ 1/4`), though L7h
  genuinely needs it below `Δ = h_k/√2`;
- rejections other than Armijo, and ladders deeper than one rung;
- carry-forward and radius growth: `Δstart ≡ Δfl = 1`;
- `κH = 0` (L2 trivial);
- a certificate with slack: it is tight (`pred` equals the contract value);
- the decoupled product oracle (`θ` reads only `y`; `φ`, `χ`, `pred` only `z`);
- the above-`ν` clause of P-3(b)'s ceilinged hL3 package: it holds (`sq3_L3_above`, from
  monotone `pred`) but T3 never consumes it, because every committed radius `1/2` is below
  `ν = 1`.

**Classification: RULE-LEVEL** — toy oracle data, no solver-run claim. -/
theorem sq1_trichotomy_fires_consistent :
    Tendsto (hSeq sq3D.toLS sq3Run.seq) atTop (𝓝 0) ∧
      ((∃ᶠ k in Filter.atTop, sq3Run.kind k ≠ .fStep) ∨
        ∀ ε, 0 < ε → ∃ᶠ k in Filter.atTop,
          sq3Run.kind k = .fStep ∧ sq3D.crit (sq3Run.seq k).x < ε) := by
  refine sq1_trichotomy sqP sq3D sq3Run (by norm_num) (by norm_num) ?_
    (L := 0) (fun k => sq_nonneg _)
    (κH := 0) le_rfl
    (fun ε _ => ⟨0, 1/2, 1, 1, by norm_num, one_pos, one_pos,
      fun k _ _ Δ _ _ _ => sq3_L3 k Δ, fun k _ _ _ Δ hΔ => sq3_L3_above k Δ hΔ⟩)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0) (fun _ _ => le_rfl)
    (μ₆ := 1) one_pos
    (fun k => ⟨1, by show (1/2 : ℝ) = 1 * (1/2) ^ 1; norm_num, fun i hi _ => by
      interval_cases i
      show ¬ Acceptable (sqP.strategy sqP.klvUpdate) (1/2) sq3D.toLS
        (⟨(sq3y k, sq3z k), 1⟩ : St (ℝ × ℝ) ℝ) (1 * (1/2 : ℝ) ^ 0)
      rw [pow_zero, mul_one]
      exact sq3_rung0_rejected k⟩)
    (fun ε _ => ⟨0, 1, 4, 1, 1, one_pos, by norm_num, one_pos, one_pos,
      fun k _ _ Δ hΔ _ _ => sq3_L7f k Δ hΔ⟩)
    (fun ε _ => ⟨0, 1, 1, 4, 1, 1, one_pos, one_pos, by norm_num, one_pos, one_pos,
      fun k _ _ Δ hΔ hg _ => sq3_L7h k Δ hΔ hg⟩)
  -- FunnelInit: τ₀ = 1 = max 1 (2·|y₀|) with y₀ = 1/4
  show (1:ℝ) = max 1 (2 * |sq3y 0|)
  rw [abs_of_pos (sq3y_pos 0), max_eq_left (by linarith [sq3y_le 0])]

/-- **P-2, SQ-1, the liminf reading on the same firing witness** (SQ1-T4 instantiated; the run is
all-f, so T4's hypotheses apply verbatim): `liminf χ = 0` along the named accepted-f filter.
Same NOT-exercised list as `sq1_trichotomy_fires_consistent`. RULE-LEVEL. -/
theorem sq1_fTail_liminf_fires_consistent :
    Filter.liminf sq3Run.critSeq sq3Run.fFilter = 0 :=
  sq1_fTail_liminf sqP sq3D sq3Run (by norm_num) (by norm_num)
    (by
      show (1:ℝ) = max 1 (2 * |sq3y 0|)
      rw [abs_of_pos (sq3y_pos 0), max_eq_left (by linarith [sq3y_le 0])])
    (L := 0) (fun k => sq_nonneg _)
    (κH := 0) le_rfl
    (fun ε _ => ⟨0, 1/2, 1, 1, by norm_num, one_pos, one_pos,
      fun k _ _ Δ _ _ _ => sq3_L3 k Δ, fun k _ _ _ Δ hΔ => sq3_L3_above k Δ hΔ⟩)
    (Δfl := 1) (γ := 1/2) one_pos (by norm_num) (by norm_num)
    (Δstart := fun _ => 1) (K₀ := 0) (fun _ _ => le_rfl)
    (μ₆ := 1) one_pos
    (fun k => ⟨1, by show (1/2 : ℝ) = 1 * (1/2) ^ 1; norm_num, fun i hi _ => by
      interval_cases i
      show ¬ Acceptable (sqP.strategy sqP.klvUpdate) (1/2) sq3D.toLS
        (⟨(sq3y k, sq3z k), 1⟩ : St (ℝ × ℝ) ℝ) (1 * (1/2 : ℝ) ^ 0)
      rw [pow_zero, mul_one]
      exact sq3_rung0_rejected k⟩)
    (fun ε _ => ⟨0, 1, 4, 1, 1, one_pos, by norm_num, one_pos, one_pos,
      fun k _ _ Δ hΔ _ _ => sq3_L7f k Δ hΔ⟩)
    (fun ε _ => ⟨0, 1, 1, 4, 1, 1, one_pos, one_pos, by norm_num, one_pos, one_pos,
      fun k _ _ Δ hΔ hg _ => sq3_L7h k Δ hΔ hg⟩)
    (K := 0) (fun _ _ => rfl)

/-! ## IF-2: the IL2 gate OPEN on `if2Run` -/

/-- **The IL2 gate opens**: for every `ε ∈ (0, 1]`, major 0 of `if2Run` has `ε ≤ χ_0 = 1` and
`θ_0 = 1 ≤ ε₁ = 1`. -/
theorem if2_gate_opens (ε : ℝ) (hε1 : ε ≤ 1) :
    ε ≤ if2D.crit (if2Run.seq 0).x ∧ (curM if2D.toLS (if2Run.seq 0)).θ ≤ 1 := by
  have h0 : if2x 0 = 1 := rfl
  constructor
  · show ε ≤ |if2x 0|
    rw [h0, abs_one]
    exact hε1
  · show |if2x 0| ≤ 1
    rw [h0, abs_one]

/-- **P-2, IF-2: `wb_theorem2` with the IL2 certificate NON-VACUOUS** (2026-12-14, reviewed
2026-12-14; [CHANGED 2026-12-14, flag 4: the title said "USED"; see the module header]).

The run is the reviewed `if2Run`: `θ_k = |x_k| > 0` at every major, and one genuine backtrack
(major 0 rejects `α = 1` on the filter's `θmax` membership and commits `α = 1/2`). It is
re-instantiated with the IL2 package `ε₁ = 1`, `ε₂ = ε²`, under which the gate
`ε ≤ χ_k ∧ θ_k ≤ ε₁` OPENS at major 0 for every `ε ≤ 1` (`if2_gate_opens`). There, and at
every gated major, the certificate `ε²·α ≤ pred = x_k²·α` is a real inequality, from
`ε ≤ |x_k|`: non-vacuous, the gate opens at major 0, so the row is a genuinely true inequality
there. It is not consumed constructively by `wb_theorem2` on this run (all-f run: the rows reach
only `wb_fTail_crit_tendsto`'s contradiction branch). The `αmin` clause is exercised with a
POSITIVE `αmin k = ¼·θ_k²`; it is bounded by
`δ·θ_k²/ε₂` because `ε₂ ≤ 1` at gated majors.

NOT exercised (PROCESS rule 5):
- `hL4`: `θ_k > 0`, so its `θ = 0` gate never opens;
- `hIL6R`: there are no restores, so `αmin` never binds;
- h-steps and filter growth: the filter stays frozen at `F₀`;
- any rejection other than the `θmax` membership one, and any backtrack after major 0;
- the hypothetical branch where the gate stays open on a whole tail (inherent: the theorem
  argues by contradiction);
- `ε > 1`, where the gate is closed at every major and the package is vacuous;
- the IPM-side regularization disclosure (IL7θ vs `δ_c`), which is outside a toy model.

**Classification: RULE-LEVEL** — toy oracle data, no solver-run claim. -/
theorem wb_theorem2_cert_fires :
    Tendsto (hSeq if2D.toLS if2Run.seq) atTop (𝓝 0) ∧
      Filter.liminf if2Run.critSeq Filter.atTop = 0 := by
  have hb : ∀ k : ℕ, 0 < if2x k ∧ if2x k ≤ 1 := fun k => (if2x_bounds k).1
  refine wb_theorem2 if2P if2D (by norm_num) (by norm_num) if2Run
    ⟨rfl, ?_⟩
    (L := 0) (fun k => ?_)
    (M := 1) one_pos (s := fun x => -(x ^ 2)) (fun x α => ?_) (fun k => ?_)
    (fun k hθ0 α hα0 _ => ?_)
    (αmin := fun k => 1/4 * |if2x k| ^ (2:ℝ))
    (fun ε hε => ⟨1, ε ^ 2, one_pos, by positivity, fun k α hχ _ hα0 _ => ?_,
      fun k hχ _ => ?_⟩)
    (Cθ := 4) (Cφ := 4) (by norm_num) (by norm_num)
    (fun k α hα0 hα1 => ?_) (fun k α hα0 hα1 => ?_)
    (r := 1/2) (by norm_num) (by norm_num)
    ?_
    (fun k h => by simp [if2Run] at h)
  · show |(1:ℝ)| < 2
    rw [abs_one]
    norm_num
  · exact (hb k).1.le
  · show -(x ^ 2 * α) = α * -(x ^ 2)
    ring
  · show |-(if2x k ^ 2)| ≤ 1
    rw [abs_neg, abs_of_nonneg (sq_nonneg _)]
    nlinarith [(hb k).1, (hb k).2]
  · have h0 : |if2x k| = 0 := hθ0
    rw [abs_of_nonneg (hb k).1.le] at h0
    exact absurd h0 (ne_of_gt (hb k).1)
  · -- the IL2 CERTIFICATE, non-vacuous (discharged at gated majors): ε ≤ |x_k| gives ε²·α ≤ x_k²·α
    have h1 : ε ≤ |if2x k| := hχ
    have hsq : ε ^ 2 ≤ if2x k ^ 2 := by
      rw [← sq_abs (if2x k)]
      exact pow_le_pow_left₀ hε.le h1 2
    show ε ^ 2 * α ≤ if2x k ^ 2 * α
    exact mul_le_mul_of_nonneg_right hsq hα0.le
  · -- the αmin clause with a POSITIVE αmin: ¼·θ² ≤ ¼·θ²/ε², since ε² ≤ 1 at gated majors
    have h1 : ε ≤ |if2x k| := hχ
    have hx1 : |if2x k| ≤ 1 := by rw [abs_of_nonneg (hb k).1.le]; exact (hb k).2
    have hε2 : ε ^ 2 ≤ 1 := by nlinarith
    have hε2pos : 0 < ε ^ 2 := by positivity
    show 1/4 * |if2x k| ^ (2:ℝ) ≤ 1/4 * |if2x k| ^ (2:ℝ) / (ε ^ 2) ^ (1:ℝ)
    rw [Real.rpow_one]
    exact le_div_self (by positivity) hε2pos hε2
  · have hx := hb k
    have ht := if2_trial_nonneg (if2x k) α hx.1.le hα1
    show |(1 - α) * if2x k + 3 * if2x k ^ 3 * max (2 * α - 1) 0| ≤
      (1 - α) * |if2x k| + 4 * α ^ 2
    rw [abs_of_nonneg ht, abs_of_nonneg hx.1.le]
    have hbump := if2_bump_le (if2x k) α hx.1.le hx.2
    linarith
  · have hx := hb k
    have hbump := if2_bump_le (if2x k) α hx.1.le hx.2
    show (1 - α) * if2x k + 3 * if2x k ^ 3 * max (2 * α - 1) 0 ≤
      if2x k - if2x k ^ 2 * α + 4 * α ^ 2
    nlinarith [mul_nonneg (mul_nonneg hα0.le hx.1.le) (sub_nonneg.mpr hx.2)]
  · intro k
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

import GlobalizationProofs.SqpCriticality

/-!
# P-1 (2026-12-14, reviewed 2026-12-14): `hNoSub` PROPAGATES from one index past the analysis tail

**Reviewed 2026-12-14** (P-1/P-2/P-3 and their R1–R9 fix round): review by Opus at `50bb2c149`;
fix round verified by the lead's diff check at `418fcb6e7`; the R6 witness
`sq1_noSub_propagates_consistent` and the ungated-ladder lemma were checked by the lead at
statement level only. Reviewed means the statements and prose are faithful as scoped, nothing
more: not a solver-run convergence claim; a conditional schema stays conditional.

The lead's P-1 question (scoped re-review of the crit lane, 2026-12-14): on an all-f tail with
`χ ≥ ε`, under the L7h accuracy row and `h → 0`, with carry-forward `hcf`, does SQ1-T6's
`hNoSub` (`μ·h_k ≤ Δ_k`) need to be assumed at EVERY tail major, or does it propagate from a
single index? The reviewer's sketch: the ladder floor + `hgap` give `Δ_k ≥ μ·h_k`; L7h gives
`h_{k+1} ≤ ½·n·m·M·Δ_k²`; with `h → 0` and `hcf`, `μ·h_{k+1} ≤ Δstart(k+1)`.

**Verdict: PROVED, with one quantifier correction to the sketch.** The quadratic bound
`h_{k+1} ≤ C·Δ_k²` (`C = ½·n·m·M`) yields `μ·h_{k+1} ≤ Δ_k` ONLY when `μ·C·Δ_k ≤ 1` (and only
when `Δ_k` is inside the row's range, `Δ_k ≤ ν`); for a LARGER committed radius the bound is
weaker than needed (e.g. `μ = C = 1`, `Δ_k = 2`, `h_{k+1} = 3 ≤ 4 = C·Δ_k²`, yet
`μ·h_{k+1} = 3 > 2 = Δ_k`). The large-radius case is closed instead by `h`-smallness at the
NEXT index — `μ·h_{k+1} ≤ ν` and `μ·C·(μ·h_{k+1}) ≤ 1` (`noSub_arith`) — which `h → 0` supplies
only past an index `K⋆` that depends on the ANALYSIS constants `μ`, `C`, `ν` (and `hgap`'s
`γ·Δacc`). So "hNoSub once" means: once at an index `K₁ ≥ K⋆`, where `K⋆` is also past the
per-ε package tails. That index is NOT code-known.

* `noSub_arith` — the scalar core (the case split on `Δ ≤ ν` and on `μ·C·Δ ≤ 1`).
* `sq1_noSub_step` — one step: `hNoSub` at an accepted f-step `k` (whose radius then sits in
  L7h's compatible range) + L7h at `k` + smallness of `h_{k+1}` + `hcf` + T2b's rows at `k+1`
  ⇒ `hNoSub` at `k+1` and `Δ_{k+1} ≥ min(Δ_k, γ·Δacc)`.
* `sq1_noSub_propagates` — the corollary the lead asked for: carry-forward + `hNoSub` at ONE
  index `K₁` (past `K⋆`) + L7h ⇒ `hNoSub` on the whole `K₁`-tail AND the committed-radius
  floor `min(Δ_{K₁}, γ·Δacc)` — no Δ° reset.
* `sq1_noSub_once_fTail_false` — SQ1-T6c with `hNoSub` assumed once instead of everywhere.
* `sq1_noSub_of_start_floor` — what discharges "hNoSub once" from the code side: a start radius
  `Δstart k ≥ Δfl` at ONE index `k` at which `μ·h_k ≤ min(Δfl, γ·Δacc)`.
* `sq1_noSub_propagates_consistent` (R6) — the PROCESS rule-5 consistency model: one run
  satisfying every hypothesis of `sq1_noSub_propagates` together, `hsmall` included.

**Code side (anchors @ f651ed1f8, verified this pass; statements document §10):** the shipped
radius never goes below `trust_region_min` (validated `> 0`, `src/sqp/sqp_options.cpp:202-215`):
every shrink is guarded by `shrink_hits_floor` (`src/sqp/sqp_solver.cpp:12448-12450`; reject
path `:11830` then `:11864`; routed-failure shrink `:11042`, `:11319`; rollback `:9435`), the
restoration restart is `max(trust_region_min, 0.1·Δ_base)` (`:8484`, `:12456-12460`), the
initial radius is `trust_region_initial ≥ trust_region_min` and a warm radius is clamped
(`:6089-6091`), and accepts keep or grow (`:12146`). Lead's ruling (2026-12-14): hL5 holds with
Δfl = trust_region_min on every major the run model represents. [CHANGED 2026-12-14, flag 3;
replaces: "A radius collapse is not prevented; it becomes a restoration request or one of the
finite stops below, all outside the infinite-run model."] A radius collapse is not prevented. A
floor-triggered restoration that RESUMES at h > 0 is a `restore` major inside the run model
(r_coh); a restoration that does not resume, and every finite stop listed below, is outside the
infinite-run model. Either way it ends the all-f tail the f-branch theorem reasons about. A
shrink that would cross the floor is not taken. Its outcomes are: on a
judged reject (`:11830`), the `kTrustRegionFloor` exit (`:11833-11837`) or a restoration
request (`:11847`); on a routed QP failure (`:11318-11319`), the `kTrustRegionFloor` exit
(`:11328-11332`), `kFinishQpFailure` at a feasible point with no restoration (`:11337-11341`),
or a restoration request (`:11347`); on the elastic-terminal ladder, the shrink rung is skipped
(`:11041-11043`), then `kFinishQpFailure` at a feasible point (`:11070-11074`) or a restoration
request (`:11077`); on a blocked non-finite rollback, `kNonFiniteIterate`/`kNonFiniteStart`
with `kNumericalError` (`:9494-9504`, `:10242-10250`). A restoration that does not resume ends
the solve (`:11861`, `:11363`, `:11111`). So on every major the run model represents,
`Δstart k ≥ trust_region_min`: `sq1_noSub_of_start_floor` at `Δfl = trust_region_min`
discharges `hNoSub` at EVERY major past the index where `μ·h_k ≤ min(trust_region_min, γ·Δacc)`,
and in particular "hNoSub once". Scale (rule 7): the model's `Δ` is in engine (column-scaled)
units, and at the default `trust_region_min = 1e-10` (`include/hven/sqp/sqp_options.h:708`)
that regime needs `h_k ≤ 1e-10/μ`, four orders below the default
`common.feasibility_tol = 1e-6` at `μ = 1` (`include/hven/solver/common_options.h:87`). A
finite solve reaches it, if at all, only long after its convergence test already counts the
point feasible.

**Conditional schemas, not solver-run claims.** Every theorem here is a statement about the
oracle run under named rows (L6's ladder, L7h, T2's acceptance window as `hAcc`, `hgap`,
`hcf`); none claims the shipped solver satisfies them. Tolerance gap (rule 7): the Lean model is
exact arithmetic, with exact `h`, exact radii and exact rung arithmetic; the code's floor test
is the floating-point `delta * 0.5 < trust_region_min`, with `delta` in engine units under
column scaling. The run model excludes SOC, elastic, zero-step, full-step and watchdog commits,
and an accepted commit later undone by the non-finite rollback (`:9433-9470`) (statements §5
item 5), and a restoration entered at `h = 0` (unrepresentable: `r_coh` needs `θ > 0`).
-/

namespace GlobalizationProofs

namespace SqpCriticality

open Filter Topology SqpQuadratic CriticalityRun

variable {X : Type}

/-- **P-1's scalar core.** If the next violation `hp` obeys the quadratic bound `hp ≤ C·Δ²`
whenever `Δ ≤ ν`, and is small at the scale of the analysis constants (`μ·hp ≤ ν` and
`μ·C·(μ·hp) ≤ 1`), then `μ·hp ≤ Δ` at EVERY radius `Δ > 0`. The quadratic bound alone does not
give this: it suffices only while `μ·C·Δ ≤ 1` (the sketch's step); above that, and above `ν`,
the smallness of `hp` does the work. -/
theorem noSub_arith {μ C ν Δ hp : ℝ} (hμ : 0 < μ) (hC : 0 < C) (hΔ : 0 < Δ)
    (hquad : Δ ≤ ν → hp ≤ C * Δ ^ 2)
    (hsν : μ * hp ≤ ν) (hsC : μ * C * (μ * hp) ≤ 1) : μ * hp ≤ Δ := by
  by_cases hΔν : Δ ≤ ν
  · have hq := hquad hΔν
    by_cases hc : μ * C * Δ ≤ 1
    · calc μ * hp ≤ μ * (C * Δ ^ 2) := mul_le_mul_of_nonneg_left hq hμ.le
        _ = (μ * C * Δ) * Δ := by ring
        _ ≤ 1 * Δ := mul_le_mul_of_nonneg_right hc hΔ.le
        _ = Δ := one_mul Δ
    · have hc' : 1 < μ * C * Δ := lt_of_not_ge hc
      have hμC : 0 < μ * C := mul_pos hμ hC
      have hlt : μ * C * (μ * hp) < μ * C * Δ := lt_of_le_of_lt hsC hc'
      exact (lt_of_mul_lt_mul_left hlt hμC.le).le
  · have hνΔ : ν < Δ := lt_of_not_ge hΔν
    linarith

/-- **P-1, one step** (2026-12-14, reviewed 2026-12-14). At an accepted f-step `k` that commits a
compatible radius (`hNoSub` at `k`: `μ·h_k ≤ Δ_k`, so with `μc ≤ μ` the committed radius is in
L7h's gated range whenever `Δ_k ≤ ν`), L7h at `k` bounds the next violation by
`½·n·m·M·Δ_k²`; together with the smallness of `h_{k+1}` (`hsν`, `hsC` — the analysis-scale
condition `h → 0` supplies past a tail) this gives `μ·h_{k+1} ≤ Δ_k ≤ Δstart(k+1)` through
`hcf`, i.e. T2b's `hstart` at `k+1`, and T2b (`sq1_ladder_floor`) with `hgap` then commits
`Δ_{k+1} ≥ min(Δstart(k+1), γ·Δacc) ≥ μ·h_{k+1}` — `hNoSub` at `k+1` — and
`Δ_{k+1} ≥ min(Δ_k, γ·Δacc)`. No `L5`, no start-radius floor, no monotonicity of `h`.

A conditional schema: L7h, the acceptance window `hAcc` (SQ1-T2's conclusion), `hgap` and the
gated ladder `hL6` are rows about the oracle run, not shipped-solver facts. Tolerance gap
(rule 7): exact arithmetic; the code's radii, `h` and rung tests are floating point. -/
theorem sq1_noSub_step
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc μc ν : ℝ} (hμ : 0 < μ) (hacc : 0 < Δacc) (hμc : μc ≤ μ)
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    {k : ℕ} (hfk : R.kind k = .fStep)
    (hNoSub : μ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k)
    (hL7h : ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
      (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    (hsν : μ * (curM D.toLS (R.seq (k + 1))).θ ≤ ν)
    (hsC : μ * (1 / 2 * n * m * M) * (μ * (curM D.toLS (R.seq (k + 1))).θ) ≤ 1)
    (hcf : R.Δ k ≤ Δstart (k + 1))
    (hgap : μ * (curM D.toLS (R.seq (k + 1))).θ ≤ γ * Δacc)
    (hAcc : ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq (k + 1))).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq (k + 1)) Δ)
    (hL6 : ∃ j, R.Δ (k + 1) = Δstart (k + 1) * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq (k + 1))).θ ≤ Δstart (k + 1) * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq (k + 1))
          (Δstart (k + 1) * γ ^ i)) :
    μ * (curM D.toLS (R.seq (k + 1))).θ ≤ R.Δ (k + 1) ∧
      min (R.Δ k) (γ * Δacc) ≤ R.Δ (k + 1) := by
  have hθ1 : (curM D.toLS (R.seq (k + 1))).θ = (trialM D.toLS (R.seq k) (R.Δ k)).θ := by
    obtain ⟨_, heq⟩ := R.f_coh k hfk
    rw [heq]
    rfl
  have hθk0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
  have hθ10 : (0 : ℝ) ≤ (curM D.toLS (R.seq (k + 1))).θ :=
    (curM D.toLS (R.seq (k + 1))).θ_nonneg
  -- the committed radius at k is in L7h's compatible range (hNoSub at k, μc ≤ μ)
  have hgate : μc * (curM D.toLS (R.seq k)).θ ≤ R.Δ k :=
    le_trans (mul_le_mul_of_nonneg_right hμc hθk0) hNoSub
  have hC : (0 : ℝ) < 1 / 2 * n * m * M := by positivity
  -- the sketch's step, with the quantifier repaired: μ·h_{k+1} ≤ Δ_k
  have hkey : μ * (curM D.toLS (R.seq (k + 1))).θ ≤ R.Δ k :=
    noSub_arith hμ hC (R.Δ_pos k)
      (fun hle => by rw [hθ1]; exact hL7h (R.Δ k) (R.Δ_pos k) hgate hle) hsν hsC
  -- T2b's hstart at k+1 through carry-forward
  have hstart : μ * (curM D.toLS (R.seq (k + 1))).θ ≤ Δstart (k + 1) := le_trans hkey hcf
  have hΔs : 0 < Δstart (k + 1) := lt_of_lt_of_le (R.Δ_pos k) hcf
  obtain ⟨j, hjeq, hleast⟩ := hL6
  have hfloor := sq1_ladder_floor hγ0 hγ1 hΔs hacc hμ.le hθ10 hgap hstart
    (Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq (k + 1))) hAcc hleast
  rw [hjeq]
  exact ⟨le_trans (le_min hstart hgap) hfloor, le_trans (min_le_min hcf le_rfl) hfloor⟩

/-- **P-1, the corollary: `hNoSub` ONCE ⇒ `hNoSub` on the tail and the committed-radius floor,
with NO Δ° reset** (2026-12-14, reviewed 2026-12-14). On an all-f tail from `K₁` with `ε ≤ χ_k`, under
the L7h row (gated at `μc ≤ μ`, ceiling `ν`, on the tail where its ε-gate is open), the
analysis-scale smallness of `h` on the tail (`hsmall` — supplied by `h → 0` past an index that
depends on `μ`, `n·m·M` and `ν`), carry-forward `hcf`, and T2b's rows (`hgap`, the acceptance
window `hAcc`, the gated ladder `hL6`), a SINGLE compatible commit `μ·h_{K₁} ≤ Δ_{K₁}`
propagates: every later major is compatible and commits at least `min(Δ_{K₁}, γ·Δacc)`.
Compare SQ1-T6 (`sq1_carry_forward_floor`), which assumes `hNoSub` at EVERY tail major.

A conditional schema (rows about the oracle run). The index `K₁` must be past the analysis
tail; the solver cannot check that (`μ`, `Δacc`, `ν`, `n·m·M` are analysis constants). Tolerance
gap (rule 7): exact arithmetic throughout. -/
theorem sq1_noSub_propagates
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc μc ν : ℝ} (hμ : 0 < μ) (hacc : 0 < Δacc) (hμc : μc ≤ μ)
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    {K₁ : ℕ} (hf : ∀ k, K₁ ≤ k → R.kind k = .fStep)
    {ε : ℝ} (hχ : ∀ k, K₁ ≤ k → ε ≤ D.crit (R.seq k).x)
    (hL7h : ∀ k, K₁ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
        (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    (hsmall : ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ ν ∧
      μ * (1 / 2 * n * m * M) * (μ * (curM D.toLS (R.seq k)).θ) ≤ 1)
    (hcf : ∀ k, K₁ ≤ k → R.Δ k ≤ Δstart (k + 1))
    (hgap : ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ γ * Δacc)
    (hAcc : ∀ k, K₁ ≤ k → ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ)
    (hL6 : ∀ k, K₁ ≤ k → ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    (hNoSub₁ : μ * (curM D.toLS (R.seq K₁)).θ ≤ R.Δ K₁) :
    ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k ∧
      min (R.Δ K₁) (γ * Δacc) ≤ R.Δ k := by
  intro k hk
  induction k, hk using Nat.le_induction with
  | base => exact ⟨hNoSub₁, min_le_left _ _⟩
  | succ q hq ih =>
    have hq1 : K₁ ≤ q + 1 := Nat.le_succ_of_le hq
    obtain ⟨hs1, hs2⟩ := hsmall (q + 1) hq1
    have hstep := sq1_noSub_step P D R hγ0 hγ1 hμ hacc hμc hn hm hM (hf q hq) ih.1
      (hL7h q hq (hχ q hq)) hs1 hs2 (hcf q hq) (hgap (q + 1) hq1) (hAcc (q + 1) hq1)
      (hL6 (q + 1) hq1)
    refine ⟨hstep.1, le_trans ?_ hstep.2⟩
    exact le_min ih.2 (min_le_right _ _)

/-- **P-1, the f-branch contradiction with `hNoSub` ONCE** (SQ1-T6c's shape, 2026-12-14,
reviewed 2026-12-14): `sq1_noSub_propagates`'s floor discharges `sq1_fTail_false`'s committed-radius
floor at `Δ⋆ = min(Δ_{K₁}, γ·Δacc) > 0`. The certificate is taken in T6c's form
(`Certified (Sq1Cert c₁ κH)` on accepted f-steps) so that the comparison with T6c is exact:
the ONLY change is `hNoSub` everywhere ↦ `hNoSub` at `K₁` + L7h + `hsmall`. (Remark, not used:
the propagated `hNoSub` opens the L3 compatibility gate at EVERY committed tail radius, so a
gated certificate at committed radii would serve as well.) A conditional schema; tolerance gap
(rule 7) as above. -/
theorem sq1_noSub_once_fTail_false
    (P : FunnelParams) (D : CritData X) {η : ℝ} (hη : 0 < η)
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {c₁ κH : ℝ} (hc : 0 < c₁) (hκ : 0 ≤ κH)
    (hcert : R.Certified (Sq1Cert c₁ κH))
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc μc ν : ℝ} (hμ : 0 < μ) (hacc : 0 < Δacc) (hμc : μc ≤ μ)
    {n m M : ℝ} (hn : 0 < n) (hm : 0 < m) (hM : 0 < M)
    {K₁ : ℕ} (hf : ∀ k, K₁ ≤ k → R.kind k = .fStep)
    {ε : ℝ} (hε : 0 < ε) (hχ : ∀ k, K₁ ≤ k → ε ≤ D.crit (R.seq k).x)
    (hL7h : ∀ k, K₁ ≤ k → ε ≤ D.crit (R.seq k).x →
      ∀ Δ, 0 < Δ → μc * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ ν →
        (trialM D.toLS (R.seq k) Δ).θ ≤ 1 / 2 * n * m * M * Δ ^ 2)
    (hsmall : ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ ν ∧
      μ * (1 / 2 * n * m * M) * (μ * (curM D.toLS (R.seq k)).θ) ≤ 1)
    (hcf : ∀ k, K₁ ≤ k → R.Δ k ≤ Δstart (k + 1))
    (hgap : ∀ k, K₁ ≤ k → μ * (curM D.toLS (R.seq k)).θ ≤ γ * Δacc)
    (hAcc : ∀ k, K₁ ≤ k → ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ)
    (hL6 : ∀ k, K₁ ≤ k → ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i))
    (hNoSub₁ : μ * (curM D.toLS (R.seq K₁)).θ ≤ R.Δ K₁)
    {L : ℝ} (hbdd : ∀ k, L ≤ (curM D.toLS (R.seq k)).φ) : False := by
  have hfl := sq1_noSub_propagates P D R hγ0 hγ1 hμ hacc hμc hn hm hM hf hχ hL7h hsmall hcf
    hgap hAcc hL6 hNoSub₁
  exact sq1_fTail_false R hη hc hκ hcert hf hε hχ
    (Δstar := min (R.Δ K₁) (γ * Δacc)) (lt_min (R.Δ_pos K₁) (mul_pos hγ0 hacc))
    (fun k hk => (hfl k hk).2) hbdd

/-- **P-1, what discharges "hNoSub once" from the code side** (2026-12-14, reviewed 2026-12-14): a start
radius at least `Δfl > 0` at ONE major `k` at which the violation is small at the analysis scale
(`μ·h_k ≤ min(Δfl, γ·Δacc)`), with T2's acceptance window and the gated ladder at `k`, commits a
compatible radius there: `μ·h_k ≤ Δ_k`, and `Δ_k ≥ min(Δfl, γ·Δacc)`. Instances: the shipped
floor `Δfl = trust_region_min` holds at EVERY major's start (module header), and the shipped
restoration restart `Δfl = max(trust_region_min, 0.1·Δ_base)` holds at the first major after a
resume (`sqp_solver.cpp:8484`). Either one discharges `hNoSub` at `k` only when `k` is past the
analysis tail and `h_k ≤ min(Δfl, γ·Δacc)/μ` — neither of which the solver can check. A
conditional schema; tolerance gap (rule 7): exact arithmetic, and the code's floor test is the
floating-point `delta * 0.5 < trust_region_min`. Scale (rule 7): `Δ` is in engine
(column-scaled) units; at the default `trust_region_min = 1e-10` the first instance needs
`h_k ≤ 1e-10/μ`, far below the default `common.feasibility_tol = 1e-6`, a regime a finite solve
reaches, if at all, long after its convergence test counts the point feasible. -/
theorem sq1_noSub_of_start_floor
    (P : FunnelParams) (D : CritData X) {η : ℝ}
    (R : CriticalityRun (P.strategy P.klvUpdate) η D)
    {γ : ℝ} (hγ0 : 0 < γ) (hγ1 : γ < 1) {Δstart : ℕ → ℝ}
    {μ Δacc Δfl : ℝ} (hμ : 0 ≤ μ) (hacc : 0 < Δacc) (hΔfl : 0 < Δfl)
    {k : ℕ} (hfl : Δfl ≤ Δstart k)
    (hsm : μ * (curM D.toLS (R.seq k)).θ ≤ min Δfl (γ * Δacc))
    (hAcc : ∀ Δ, 0 < Δ → μ * (curM D.toLS (R.seq k)).θ ≤ Δ → Δ ≤ Δacc →
      Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) Δ)
    (hL6 : ∃ j, R.Δ k = Δstart k * γ ^ j ∧
      ∀ i < j, μ * (curM D.toLS (R.seq k)).θ ≤ Δstart k * γ ^ i →
        ¬ Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k) (Δstart k * γ ^ i)) :
    μ * (curM D.toLS (R.seq k)).θ ≤ R.Δ k ∧ min Δfl (γ * Δacc) ≤ R.Δ k := by
  have hθ0 : (0 : ℝ) ≤ (curM D.toLS (R.seq k)).θ := (curM D.toLS (R.seq k)).θ_nonneg
  have hΔs : 0 < Δstart k := lt_of_lt_of_le hΔfl hfl
  have hstart : μ * (curM D.toLS (R.seq k)).θ ≤ Δstart k :=
    le_trans hsm (le_trans (min_le_left _ _) hfl)
  have hgap : μ * (curM D.toLS (R.seq k)).θ ≤ γ * Δacc := le_trans hsm (min_le_right _ _)
  obtain ⟨j, hjeq, hleast⟩ := hL6
  have hfloor := sq1_ladder_floor hγ0 hγ1 hΔs hacc hμ hθ0 hgap hstart
    (Acceptable (P.strategy P.klvUpdate) η D.toLS (R.seq k)) hAcc hleast
  rw [hjeq]
  have hmin : min Δfl (γ * Δacc) ≤ min (Δstart k) (γ * Δacc) := min_le_min hfl le_rfl
  exact ⟨le_trans hsm (le_trans hmin hfloor), le_trans hmin hfloor⟩

/-! ## P-1 refutation side: `hNoSub` at an EARLY index does NOT propagate

The quantifier in `sq1_noSub_propagates` is load-bearing: `hsmall` must hold from the index
`K₁` at which `hNoSub` is assumed. The model below is in the P-1 regime — every major an
accepted f-step, `χ ≡ 1`, `pred(x, Δ) = ½·χ·min(χ, Δ) > 0`, a RADIUS-DEPENDENT trial, `φ`
bounded below, `h → 0`, `FunnelInit` — and satisfies every row of `sq1_noSub_propagates` from
`K₁ = 0` (`hcf` with equality, `hgap`, the uniform window `hAcc`, the gated ladder `hL6`, the
gated L7h with ceiling `ν = 4`, the ungated certificate in T6c's form) and `hNoSub` at major 0,
EXCEPT `hsmall` at majors 1 and 2 (`h_1 = 3`: `μ·C·(μ·h_1) = 3 > 1`). `hsmall` then holds
from major 3 on, yet `hNoSub` fails at EVERY major `k ≥ 1` and the committed radii vanish:
once the radius has fallen below the compatibility scale, `h → 0` does not bring it back. -/

/-- The early-index countermodel's violations: `h_0 = 2`, then `h_{k+1} = 3·2^{-k}`. -/
noncomputable def p1hv : ℕ → ℝ
  | 0 => 2
  | k + 1 => 3 * (1/2 : ℝ) ^ k

theorem p1hv_nonneg (k : ℕ) : 0 ≤ p1hv k := by
  cases k with
  | zero => show (0:ℝ) ≤ 2; norm_num
  | succ k => show (0:ℝ) ≤ 3 * (1/2 : ℝ) ^ k; positivity

/-- Committed radii `Δ_k = 2·4^{-k}`. -/
noncomputable def p1Δ (k : ℕ) : ℝ := 2 * (1/4 : ℝ) ^ k

/-- Start radii: `Δstart_0 = 2`, then carry-forward with equality, `Δstart_{k+1} = Δ_k`. -/
noncomputable def p1Δs : ℕ → ℝ
  | 0 => 2
  | k + 1 => p1Δ k

/-- Objective values `φ_k = 1 + 4^{-k}` (bounded below by 1). -/
noncomputable def p1φ (k : ℕ) : ℝ := 1 + (1/4 : ℝ) ^ k

/-- State space `Option ℕ`: `some k` is the run's `k`-th iterate; `none` is a feasible point
with `φ = 0`, reached by every COMPATIBLE trial from majors `k ≥ 1`. -/
noncomputable def p1meas : Option ℕ → Meas
  | none => ⟨0, 0, le_rfl⟩
  | some k => ⟨p1hv k, p1φ k, p1hv_nonneg k⟩

/-- The radius-dependent trial: from major 0 every radius goes to `some 1` (`h` rises from 2 to
3, which L7h's `C·Δ² = Δ²` allows at every compatible `Δ ≥ 2`); from major `k + 1` a COMPATIBLE
radius (`h_{k+1} ≤ Δ`) reaches the feasible point, a sub-compatible one goes to `some (k + 2)`. -/
noncomputable def p1trial : Option ℕ → ℝ → Option ℕ
  | none, _ => none
  | some 0, _ => some 1
  | some (k + 1), Δ => if p1hv (k + 1) ≤ Δ then none else some (k + 2)

/-- The countermodel's oracle: `pred(x, Δ) = ½·min(1, Δ)` (= `½·χ·min(χ, Δ)` at `χ ≡ 1`). -/
noncomputable def p1D : CritData (Option ℕ) where
  meas := p1meas
  trial := p1trial
  pred _ Δ := 1/2 * min 1 Δ
  crit _ := 1
  crit_nonneg _ := zero_le_one

/-- Funnel constants: `τ̄ = 1`, `κ̄ = 2`, `β = κ = 1/2`, `δ = 1/36` (so the width is
`max(1, 2·h_0) = 4`). -/
noncomputable def p1P : FunnelParams where
  τbar := 1
  κbar := 2
  β := 1/2
  κ := 1/2
  δ := 1/36
  hτbar := one_pos
  hκbar := one_lt_two
  hβ0 := by norm_num
  hβ1 := by norm_num
  hκ0 := by norm_num
  hκ1 := by norm_num
  hδ := by norm_num

theorem p1_quarter (k : ℕ) : (1/4 : ℝ) ^ k = ((1/2 : ℝ) ^ k) ^ 2 := by
  rw [← pow_mul, mul_comm, pow_mul]
  norm_num

theorem p1_half_le (k : ℕ) : (0 : ℝ) < (1/2 : ℝ) ^ k ∧ (1/2 : ℝ) ^ k ≤ 1 :=
  ⟨pow_pos (by norm_num) k, pow_le_one₀ (by norm_num) (by norm_num)⟩

/-- The width the run carries (`FunnelInit` at `h_0 = 2`). -/
theorem p1_width : p1P.initWidth (p1hv 0) = 4 := by
  show max (1:ℝ) (2 * 2) = 4
  norm_num

/-- An f-type acceptance in the countermodel from the three code-form inequalities. -/
theorem p1_fstep {x : Option ℕ} {Δ : ℝ}
    (hmem : (p1meas (p1trial x Δ)).θ ≤ 4)
    (hsw : 1/36 * (p1meas x).θ ^ 2 ≤ 1/2 * min 1 Δ)
    (harm : 1/2 * (1/2 * min 1 Δ) ≤ (p1meas x).φ - (p1meas (p1trial x Δ)).φ) :
    FStep (p1P.strategy p1P.klvUpdate) (1/2) p1D.toLS (⟨x, 4⟩ : St (Option ℕ) ℝ) Δ :=
  (SqpQuadratic.fStep_iff_code p1P p1P.klvUpdate (1/2) p1D.toPredData ⟨x, 4⟩ Δ).mpr
    ⟨hmem, hsw, harm⟩

/-- Every committed step of the countermodel is an f-type acceptance. -/
theorem p1_fstep_run (k : ℕ) :
    FStep (p1P.strategy p1P.klvUpdate) (1/2) p1D.toLS
      (⟨some k, 4⟩ : St (Option ℕ) ℝ) (p1Δ k) := by
  rcases k with _ | k
  · refine p1_fstep ?_ ?_ ?_
    · show 3 * (1/2 : ℝ) ^ 0 ≤ 4; norm_num
    · show 1/36 * (2:ℝ) ^ 2 ≤ 1/2 * min 1 (2 * (1/4 : ℝ) ^ 0); norm_num
    · show 1/2 * (1/2 * min 1 (2 * (1/4 : ℝ) ^ 0)) ≤ (1 + (1/4 : ℝ) ^ 0) - (1 + (1/4 : ℝ) ^ 1)
      norm_num
  · obtain ⟨ha0, ha1⟩ := p1_half_le k
    have hq : (1/4 : ℝ) ^ (k + 1) = ((1/2 : ℝ) ^ k) ^ 2 / 4 := by
      rw [pow_succ, p1_quarter]; ring
    have hq2 : (1/4 : ℝ) ^ (k + 2) = ((1/2 : ℝ) ^ k) ^ 2 / 16 := by
      rw [pow_succ, pow_succ, p1_quarter]; ring
    have hsub : ¬ (p1hv (k + 1) ≤ p1Δ (k + 1)) := by
      show ¬ (3 * (1/2 : ℝ) ^ k ≤ 2 * (1/4 : ℝ) ^ (k + 1))
      rw [hq]
      intro h
      nlinarith
    have htr : p1trial (some (k + 1)) (p1Δ (k + 1)) = some (k + 2) := by
      show (if p1hv (k + 1) ≤ p1Δ (k + 1) then none else some (k + 2)) = some (k + 2)
      simp only [hsub, ↓reduceIte]
    have hmin : min 1 (p1Δ (k + 1)) = ((1/2 : ℝ) ^ k) ^ 2 / 2 := by
      show min 1 (2 * (1/4 : ℝ) ^ (k + 1)) = ((1/2 : ℝ) ^ k) ^ 2 / 2
      rw [hq, min_eq_right (by nlinarith)]
      ring
    refine p1_fstep ?_ ?_ ?_
    · rw [htr]
      show 3 * (1/2 : ℝ) ^ (k + 1) ≤ 4
      rw [pow_succ]; nlinarith
    · rw [hmin]
      show 1/36 * (3 * (1/2 : ℝ) ^ k) ^ 2 ≤ 1/2 * (((1/2 : ℝ) ^ k) ^ 2 / 2)
      nlinarith
    · rw [hmin, htr]
      show 1/2 * (1/2 * (((1/2 : ℝ) ^ k) ^ 2 / 2)) ≤
        (1 + (1/4 : ℝ) ^ (k + 1)) - (1 + (1/4 : ℝ) ^ (k + 1 + 1))
      rw [hq, hq2]
      nlinarith [sq_nonneg ((1/2 : ℝ) ^ k)]

/-- The countermodel's run: `x_k = some k`, constant width 4, every major an accepted f-step
at `Δ_k = 2·4^{-k}`. -/
noncomputable def p1Run : CriticalityRun (p1P.strategy p1P.klvUpdate) (1/2 : ℝ) p1D where
  seq k := ⟨some k, 4⟩
  kind _ := .fStep
  Δ := p1Δ
  Δ_pos k := by unfold p1Δ; positivity
  f_coh k _ := by
    refine ⟨p1_fstep_run k, ?_⟩
    rcases k with _ | k
    · rfl
    · have hsub : ¬ (p1hv (k + 1) ≤ p1Δ (k + 1)) := by
        obtain ⟨ha0, ha1⟩ := p1_half_le k
        show ¬ (3 * (1/2 : ℝ) ^ k ≤ 2 * (1/4 : ℝ) ^ (k + 1))
        rw [pow_succ, p1_quarter]
        intro h
        nlinarith
      show (⟨some (k + 1 + 1), 4⟩ : St (Option ℕ) ℝ) =
        ⟨(if p1hv (k + 1) ≤ p1Δ (k + 1) then none else some (k + 2)), 4⟩
      simp only [hsub, ↓reduceIte]
  h_coh _ h := nomatch h
  r_coh _ h := nomatch h

/-- **P-1 refutation side (2026-12-14, reviewed 2026-12-14): `hNoSub` at an early index does NOT
propagate, in the f-branch regime.** The run `p1Run` (f-steps only, `χ ≡ 1`,
`pred = ½·χ·min(χ, Δ) > 0`, radius-dependent trial, `φ ≥ 1`, `FunnelInit`) satisfies, from
`K₁ = 0` and at `μ = μc = 1`, `γ = 1/2`, `Δacc = 6`, `ν = 4`, `n = 2`, `m = M = 1`
(`C = ½·n·m·M = 1`): the ungated certificate `Certified (Sq1Cert ½ 0)`, the gated L7h with
ceiling, carry-forward `hcf` (equality), `hgap`, the uniform window `hAcc`, the gated ladder
`hL6`, and `hNoSub` at major 0. `hsmall` holds from major 3 on (NOT at majors 1–2). Yet
`hNoSub` fails at EVERY major `k ≥ 1`, and the committed radii vanish. So
`sq1_noSub_propagates` cannot drop the requirement that `hsmall` hold from the index where
`hNoSub` is assumed: one compatible commit BEFORE the analysis tail (for instance at a
restoration re-entry while `h` is still large) does not keep the radius up.

**Classification: RULE-LEVEL** — a property of the acceptance relation and the run predicate
on toy oracle data (`Option ℕ` states, exact geometric sequences) that no shipped solver
produces; in particular the shipped `trust_region_min` floor exit (`sqp_solver.cpp:11830`,
`:12448-12450`) would turn the vanishing radii into a restoration request, which this model
omits. No option-validation-excluded value is used for the funnel constants.

The "radii vanish" conjunct CANNOT happen in shipped code: the floor intervenes. Reading the
model's radii as engine units at the default `trust_region_min = 1e-10`, the first shrink that
would cross it is at major 18 (the reviewer's count, checked here: `Δ_17 = 2·4^{-17} ≈ 1.16e-10`,
and halving it falls below `1e-10`). The solve then takes one of the outcomes listed in the
module header. The countermodel also fits an UNGATED first-acceptable-rung ladder
(`sq1_noSub_early_index_countermodel_ungated_ladder`): rungs 0–1 at every major `k ≥ 1` fail
Armijo while switching holds. -/
theorem sq1_noSub_early_index_countermodel :
    FunnelInit p1P p1D.toLS (p1Run.seq 0) ∧
    (∀ k, (1 : ℝ) ≤ (curM p1D.toLS (p1Run.seq k)).φ) ∧
    (Tendsto (hSeq p1D.toLS p1Run.seq) atTop (𝓝 0)) ∧
    p1Run.Certified (Sq1Cert (1/2) 0) ∧
    (∀ k, p1Run.kind k = .fStep) ∧
    (∀ k, (1 : ℝ) ≤ p1D.crit (p1Run.seq k).x) ∧
    (∀ k, ∀ Δ, 0 < Δ → 1 * (curM p1D.toLS (p1Run.seq k)).θ ≤ Δ → Δ ≤ 4 →
      (trialM p1D.toLS (p1Run.seq k) Δ).θ ≤ 1 / 2 * 2 * 1 * 1 * Δ ^ 2) ∧
    (∀ k, p1Run.Δ k ≤ p1Δs (k + 1)) ∧
    (∀ k, 1 * (curM p1D.toLS (p1Run.seq k)).θ ≤ 1/2 * 6) ∧
    (∀ k, ∀ Δ, 0 < Δ → 1 * (curM p1D.toLS (p1Run.seq k)).θ ≤ Δ → Δ ≤ 6 →
      Acceptable (p1P.strategy p1P.klvUpdate) (1/2) p1D.toLS (p1Run.seq k) Δ) ∧
    (∀ k, ∃ j, p1Run.Δ k =
        p1Δs k * (1/2 : ℝ) ^ j ∧
      ∀ i < j, 1 * (curM p1D.toLS (p1Run.seq k)).θ ≤
          p1Δs k * (1/2 : ℝ) ^ i →
        ¬ Acceptable (p1P.strategy p1P.klvUpdate) (1/2) p1D.toLS (p1Run.seq k)
          (p1Δs k * (1/2 : ℝ) ^ i)) ∧
    (1 * (curM p1D.toLS (p1Run.seq 0)).θ ≤ p1Run.Δ 0) ∧
    (∀ k, 3 ≤ k → 1 * (curM p1D.toLS (p1Run.seq k)).θ ≤ 4 ∧
      1 * (1 / 2 * 2 * 1 * 1) * (1 * (curM p1D.toLS (p1Run.seq k)).θ) ≤ 1) ∧
    (∀ k, 1 ≤ k → p1Run.Δ k < 1 * (curM p1D.toLS (p1Run.seq k)).θ) ∧
    (∀ ε, 0 < ε → ∃ k, p1Run.Δ k < ε) := by
  -- the run's violations, in closed form
  have hθ : ∀ k, (curM p1D.toLS (p1Run.seq k)).θ = p1hv k := fun k => rfl
  have hφ : ∀ k, (curM p1D.toLS (p1Run.seq k)).φ = p1φ k := fun k => rfl
  have hhv_le : ∀ k, p1hv k ≤ 3 := by
    intro k
    rcases k with _ | k
    · show (2:ℝ) ≤ 3; norm_num
    · show 3 * (1/2 : ℝ) ^ k ≤ 3
      nlinarith [(p1_half_le k).2]
  refine ⟨?_, ?_, ?_, ?_, fun _ => rfl, fun _ => le_rfl, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · -- FunnelInit: the width is max(1, 2·h_0) = 4
    show (4:ℝ) = p1P.initWidth (p1hv 0)
    exact p1_width.symm
  · intro k
    rw [hφ k]
    show (1:ℝ) ≤ 1 + (1/4 : ℝ) ^ k
    have := pow_pos (by norm_num : (0:ℝ) < 1/4) k
    linarith
  · -- h → 0: h_{k+1} = 3·2^{-k}
    have h3 : Tendsto (fun k : ℕ => 3 * (1/2 : ℝ) ^ k) atTop (𝓝 0) := by
      have := (tendsto_pow_atTop_nhds_zero_of_lt_one (by norm_num : (0:ℝ) ≤ 1/2)
        (by norm_num : (1/2 : ℝ) < 1)).const_mul 3
      simpa using this
    have hshift : Tendsto (fun k : ℕ => hSeq p1D.toLS p1Run.seq (k + 1)) atTop (𝓝 0) := by
      refine h3.congr fun k => ?_
      rfl
    exact (Filter.tendsto_add_atTop_iff_nat 1).mp hshift
  · -- the ungated certificate in T6c's form: ½·1·min(1/(1+0), Δ) ≤ ½·min(1, Δ)
    intro k _
    show 1/2 * ((1:ℝ) * min (1 / (1 + 0)) (p1Δ k)) ≤ 1/2 * min 1 (p1Δ k)
    norm_num
  · -- L7h (gated μc = 1, ceiling ν = 4), C = ½·2·1·1 = 1
    intro k Δ hΔ0 hgate _
    rw [hθ k] at hgate
    rcases k with _ | k
    · show p1hv 1 ≤ 1 / 2 * 2 * 1 * 1 * Δ ^ 2
      have h2 : (2:ℝ) ≤ Δ := by simpa [p1hv] using hgate
      show 3 * (1/2 : ℝ) ^ 0 ≤ 1 / 2 * 2 * 1 * 1 * Δ ^ 2
      nlinarith
    · have hc : p1hv (k + 1) ≤ Δ := by simpa using hgate
      show (p1meas (if p1hv (k + 1) ≤ Δ then none else some (k + 2))).θ ≤
        1 / 2 * 2 * 1 * 1 * Δ ^ 2
      simp only [hc, ↓reduceIte]
      show (0:ℝ) ≤ 1 / 2 * 2 * 1 * 1 * Δ ^ 2
      positivity
  · -- hcf with equality
    intro k
    exact le_rfl
  · -- hgap: h_k ≤ 3 = γ·Δacc
    intro k
    rw [hθ k]
    linarith [hhv_le k]
  · -- hAcc: every compatible radius up to Δacc = 6 is an f-type acceptance
    intro k Δ hΔ0 hgate _
    rw [hθ k] at hgate
    left
    rcases k with _ | k
    · have h2 : (2:ℝ) ≤ Δ := by simpa [p1hv] using hgate
      have hm : min 1 Δ = 1 := min_eq_left (by linarith)
      refine p1_fstep ?_ ?_ ?_
      · show 3 * (1/2 : ℝ) ^ 0 ≤ 4; norm_num
      · rw [hm]; show 1/36 * (2:ℝ) ^ 2 ≤ 1/2 * 1; norm_num
      · rw [hm]
        show 1/2 * (1/2 * 1) ≤ (1 + (1/4 : ℝ) ^ 0) - (1 + (1/4 : ℝ) ^ 1)
        norm_num
    · have hc : p1hv (k + 1) ≤ Δ := by simpa using hgate
      have htr : p1trial (some (k + 1)) Δ = none := by
        show (if p1hv (k + 1) ≤ Δ then none else some (k + 2)) = none
        simp only [hc, ↓reduceIte]
      obtain ⟨ha0, ha1⟩ := p1_half_le k
      have hc' : 3 * (1/2 : ℝ) ^ k ≤ Δ := hc
      refine p1_fstep ?_ ?_ ?_
      · rw [htr]; show (0:ℝ) ≤ 4; norm_num
      · show 1/36 * (3 * (1/2 : ℝ) ^ k) ^ 2 ≤ 1/2 * min 1 Δ
        rcases le_total 1 Δ with h1 | h1
        · rw [min_eq_left h1]; nlinarith
        · rw [min_eq_right h1]; nlinarith
      · rw [htr]
        show 1/2 * (1/2 * min 1 Δ) ≤ (1 + (1/4 : ℝ) ^ (k + 1)) - 0
        have hq := pow_pos (by norm_num : (0:ℝ) < 1/4) (k + 1)
        have hm := min_le_left (1:ℝ) Δ
        nlinarith
  · -- gated hL6: j = 0 at major 0; j = 2 at majors k+1, both earlier rungs sub-compatible
    intro k
    rcases k with _ | k
    · refine ⟨0, ?_, fun i hi => absurd hi (Nat.not_lt_zero i)⟩
      show 2 * (1/4 : ℝ) ^ 0 = 2 * (1/2 : ℝ) ^ 0
      norm_num
    · refine ⟨2, ?_, ?_⟩
      · show 2 * (1/4 : ℝ) ^ (k + 1) = 2 * (1/4 : ℝ) ^ k * (1/2 : ℝ) ^ 2
        rw [pow_succ]
        ring
      · intro i hi hgi
        exfalso
        rw [hθ (k + 1)] at hgi
        have hgi' : 3 * (1/2 : ℝ) ^ k ≤ 2 * (1/4 : ℝ) ^ k * (1/2 : ℝ) ^ i := by
          have e : p1hv (k + 1) = 3 * (1/2 : ℝ) ^ k := rfl
          have e2 : p1Δs (k + 1) = 2 * (1/4 : ℝ) ^ k := rfl
          rw [e, e2, one_mul] at hgi
          exact hgi
        obtain ⟨ha0, ha1⟩ := p1_half_le k
        have hi1 : (1/2 : ℝ) ^ i ≤ 1 := pow_le_one₀ (by norm_num) (by norm_num)
        rw [p1_quarter] at hgi'
        have hsq : ((1/2 : ℝ) ^ k) ^ 2 ≤ (1/2 : ℝ) ^ k := by nlinarith
        have h2 : 2 * ((1/2 : ℝ) ^ k) ^ 2 * (1/2 : ℝ) ^ i ≤ 2 * (1/2 : ℝ) ^ k := by
          have := mul_le_mul hsq hi1 (by positivity) ha0.le
          nlinarith
        linarith
  · -- hNoSub at major 0: 1·2 ≤ 2
    show 1 * (2:ℝ) ≤ 2 * (1/4 : ℝ) ^ 0
    norm_num
  · -- hsmall from major 3 on: h_k ≤ 3/4
    intro k hk
    rw [hθ k]
    obtain ⟨j, rfl⟩ : ∃ j, k = j + 3 := ⟨k - 3, by omega⟩
    have hle : (1/2 : ℝ) ^ (j + 2) ≤ 1/4 := by
      rw [pow_add]
      have := (p1_half_le j).2
      nlinarith [(p1_half_le j).1]
    have hv : p1hv (j + 3) = 3 * (1/2 : ℝ) ^ (j + 2) := rfl
    rw [hv]
    constructor <;> nlinarith [(p1_half_le (j + 2)).1]
  · -- ¬hNoSub at every major k ≥ 1: Δ_{k} = (1/2)·((1/2)^{k-1})² < 3·(1/2)^{k-1}
    intro k hk
    obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
    rw [hθ (j + 1)]
    show 2 * (1/4 : ℝ) ^ (j + 1) < 1 * (3 * (1/2 : ℝ) ^ j)
    obtain ⟨ha0, ha1⟩ := p1_half_le j
    rw [pow_succ, p1_quarter]
    nlinarith
  · -- the committed radii vanish
    intro ε hε
    obtain ⟨n, hn⟩ := exists_pow_lt_of_lt_one (by positivity : (0:ℝ) < ε / 2)
      (by norm_num : (1/4 : ℝ) < 1)
    refine ⟨n, ?_⟩
    show 2 * (1/4 : ℝ) ^ n < ε
    linarith

/-- The countermodel's skipped rungs at major `k + 1` (radii `2·4^{-k}` and `4^{-k}`) are
rejected OUTRIGHT, compatible or not: Armijo fails (`¼·min(1, r) ≥ ¼·4^{-k} > 3/16·4^{-k}`,
the realized decrease) and switching holds, so neither acceptance type applies. -/
theorem p1_rung_rejected (k : ℕ) {i : ℕ} (hi : i < 2) :
    ¬ Acceptable (p1P.strategy p1P.klvUpdate) (1/2) p1D.toLS (p1Run.seq (k + 1))
      (p1Δs (k + 1) * (1/2 : ℝ) ^ i) := by
  have hq0 : 0 < (1/4 : ℝ) ^ k := by positivity
  have hq1 : (1/4 : ℝ) ^ k ≤ 1 := pow_le_one₀ (by norm_num) (by norm_num)
  have hr : p1Δs (k + 1) * (1/2 : ℝ) ^ i = 2 * (1/4 : ℝ) ^ k * (1/2 : ℝ) ^ i := rfl
  have hrq : (1/4 : ℝ) ^ k ≤ p1Δs (k + 1) * (1/2 : ℝ) ^ i ∧
      p1Δs (k + 1) * (1/2 : ℝ) ^ i ≤ 2 * (1/4 : ℝ) ^ k := by
    rw [hr]
    interval_cases i <;> simp only [pow_zero, pow_one] <;> constructor <;> linarith
  have hmin : (1/4 : ℝ) ^ k ≤ min 1 (p1Δs (k + 1) * (1/2 : ℝ) ^ i) := le_min hq1 hrq.1
  obtain ⟨ha0, ha1⟩ := p1_half_le k
  have hqa : (1/4 : ℝ) ^ k ≤ (1/2 : ℝ) ^ k := by rw [p1_quarter]; nlinarith
  have hsub : ¬ (p1hv (k + 1) ≤ p1Δs (k + 1) * (1/2 : ℝ) ^ i) := by
    show ¬ (3 * (1/2 : ℝ) ^ k ≤ p1Δs (k + 1) * (1/2 : ℝ) ^ i)
    intro h
    linarith [hrq.2]
  have htr : p1trial (some (k + 1)) (p1Δs (k + 1) * (1/2 : ℝ) ^ i) = some (k + 2) := by
    show (if p1hv (k + 1) ≤ p1Δs (k + 1) * (1/2 : ℝ) ^ i then none else some (k + 2)) =
      some (k + 2)
    simp only [hsub, ↓reduceIte]
  rintro (hF | hH)
  · have harm := ((SqpQuadratic.fStep_iff_code p1P p1P.klvUpdate (1/2) p1D.toPredData _ _).mp
      hF).2.2
    have h1 : 1/2 * (1/2 * min 1 (p1Δs (k + 1) * (1/2 : ℝ) ^ i)) ≤
        p1φ (k + 1) - (p1meas (p1trial (some (k + 1)) (p1Δs (k + 1) * (1/2 : ℝ) ^ i))).φ :=
      harm
    rw [htr] at h1
    have h2 : p1φ (k + 1) - (p1meas (some (k + 2))).φ = 3/16 * (1/4 : ℝ) ^ k := by
      show (1 + (1/4 : ℝ) ^ (k + 1)) - (1 + (1/4 : ℝ) ^ (k + 2)) = 3/16 * (1/4 : ℝ) ^ k
      rw [pow_succ, pow_succ, pow_succ]
      ring
    linarith
  · have hsw := ((SqpQuadratic.hStep_iff_code p1P p1P.klvUpdate p1D.toPredData _ _).mp hH).2.1
    apply hsw
    show 1/36 * (3 * (1/2 : ℝ) ^ k) ^ 2 ≤ 1/2 * min 1 (p1Δs (k + 1) * (1/2 : ℝ) ^ i)
    have h9 : (3 * (1/2 : ℝ) ^ k) ^ 2 = 9 * (1/4 : ℝ) ^ k := by rw [p1_quarter]; ring
    rw [h9]
    linarith

/-- **The countermodel also fits an UNGATED first-acceptable-rung ladder** (R6, 2026-12-14,
reviewed 2026-12-14): at every major the committed radius is `Δstart·(1/2)^j` with EVERY earlier rung
rejected, with no compatibility gate on the rejection (major 0 commits its start rung; at major
`k + 1` rungs 0–1 fail Armijo while switching holds, `p1_rung_rejected`). So the gated `hL6`
used in `sq1_noSub_early_index_countermodel` is not what lets the radii fall. Same
classification (RULE-LEVEL) and caveats as that theorem. -/
theorem sq1_noSub_early_index_countermodel_ungated_ladder :
    ∀ k, ∃ j, p1Run.Δ k = p1Δs k * (1/2 : ℝ) ^ j ∧
      ∀ i < j, ¬ Acceptable (p1P.strategy p1P.klvUpdate) (1/2) p1D.toLS (p1Run.seq k)
        (p1Δs k * (1/2 : ℝ) ^ i) := by
  intro k
  rcases k with _ | k
  · refine ⟨0, ?_, fun i hi => absurd hi (Nat.not_lt_zero i)⟩
    show 2 * (1/4 : ℝ) ^ 0 = 2 * (1/2 : ℝ) ^ 0
    norm_num
  · refine ⟨2, ?_, fun i hi => p1_rung_rejected k hi⟩
    show 2 * (1/4 : ℝ) ^ (k + 1) = 2 * (1/4 : ℝ) ^ k * (1/2 : ℝ) ^ 2
    rw [pow_succ]
    ring

/-! ## P-1 consistency side (R6): every hypothesis of `sq1_noSub_propagates` at once

PROCESS rule 5 for P-1's corollary. The countermodel above violates `hsmall`, so it is not a
consistency model of `sq1_noSub_propagates`. The witness below satisfies all of its rows
TOGETHER, `hsmall` included, with `h_k > 0` at every major, one genuine backtrack per major and
a strict carry-forward. It is an all-f run with `χ ≡ 1` and `φ` UNBOUNDED BELOW. A consistent
model of the theorem's regime (`χ ≥ ε` on an all-f tail, with the propagated floor) must have
this shape once it also carries the certificate: with `φ` bounded below,
`sq1_noSub_once_fTail_false` would derive `False`. -/

/-- The witness's violations: `y_k = 2^{-2^{k+1}}` (`y₀ = 1/4`, `y_{k+1} = y_k²`). -/
noncomputable def nsy (k : ℕ) : ℝ := (1/2 : ℝ) ^ (2 ^ (k + 1))

theorem nsy_succ (k : ℕ) : nsy (k + 1) = nsy k ^ 2 := by
  unfold nsy
  rw [← pow_mul, pow_succ 2 (k + 1)]

theorem nsy_pos (k : ℕ) : 0 < nsy k := by unfold nsy; positivity

theorem nsy_le (k : ℕ) : nsy k ≤ 1/4 := by
  unfold nsy
  have h2 : 2 ≤ 2 ^ (k + 1) := by
    have := Nat.one_lt_two_pow (Nat.succ_ne_zero k)
    omega
  calc (1/2 : ℝ) ^ (2 ^ (k + 1)) ≤ (1/2 : ℝ) ^ 2 :=
        pow_le_pow_of_le_one (by norm_num) (by norm_num) h2
    _ = 1/4 := by norm_num

/-- The witness's objective values: `z_k = −k/2`, unbounded below. -/
noncomputable def nsz (k : ℕ) : ℝ := -((k : ℝ) / 2)

/-- The witness's oracle on `ℝ × ℝ`: `θ = |y|`, `φ = z`, `χ ≡ 1`, `pred = ½·min(1, Δ)`
(`= ½·χ·min(χ, Δ)`), and the radius-dependent trial
`(y, z) ↦ (y², z − min(1, Δ) + 2·max(2Δ − 1, 0))`: the bump above `Δ = 1/2` makes the start
rung `Δ = 1` fail Armijo. -/
noncomputable def nsD : CritData (ℝ × ℝ) where
  meas x := ⟨|x.1|, x.2, abs_nonneg _⟩
  trial x Δ := (x.1 ^ 2, x.2 - min 1 Δ + 2 * max (2 * Δ - 1) 0)
  pred _ Δ := 1/2 * min 1 Δ
  crit _ := 1
  crit_nonneg _ := zero_le_one

/-- The witness's start radii: `Δstart ≡ 1`, twice the committed `1/2` (the code's growth
factor). -/
noncomputable def nsΔs : ℕ → ℝ := fun _ => 1

theorem ns_trial_half (k : ℕ) :
    nsD.trial (nsy k, nsz k) (1/2) = (nsy (k + 1), nsz (k + 1)) := by
  show (nsy k ^ 2, nsz k - min 1 (1/2) + 2 * max (2 * (1/2) - 1) 0) = (nsy (k + 1), nsz (k + 1))
  rw [nsy_succ, min_eq_right (by norm_num : (1/2 : ℝ) ≤ 1),
    show (2:ℝ) * (1/2) - 1 = 0 by norm_num, max_self]
  congr 1
  unfold nsz
  push_cast
  ring

/-- Every compatible radius up to `1/2` is an f-type acceptance at every major. -/
theorem ns_fstep (k : ℕ) {Δ : ℝ} (hg : nsy k ≤ Δ) (hΔ : Δ ≤ 1/2) :
    FStep (p1P.strategy p1P.klvUpdate) (1/2) nsD.toLS
      (⟨(nsy k, nsz k), 1⟩ : St (ℝ × ℝ) ℝ) Δ := by
  have hy := nsy_pos k
  have hyl := nsy_le k
  have hm : min 1 Δ = Δ := min_eq_right (by linarith)
  have hb : max (2 * Δ - 1) 0 = 0 := max_eq_right (by linarith)
  refine (SqpQuadratic.fStep_iff_code p1P p1P.klvUpdate (1/2) nsD.toPredData _ _).mpr
    ⟨?_, ?_, ?_⟩
  · show |nsy k ^ 2| ≤ 1
    rw [abs_of_nonneg (sq_nonneg _)]
    nlinarith
  · show 1/36 * |nsy k| ^ 2 ≤ 1/2 * min 1 Δ
    rw [abs_of_pos hy, hm]
    nlinarith
  · show 1/2 * (1/2 * min 1 Δ) ≤ nsz k - (nsz k - min 1 Δ + 2 * max (2 * Δ - 1) 0)
    rw [hm, hb]
    linarith

/-- The start rung `Δ = 1` is rejected at every major: Armijo fails (the bump makes the
realized decrease `−1`), and switching holds, so it is not an h-step either. -/
theorem ns_rung0_rejected (k : ℕ) :
    ¬ Acceptable (p1P.strategy p1P.klvUpdate) (1/2) nsD.toLS
      (⟨(nsy k, nsz k), 1⟩ : St (ℝ × ℝ) ℝ) 1 := by
  have hy := nsy_pos k
  have hyl := nsy_le k
  rintro (hF | hH)
  · have harm := ((SqpQuadratic.fStep_iff_code p1P p1P.klvUpdate (1/2) nsD.toPredData _ _).mp
      hF).2.2
    have h1 : 1/2 * (1/2 * min 1 (1:ℝ)) ≤
        nsz k - (nsz k - min 1 1 + 2 * max (2 * 1 - 1) 0) := harm
    rw [min_self, max_eq_left (by norm_num : (0:ℝ) ≤ 2 * 1 - 1)] at h1
    linarith
  · have hsw := ((SqpQuadratic.hStep_iff_code p1P p1P.klvUpdate nsD.toPredData _ _).mp hH).2.1
    apply hsw
    show 1/36 * |nsy k| ^ 2 ≤ 1/2 * min 1 (1:ℝ)
    rw [abs_of_pos hy, min_self]
    nlinarith

/-- The witness's run: `x_k = (y_k, z_k)`, width `τ ≡ 1` (`FunnelInit`'s `max(1, 2·y₀)`), every
major an accepted f-step committed at `Δ = 1/2` after rejecting `Δstart = 1`. -/
noncomputable def nsRun : CriticalityRun (p1P.strategy p1P.klvUpdate) (1/2 : ℝ) nsD where
  seq k := ⟨(nsy k, nsz k), 1⟩
  kind _ := .fStep
  Δ _ := 1/2
  Δ_pos _ := by norm_num
  f_coh k _ := by
    refine ⟨ns_fstep k (by linarith [nsy_le k]) le_rfl, ?_⟩
    show (⟨(nsy (k + 1), nsz (k + 1)), 1⟩ : St (ℝ × ℝ) ℝ) =
      ⟨nsD.trial (nsy k, nsz k) (1/2), 1⟩
    rw [ns_trial_half]
  h_coh _ h := nomatch h
  r_coh _ h := nomatch h

/-- **R6 (2026-12-14, reviewed 2026-12-14): a consistency model for `sq1_noSub_propagates`.** The run
`nsRun` satisfies EVERY hypothesis of `sq1_noSub_propagates` together, `hsmall` included, at
`K₁ = 0`, `ε = 1`, `γ = 1/2`, `Δstart ≡ 1`, `μ = μc = 1`, `Δacc = 1/2`, `ν = 1`, `n = 2`,
`m = 1`, `M = 4` (`C = ½·n·m·M = 4`; `n`, `m` are the model's dimension and row count). The
rows are listed below in the theorem's binder order, and the last conjunct is the theorem's
conclusion, obtained by APPLYING it to those rows. Also: `FunnelInit`, `h_k > 0` at every major,
`φ` unbounded below, the ungated certificate `Certified (Sq1Cert ½ 0)` (so with `hbdd` dropped
this is also a model of `sq1_noSub_once_fTail_false`'s other rows), and `μ·C·Δ_k = 2 > 1` at
every major: the quadratic bound alone is too weak, and `hsmall`'s second clause carries every
step of `noSub_arith`.

NOT exercised (PROCESS rule 5):
- h-steps and restores: the width never updates;
- radius variation: every major commits `1/2` from `Δstart = 1`, so the floor
  `min(Δ_{K₁}, γ·Δacc) = 1/4` never binds, and the step from `hNoSub` at `k` to `k + 1` is
  never needed to RESCUE a falling radius;
- `noSub_arith`'s other two branches: the quadratic branch (`μ·C·Δ_k ≤ 1`) and the above-`ν`
  branch (`Δ_k > ν`);
- `K₁ > 0`, i.e. an analysis tail that starts late: `hsmall` holds from major 0;
- the compatibility gates binding at a committed or rejected rung (`h_k ≤ 1/4 < 1/2`);
- rejections other than Armijo, and ladders deeper than one rung;
- `ε < 1` with `χ` varying: `χ ≡ 1`;
- `φ` bounded below — inherent once the certificate also holds, see the section header;
- the decoupled product oracle (`θ` reads only `y`; `φ` and the trial's `φ` part only `z`).

**Classification: RULE-LEVEL** (PROCESS rule 4) — toy oracle data no shipped solver produces;
it shows the hypothesis set is consistent and the theorem non-vacuous, and claims nothing about
a solver run. Tolerance gap (rule 7): exact arithmetic throughout. -/
theorem sq1_noSub_propagates_consistent :
    FunnelInit p1P nsD.toLS (nsRun.seq 0) ∧
    (∀ k, 0 < (curM nsD.toLS (nsRun.seq k)).θ) ∧
    (∀ L : ℝ, ∃ k, (curM nsD.toLS (nsRun.seq k)).φ < L) ∧
    nsRun.Certified (Sq1Cert (1/2) 0) ∧
    (∀ k, (1 : ℝ) < 1 * (1 / 2 * 2 * 1 * 4) * nsRun.Δ k) ∧
    -- hf, hχ
    (∀ k, 0 ≤ k → nsRun.kind k = .fStep) ∧
    (∀ k, 0 ≤ k → (1 : ℝ) ≤ nsD.crit (nsRun.seq k).x) ∧
    -- hL7h
    (∀ k, 0 ≤ k → (1 : ℝ) ≤ nsD.crit (nsRun.seq k).x →
      ∀ Δ, 0 < Δ → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ Δ → Δ ≤ 1 →
        (trialM nsD.toLS (nsRun.seq k) Δ).θ ≤ 1 / 2 * 2 * 1 * 4 * Δ ^ 2) ∧
    -- hsmall
    (∀ k, 0 ≤ k → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ 1 ∧
      1 * (1 / 2 * 2 * 1 * 4) * (1 * (curM nsD.toLS (nsRun.seq k)).θ) ≤ 1) ∧
    -- hcf, hgap
    (∀ k, 0 ≤ k → nsRun.Δ k ≤ nsΔs (k + 1)) ∧
    (∀ k, 0 ≤ k → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ 1/2 * (1/2)) ∧
    -- hAcc
    (∀ k, 0 ≤ k → ∀ Δ, 0 < Δ → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ Δ → Δ ≤ 1/2 →
      Acceptable (p1P.strategy p1P.klvUpdate) (1/2) nsD.toLS (nsRun.seq k) Δ) ∧
    -- hL6
    (∀ k, 0 ≤ k → ∃ j, nsRun.Δ k = nsΔs k * (1/2 : ℝ) ^ j ∧
      ∀ i < j, 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ nsΔs k * (1/2 : ℝ) ^ i →
        ¬ Acceptable (p1P.strategy p1P.klvUpdate) (1/2) nsD.toLS (nsRun.seq k)
          (nsΔs k * (1/2 : ℝ) ^ i)) ∧
    -- hNoSub₁
    (1 * (curM nsD.toLS (nsRun.seq 0)).θ ≤ nsRun.Δ 0) ∧
    -- the conclusion of sq1_noSub_propagates
    (∀ k, 0 ≤ k → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ nsRun.Δ k ∧
      min (nsRun.Δ 0) (1/2 * (1/2)) ≤ nsRun.Δ k) := by
  have hθ : ∀ k, (curM nsD.toLS (nsRun.seq k)).θ = nsy k := fun k => abs_of_pos (nsy_pos k)
  have hf : ∀ k, 0 ≤ k → nsRun.kind k = .fStep := fun _ _ => rfl
  have hχ : ∀ k, 0 ≤ k → (1 : ℝ) ≤ nsD.crit (nsRun.seq k).x := fun _ _ => le_rfl
  have hL7h : ∀ k, 0 ≤ k → (1 : ℝ) ≤ nsD.crit (nsRun.seq k).x →
      ∀ Δ, 0 < Δ → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ Δ → Δ ≤ 1 →
        (trialM nsD.toLS (nsRun.seq k) Δ).θ ≤ 1 / 2 * 2 * 1 * 4 * Δ ^ 2 := by
    intro k _ _ Δ hΔ hg _
    rw [hθ k, one_mul] at hg
    have hy := nsy_pos k
    show |nsy k ^ 2| ≤ 1 / 2 * 2 * 1 * 4 * Δ ^ 2
    rw [abs_of_nonneg (sq_nonneg _)]
    nlinarith [mul_le_mul hg hg hy.le hΔ.le]
  have hsmall : ∀ k, 0 ≤ k → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ 1 ∧
      1 * (1 / 2 * 2 * 1 * 4) * (1 * (curM nsD.toLS (nsRun.seq k)).θ) ≤ 1 := by
    intro k _
    rw [hθ k]
    have := nsy_le k
    constructor <;> linarith
  have hcf : ∀ k, 0 ≤ k → nsRun.Δ k ≤ nsΔs (k + 1) := by
    intro k _
    show (1/2 : ℝ) ≤ 1
    norm_num
  have hgap : ∀ k, 0 ≤ k → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ 1/2 * (1/2) := by
    intro k _
    rw [hθ k]
    linarith [nsy_le k]
  have hAcc : ∀ k, 0 ≤ k → ∀ Δ, 0 < Δ → 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ Δ → Δ ≤ 1/2 →
      Acceptable (p1P.strategy p1P.klvUpdate) (1/2) nsD.toLS (nsRun.seq k) Δ := by
    intro k _ Δ _ hg hΔ
    rw [hθ k, one_mul] at hg
    exact Or.inl (ns_fstep k hg hΔ)
  have hL6 : ∀ k, 0 ≤ k → ∃ j, nsRun.Δ k = nsΔs k * (1/2 : ℝ) ^ j ∧
      ∀ i < j, 1 * (curM nsD.toLS (nsRun.seq k)).θ ≤ nsΔs k * (1/2 : ℝ) ^ i →
        ¬ Acceptable (p1P.strategy p1P.klvUpdate) (1/2) nsD.toLS (nsRun.seq k)
          (nsΔs k * (1/2 : ℝ) ^ i) := by
    intro k _
    refine ⟨1, ?_, fun i hi _ => ?_⟩
    · show (1/2 : ℝ) = 1 * (1/2) ^ 1
      norm_num
    · interval_cases i
      show ¬ Acceptable (p1P.strategy p1P.klvUpdate) (1/2) nsD.toLS
        (⟨(nsy k, nsz k), 1⟩ : St (ℝ × ℝ) ℝ) (1 * (1/2 : ℝ) ^ 0)
      rw [pow_zero, mul_one]
      exact ns_rung0_rejected k
  have hNoSub : 1 * (curM nsD.toLS (nsRun.seq 0)).θ ≤ nsRun.Δ 0 := by
    rw [hθ 0]
    show 1 * nsy 0 ≤ 1/2
    linarith [nsy_le 0]
  refine ⟨?_, fun k => by rw [hθ k]; exact nsy_pos k, ?_, ?_, fun _ => by
    show (1 : ℝ) < 1 * (1 / 2 * 2 * 1 * 4) * (1/2); norm_num,
    hf, hχ, hL7h, hsmall, hcf, hgap, hAcc, hL6, hNoSub, ?_⟩
  · -- FunnelInit: τ₀ = 1 = max 1 (2·|y₀|), y₀ = 1/4
    show (1:ℝ) = max 1 (2 * |nsy 0|)
    rw [abs_of_pos (nsy_pos 0), max_eq_left (by linarith [nsy_le 0])]
  · -- φ unbounded below: z_k = −k/2
    intro L
    obtain ⟨k, hk⟩ := exists_nat_gt (-2 * L)
    refine ⟨k, ?_⟩
    show nsz k < L
    unfold nsz
    linarith
  · -- the ungated certificate: ½·1·min(1/(1+0), Δ) ≤ ½·min(1, Δ)
    intro k _
    show 1/2 * ((1:ℝ) * min (1 / (1 + 0)) (1/2)) ≤ 1/2 * min 1 (1/2)
    norm_num
  · -- APPLY sq1_noSub_propagates to the rows above
    exact sq1_noSub_propagates p1P nsD nsRun (γ := 1/2) (by norm_num) (by norm_num)
      (μ := 1) (Δacc := 1/2) (μc := 1) (ν := 1) one_pos (by norm_num) le_rfl
      (n := 2) (m := 1) (M := 4) (by norm_num) one_pos (by norm_num) hf hχ hL7h hsmall hcf
      hgap hAcc hL6 hNoSub

end SqpCriticality

end GlobalizationProofs

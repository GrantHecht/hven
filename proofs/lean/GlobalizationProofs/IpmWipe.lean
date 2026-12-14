import GlobalizationProofs.FunnelVariants

/-!
# IU-1: the μ-event width wipe — the shipped fixed floor breaks, the μ-tied floor repairs

Menu entry IU-1 (`proofs/lean/notes/globalization-menu.md` §9; ipm-rep #33(b) / C.9b). Code
pinned at `m8-api-round` @ f651ed1f8:

* The wipe: `FunnelAcceptance::reset_bounds` restores the `∞` sentinel and the next capture
  re-derives `τ = max(τ̄, κ̄·θ)` (`src/ipm/ipm_solver_globalization.cpp:1900-1921`) with
  compile-time `τ̄ = 1.0` (`kFunnelInitialUpperBound`), `κ̄ = 1.5` (`kFunnelInfeasibilityFactor`)
  — `include/hven/detail/ipm/globalization/funnel_acceptance.h:14-17`; shipped `β = 0.9999`
  (`:20`), `κ = 0.5` (`:23`). μ appears nowhere in the formula.
* The μ-event site: `acceptance_->reset()` on a μ-event (`src/ipm/ipm_solver.cpp:4454-4456`).
  Monotone ADVANCE events are gated on `sub_err ≤ kBarrierTolFactor·μ` with
  `kBarrierTolFactor = 10` (`include/hven/detail/ipm/monitored_governor.h:31`;
  `ipm_solver_globalization.cpp:2384-2385`), and `sub_err` dominates θ, so θ ≤ 10μ at an
  advance event; free→monotone HANDOFF events re-derive μ with no θ gate
  (`:2407-2413` region).

## What this file adds to the PROVED rule-level pair

`wipe_floor_counterexample` (abstract fixed-floor wipe relation: a non-convergent run with
`h ≡ β·τ̄`) and `wipe_theorem1` (a wipe bound tending to zero suffices) are PROVED in
`FunnelVariants`/`FunnelConvergence`, parametric in the constants. Here:

1. `ipmWipeParams` + `wipe_floor_counterexample_shipped`: the breaking counterexample
   INSTANTIATED AT THE SHIPPED CONSTANTS — `τ̄ = 1`, `κ̄ = 3/2`, `β = 9999/10000`, `κ = 1/2`.
   Along the exhibited run every step is a reference step or a shipped wipe
   (`τ⁺ = max(τ̄, κ̄θ)` with membership), `φ ≡ 0`, and `h` stays EXACTLY `β·τ̄ = 0.9999` — it
   never tends to 0. (The KLV-form switching parameter δ is immaterial to the instance: the
   run's f-type tests are never taken, its model value is 0 and both switching forms — KLV (10)
   and the shipped W&B (9) form, which requires `m < 0` — fail at a zero model value; δ = 1/2
   is used to inhabit the structure.) Rule-level (kind B): reachability in ONE shipped solve is
   bounded by the iteration budget (README model–code item 13); the entry's point is that only
   solve-finiteness, not structure, stands between the code and this run.
2. `mu_tied_wipe_theorem1`: the REPAIR — replace the fixed floor `τ̄` with a μ-tied floor
   `c·μ⁺` (the variant `max(c·μ⁺, κ̄·θ)`): on the ADVANCE channel (every wipe gated at
   `θ ≤ G·μ`, shipped `G = 10`, with the event-μ sequence tending to 0 along the run — the
   monotone governor's schedule) cross-segment `h → 0` is restored. The wipe bound becomes
   `max(c·μ⁺_k, κ̄·G·μ_k) → 0` and `wipe_theorem1` applies. HANDOFF events (ungated) are NOT
   covered: a run with infinitely many handoff wipes is outside this theorem's hypothesis —
   the structural hole the menu's CONFORM disposition (drop the wipe) closes entirely.

## Code hypotheses

W1. The wipe transcription: at a μ-event the working width is re-derived as `max(τ̄, κ̄·θ)` at
    the next capture with the current θ, membership holding at the capture
    (`initialize_bounds`, `ipm_solver_globalization.cpp:1900-1904`; κ̄ > 1 makes membership
    automatic).
W2. For the repair theorem: every wipe in the run is an ADVANCE wipe (`θ ≤ G·μ` at the event,
    `G = kBarrierTolFactor = 10`), the event-μ values tend to 0 (the monotone schedule's
    business), and the new width is `max(c·μ⁺, κ̄·θ)` — the μ-tied variant, NOT shipped code.
W3. `φ` is a single objective along the run: the model does not track φ_μ's change across
    μ-segments (README model–code item 13's remaining obligations).
W4. Exact arithmetic.
-/

namespace GlobalizationProofs

namespace IpmWipe

open Filter Topology FunnelVariants

/-- The shipped IPM funnel constants (`funnel_acceptance.h:14-23`): `τ̄ = 1`, `κ̄ = 3/2`,
`β = 9999/10000`, `κ = 1/2`. The KLV switching constant δ is not an IPM constant (the shipped
switching is the W&B (9) form); δ = 1/2 inhabits the field and the instance never consults it
(both forms fail at the counterexample's zero model value). -/
noncomputable def ipmWipeParams : FunnelParams where
  τbar := 1
  κbar := 3 / 2
  β := 9999 / 10000
  κ := 1 / 2
  δ := 1 / 2
  hτbar := by norm_num
  hκbar := by norm_num
  hβ0 := by norm_num
  hβ1 := by norm_num
  hκ0 := by norm_num
  hκ1 := by norm_num
  hδ := by norm_num

/-- **IU-1's breaking counterexample at the shipped constants.** In the abstract wipe relation
with the shipped formula `τ⁺ = max(1, (3/2)·θ)` (re-derivation at the wipe, membership kept),
there is a run from a KLV-initialized state, with `φ ≡ 0` (bounded below), whose steps are all
reference steps of the funnel or shipped wipes, and whose infeasibility h NEVER tends to zero —
it sits at `β·τ̄ = 0.9999` forever. The fixed floor `τ̄ = 1.0` is what blocks convergence: the
width is wiped back above 1 after every h-type contraction. -/
theorem wipe_floor_counterexample_shipped (upd : ℝ → Meas → Meas → ℝ) (η : ℝ) :
    FunnelInit ipmWipeParams (wipeD ipmWipeParams) (wipeSeq ipmWipeParams upd 0) ∧
    (∀ k, RefStep (ipmWipeParams.strategy upd) η (wipeD ipmWipeParams)
        (wipeSeq ipmWipeParams upd k) (wipeSeq ipmWipeParams upd (k + 1)) ∨
      ((wipeSeq ipmWipeParams upd (k + 1)).x = (wipeSeq ipmWipeParams upd k).x ∧
        (curM (wipeD ipmWipeParams) (wipeSeq ipmWipeParams upd (k + 1))).θ ≤
          (wipeSeq ipmWipeParams upd (k + 1)).s ∧
        (wipeSeq ipmWipeParams upd (k + 1)).s = ipmWipeParams.initWidth
          (curM (wipeD ipmWipeParams) (wipeSeq ipmWipeParams upd (k + 1))).θ)) ∧
    (∀ k, (curM (wipeD ipmWipeParams) (wipeSeq ipmWipeParams upd k)).φ = 0) ∧
    ¬ Tendsto (hSeq (wipeD ipmWipeParams) (wipeSeq ipmWipeParams upd)) atTop (𝓝 0) :=
  wipe_floor_counterexample ipmWipeParams upd η

/-- The constant the shipped-constants run sits at: `β·τ̄ = 0.9999`. (The counterexample's h
sequence is `β·τ̄` at every index; this names the number.) -/
theorem shipped_floor_level : ipmWipeParams.β * ipmWipeParams.τbar = 9999 / 10000 := by
  unfold ipmWipeParams; norm_num

/-- **IU-1's repair: the μ-TIED floor restores cross-segment h → 0 on the advance channel.**
Replace the fixed floor with `c·μ⁺`: a wipe re-derives `τ⁺ = max(c·μ⁺, κ̄·θ)` (membership kept).
If every wipe is an ADVANCE wipe — gated at `θ ≤ G·μ` (shipped `G = kBarrierTolFactor = 10`) —
and the event-μ sequences tend to 0 (the monotone governor's schedule), then along any run of
reference steps and such wipes, with `φ` bounded below: `h → 0`. The wipe bound is
`ω_k = max(c·μ⁺_k, κ̄·G·μ_k) → 0`, and `wipe_theorem1` applies. Ungated HANDOFF wipes are
outside the hypothesis (the hole the CONFORM disposition closes). -/
theorem mu_tied_wipe_theorem1 {X : Type} (P : FunnelParams) (η : ℝ) (D : LSData X)
    (upd : ℝ → Meas → Meas → ℝ) (hL : (P.strategy upd).Lawful)
    (hcon : ∀ τ cur t, cur.θ ≤ τ → t.θ ≤ P.β * τ → upd τ cur t ≤ P.ρ * τ) (hη : 0 < η)
    {c G : ℝ} (_hc : 0 ≤ c) (_hG : 0 ≤ G) {μ μ' : ℕ → ℝ}
    (hμ : Tendsto μ atTop (𝓝 0)) (hμ' : Tendsto μ' atTop (𝓝 0)) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy upd) η D (seq k) (seq (k + 1)) ∨
      ((curM D (seq (k + 1))).θ ≤ (seq (k + 1)).s ∧
        (seq (k + 1)).s ≤ max (c * μ' k) (P.κbar * (curM D (seq (k + 1))).θ) ∧
        (curM D (seq (k + 1))).θ ≤ G * μ k))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0) := by
  have hκbar : 0 ≤ P.κbar := le_of_lt (lt_trans one_pos P.hκbar)
  -- the wipe bound: both arms tend to zero, so the max does
  have hω : Tendsto (fun k => max (c * μ' k) (P.κbar * (G * μ k))) atTop (𝓝 0) := by
    have h1 : Tendsto (fun k => c * μ' k) atTop (𝓝 0) := by
      simpa using hμ'.const_mul c
    have h2 : Tendsto (fun k => P.κbar * (G * μ k)) atTop (𝓝 0) := by
      simpa using (hμ.const_mul G).const_mul P.κbar
    simpa using h1.max h2
  refine wipe_theorem1 P η D upd hL hcon hη hω (fun k => ?_) h0 hbdd
  rcases hstep k with hR | ⟨hmem, hbound, hgate⟩
  · exact Or.inl hR
  · refine Or.inr ⟨hmem, le_trans hbound (max_le_max le_rfl ?_)⟩
    exact mul_le_mul_of_nonneg_left hgate hκbar

end IpmWipe

end GlobalizationProofs

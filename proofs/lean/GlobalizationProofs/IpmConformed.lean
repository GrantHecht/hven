import GlobalizationProofs.FunnelConstantsTwo

/-!
# IC-1(a), IC-2, IC-4, IU-3: the IPM CONFORM tail

Code pinned at `m8-api-round` @ f651ed1f8.

## IC-1(a) — strat Q1: the extended-backtracks exponent arithmetic

`watchdog.h:33-49` (the external-trial seeding discipline): each external call runs the internal
ladder (`m = max_ls_iters` internal rungs, divisor `d = backtrack_divisor > 1`,
`ipm_options.cpp:322`'s `greater_than(…, 1.0)`) on a direction pre-scaled by the α live at hook
time, so external call `k`'s internal rung `i` tests exactly `α = d^{−(k·m+i)}` — zero redundant
re-testing. With `N = ls_extended_iters` external calls, the tested set is
`{d^{−j} : j ≤ m(1+N) − 1}` and the exhaustion return is one more division past the last rung:
`d^{−m(1+N)}`.
* `ladder_exponents_cover`: the seeding arithmetic — the tested exponents are EXACTLY
  `{k·m + i : k ≤ N, i < m} = {0, …, m(1+N) − 1}` (no gap, no overlap with the cover);
* `committed_below_every_tested` / `committed_not_tested`: the exhaustion α is strictly below
  every tested rung and is NOT a tested value — the capped ladder's commit (IC-1's central DC)
  installs a step size no acceptance test ever examined, even with the extended-backtracks
  link ON at any budget.

## IC-2 — the restored (27b) for the ∇φ-faithful dirderiv

`ipm_solver_globalization.cpp:1043` ships `dirderiv = RHS.prim_dual_grad · DXSL.primals_slacks`
(the Lagrangian slope; `T4_27b_fails` proves W&B05 (27b) cannot hold for it at an infeasible
iterate with `λᵀc ≠ 0`). The CONFORM replaces it with the ∇φ-faithful slope; (27b) is then an
ordinary Taylor bound, proved here along the step ray:
* `corrected_27b`: for `φ` differentiable along the ray with an `L·t`-Lipschitz-at-0 derivative,
  `|φ(α) − φ(0) − α·φ′(0)| ≤ L·α²` on `(0, 1]` — W&B05 Lemma 3's (27b) with `C_f = L` for the
  corrected model `m(α) = α·φ′(0)`; the first-order misfit `λᵀc` that `T4_27b_fails` exhibits
  is gone IDENTICALLY, not merely bounded (contrast `T4_bounded_multipliers`, the 500-line
  salvage this CONFORM replaces).

## IC-4 — the Σ sandwich under the extended clamp

`ipm_solver.cpp:616-709` clamps the bound duals `z` into WB06 (16)–(17)'s
`[μ/(κ_Σ x), κ_Σ μ/x]` with `κ_Σ = 1e10`; `λ_i` (the slack Hessian diagonal's v-role) escapes.
* `unclamped_ratio_unbounded`: nothing enforces the WB05 §4.3 sandwich on the unclamped ratio —
  it exceeds every bound on admissible data (the expected counterexample half);
* `clamp_sandwich`: under the clamp the sandwich `μ/κ_Σ ≤ v·x ≤ κ_Σ·μ` holds by construction —
  so the CONFORM (extend the κ_Σ projection to λ_i, class-unanimous) restores WB05 §4.3's
  primal-dual Hessian hypothesis verbatim and removes IC-2's unbounded-λ exposure at its
  source.

## IU-3 — funnel restoration exit: the IPM instantiation and the boundary-resume gap

`ipm_solver_globalization.cpp:1964-2005` ships the Uno exit `θ ≤ τ_stash ∧ θ ≤ β·θ_ref`
(`ipmExit`: membership and monotonicity, NO contraction — `clamp_no_contraction`). KLV26
Alg. 2's exit is `θ̂ ≤ β·min(τ_stash, θ_ref)` (`klvExit`: contraction ρ).
* `ipm_klv_resume_contract`: the CONFORMED exit at the IPM's shipped constants — each resume
  contracts the width by `ρ = 0.99995` (`ipm_rho_eq`), and `resume_contractive_theorem1` then
  applies verbatim (run-level `h → 0` under infinitely many phases);
* `shipped_resume_run_counterexample`: the menu's option (a) is FALSE without a global cap —
  the shipped-exit guarantees (membership + never-widen, exactly `ipmExit`'s conclusion) admit
  a run resuming ON the boundary forever with `h ≡ 1`: no budget shape with unboundedly many
  phases can rescue the shipped form; the CONFORM to the KLV exit (one comparison) is the
  repair. The review's N3 disclosure (the exit re-bases with Eq. (13) where the generic model
  applies the strategy's own update) carries into this statement.

## Code hypotheses

X1. IC-1(a): the seeding discipline as documented (`watchdog.h:33-49`); `d > 1` (validated),
    `m ≥ 1`; exhaustion returns one division past the last tested rung
    (`ipm_solver_globalization.cpp:1046-1094`).
X2. IC-2: the CONFORMED dirderiv is `∇φ_μᵀd` on quantities already in the KKT vector; `φ_μ`
    along the ray has an `L·t`-Lipschitz-at-0 derivative on the unit step interval (C² barrier
    away from the boundary; the fraction-to-boundary cap keeps the ray interior, IC-5).
X3. IC-4: the clamp formula is WB06 (16)–(17) with `κ_Σ = 1e10 ≥ 1`, `x > 0` interior, `μ > 0`.
X4. IU-3: the CONFORMED exit gate is `θ_r ≤ β·min(τ_stash, θ_ref)` with the (13) re-base.
-/

namespace GlobalizationProofs

namespace IpmConformed

open Filter Topology

/-! ## IC-1(a) -/

/-- **The seeding arithmetic is exact**: the exponents the extended ladder tests — external
call `k ≤ N`, internal rung `i < m` landing on `k·m + i` — are exactly `{0, …, m(1+N) − 1}`:
no rung is re-tested, none is skipped. -/
theorem ladder_exponents_cover {m N : ℕ} (hm : 1 ≤ m) (j : ℕ) :
    j < m * (N + 1) ↔ ∃ k ≤ N, ∃ i < m, j = k * m + i := by
  constructor
  · intro hj
    refine ⟨j / m, ?_, j % m, Nat.mod_lt _ (by omega), ?_⟩
    · by_contra hk
      push Not at hk
      have h1 : (N + 1) * m ≤ (j / m) * m := Nat.mul_le_mul_right m hk
      have h2 : (j / m) * m ≤ j := Nat.div_mul_le_self j m
      have hj' : j < (N + 1) * m := by rwa [Nat.mul_comm] at hj
      exact absurd hj' (not_lt.mpr (le_trans h1 h2))
    · exact (Nat.div_add_mod' j m).symm
  · rintro ⟨k, hk, i, hi, rfl⟩
    calc k * m + i < k * m + m := Nat.add_lt_add_left hi _
      _ = (k + 1) * m := (Nat.succ_mul k m).symm
      _ ≤ (N + 1) * m := Nat.mul_le_mul_right m (by omega)
      _ = m * (N + 1) := Nat.mul_comm _ _

/-- **The exhaustion α is strictly below every tested rung** (`d > 1`): the committed
`d^{−m(1+N)}` was never examined and is smaller than everything that was. -/
theorem committed_below_every_tested {d : ℝ} (hd : 1 < d) {m N j : ℕ}
    (hj : j < m * (N + 1)) : (1 / d) ^ (m * (N + 1)) < (1 / d) ^ j := by
  have h0 : 0 < 1 / d := by positivity
  have h1 : 1 / d < 1 := by
    rw [div_lt_one (by linarith)]
    exact hd
  exact pow_lt_pow_right_of_lt_one₀ h0 h1 hj

/-- **The committed value is not a tested value** (strat Q1): the capped ladder's exhaustion
commit installs a step size no acceptance test examined, at every extended-backtracks
budget. -/
theorem committed_not_tested {d : ℝ} (hd : 1 < d) {m N : ℕ} :
    (1 / d) ^ (m * (N + 1)) ∉ {a : ℝ | ∃ j < m * (N + 1), a = (1 / d) ^ j} := by
  rintro ⟨j, hj, heq⟩
  exact absurd heq (ne_of_lt (committed_below_every_tested hd hj))

/-! ## IC-2: the restored (27b) -/

/-- **(27b) for the ∇φ-faithful model** (X2): with the corrected dirderiv the model is the true
first-order model, and W&B05 Lemma 3's quadratic error bound holds along the ray with
`C_f = L`. The `λᵀc` misfit of `T4_27b_fails` is gone identically. -/
theorem corrected_27b {φ φ' : ℝ → ℝ} {L : ℝ}
    (hf : ∀ t ∈ Set.Icc (0 : ℝ) 1, HasDerivAt φ (φ' t) t)
    (hlip : ∀ t ∈ Set.Icc (0 : ℝ) 1, |φ' t - φ' 0| ≤ L * t) :
    ∀ α, 0 < α → α ≤ 1 → |φ α - φ 0 - α * φ' 0| ≤ L * α ^ 2 := by
  intro α hα0 hα1
  -- g t := φ t − t·φ′(0) has derivative φ′(t) − φ′(0), bounded by L·α on [0, α]
  set g : ℝ → ℝ := fun t => φ t - t * φ' 0 with hg
  have hsub : Set.Icc (0 : ℝ) α ⊆ Set.Icc (0 : ℝ) 1 := Set.Icc_subset_Icc le_rfl hα1
  have hgd : ∀ t ∈ Set.Icc (0 : ℝ) α,
      HasDerivWithinAt g (φ' t - φ' 0) (Set.Icc (0 : ℝ) α) t := by
    intro t ht
    exact ((hf t (hsub ht)).sub ((hasDerivAt_id t).mul_const (φ' 0))).hasDerivWithinAt.congr_deriv
      (by ring)
  have hbound : ∀ t ∈ Set.Icc (0 : ℝ) α, ‖φ' t - φ' 0‖ ≤ L * α := by
    intro t ht
    rw [Real.norm_eq_abs]
    calc |φ' t - φ' 0| ≤ L * t := hlip t (hsub ht)
      _ ≤ L * α := by
          have hL : 0 ≤ L := by
            have := hlip 1 (by constructor <;> norm_num)
            nlinarith [abs_nonneg (φ' 1 - φ' 0)]
          exact mul_le_mul_of_nonneg_left ht.2 hL
  have hkey := (convex_Icc (0 : ℝ) α).norm_image_sub_le_of_norm_hasDerivWithin_le hgd hbound
    (Set.left_mem_Icc.mpr hα0.le) (Set.right_mem_Icc.mpr hα0.le)
  rw [Real.norm_eq_abs, Real.norm_eq_abs] at hkey
  have : g α - g 0 = φ α - φ 0 - α * φ' 0 := by
    simp only [hg]
    ring
  rw [this] at hkey
  calc |φ α - φ 0 - α * φ' 0| ≤ L * α * |α - 0| := hkey
    _ = L * α ^ 2 := by rw [sub_zero, abs_of_pos hα0]; ring

/-! ## IC-4 -/

/-- WB06 (16)–(17)'s projection, per component: clamp `v` into `[μ/(κ·x), κ·μ/x]`. -/
noncomputable def sigmaClamp (κ μ x v : ℝ) : ℝ := max (μ / (κ * x)) (min v (κ * μ / x))

/-- **The counterexample half**: nothing bounds the UNCLAMPED ratio — on admissible data
(`s, μ > 0`) it exceeds every bound. The shipped code clamps `z` only; `λ_i` escapes. -/
theorem unclamped_ratio_unbounded (B : ℝ) :
    ∃ lam s μ : ℝ, 0 < s ∧ 0 < μ ∧ B < lam * s / μ := by
  refine ⟨B + 1, 1, 1, one_pos, one_pos, ?_⟩
  norm_num

/-- **The sandwich holds under the clamp, by construction** (X3): extending the κ_Σ projection
to `λ_i` restores WB05 §4.3's hypothesis `μ/κ_Σ ≤ v·x ≤ κ_Σ·μ` verbatim — and removes IC-2's
unbounded-λ exposure at its source. -/
theorem clamp_sandwich {κ μ x : ℝ} (hκ : 1 ≤ κ) (hμ : 0 < μ) (hx : 0 < x) (v : ℝ) :
    μ / κ ≤ sigmaClamp κ μ x v * x ∧ sigmaClamp κ μ x v * x ≤ κ * μ := by
  have hκ0 : 0 < κ := lt_of_lt_of_le one_pos hκ
  have hlo : μ / (κ * x) * x = μ / κ := by field_simp
  have hhi : κ * μ / x * x = κ * μ := by field_simp
  constructor
  · calc μ / κ = μ / (κ * x) * x := hlo.symm
      _ ≤ sigmaClamp κ μ x v * x :=
          mul_le_mul_of_nonneg_right (le_max_left _ _) hx.le
  · have hub : sigmaClamp κ μ x v ≤ κ * μ / x := by
      unfold sigmaClamp
      refine max_le ?_ (min_le_right _ _)
      -- μ/(κx) ≤ κμ/x since κ ≥ 1
      rw [div_le_div_iff₀ (by positivity) hx]
      nlinarith [mul_pos hμ hx, sq_nonneg (κ - 1), mul_pos hκ0 (mul_pos hμ hx)]
    calc sigmaClamp κ μ x v * x ≤ κ * μ / x * x :=
          mul_le_mul_of_nonneg_right hub hx.le
      _ = κ * μ := hhi

/-! ## IU-3 -/

/-- **The CONFORMED exit at the IPM's constants**: with the KLV gate
`θ_r ≤ β·min(τ_stash, θ_ref)` and the (13) re-base (X4), every resume of the IPM funnel
(`β = 0.9999`, `κ = 0.5`) contracts the width by `ρ = 0.99995` and keeps membership —
`resume_contractive_theorem1` then applies verbatim. -/
theorem ipm_klv_resume_contract {X : Type} (D : LSData X) {st st' : St X ℝ}
    (hx : (curM D st').θ ≤ IpmWipe.ipmWipeParams.β * st.s)
    (hs : st'.s = IpmWipe.ipmWipeParams.rebase st.s (curM D st').θ) :
    (curM D st').θ ≤ st'.s ∧ st'.s ≤ (19999 / 20000) * st.s := by
  have h := klvResume_contractive IpmWipe.ipmWipeParams D hx hs
  rw [FunnelConstantsTwo.ipm_rho_eq] at h
  exact h

/-- **The boundary-resume gap, run-level** (the menu's option (a) is false): the SHIPPED exit's
guarantees — membership and never-widen, exactly `ipmExit`'s conclusion — admit a run that
resumes ON the boundary forever with `h ≡ 1`: `h ↛ 0` under unboundedly many phases, whatever
per-phase budget shapes the run. The contraction is the load-bearing half the shipped gate
lost; CONFORM to the KLV exit restores it (one comparison). -/
theorem shipped_resume_run_counterexample :
    ∃ (D : LSData Unit) (seq : ℕ → St Unit ℝ),
      (∀ k, (curM D (seq (k + 1))).θ ≤ (seq (k + 1)).s ∧ (seq (k + 1)).s ≤ (seq k).s) ∧
      (curM D (seq 0)).θ ≤ (seq 0).s ∧
      ¬ Tendsto (hSeq D seq) atTop (𝓝 0) := by
    refine ⟨⟨fun _ => ⟨1, 0, zero_le_one⟩, fun x _ => x, fun _ _ => 0⟩,
      fun _ => ⟨(), 1⟩, fun k => ⟨le_rfl, le_rfl⟩, le_rfl, fun h => ?_⟩
    have hconst : hSeq ⟨fun _ => ⟨1, 0, zero_le_one⟩, fun x _ => x, fun _ _ => 0⟩
        (fun _ => (⟨(), 1⟩ : St Unit ℝ)) = fun _ => (1 : ℝ) := rfl
    rw [hconst] at h
    exact one_ne_zero (tendsto_nhds_unique tendsto_const_nhds h)

end IpmConformed

end GlobalizationProofs

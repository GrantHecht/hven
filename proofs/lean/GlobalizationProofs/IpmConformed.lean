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
  [CHANGED 2026-12-14, F-1: the last sentence is WRONG for the extended-backtracks-ON regime;
  the arithmetic of both lemmas is unchanged, only its reading against the code is corrected.
  Code read at f651ed1f8. The value `d^{−m(1+N)}` is the extended chain's final local `scale`,
  which the chain DISCARDS: on budget exhaustion `ExtendedBacktrackRecovery::on_step_rejected`
  returns `kAcceptAsIs` without writing its `alpha` reference
  (`ipm_solver_globalization.cpp:1557-1577`, "take the original rejected step"), so the commit
  `XSL += alpha * DXSL` (`ipm_solver.cpp:5200`) installs `XSL + d^{−m}·DXSL`, the ORIGINAL
  ladder's exhaustion return (`:1045-1096`), in both regimes. (i) Extended backtracks OFF — the
  shipped default, `max_extended_backtracks = 0` (`ipm_options.h:244`): the committed rung
  `d^{−m}` is UNTESTED (`committed_not_tested` at `N = 0`). (ii) Extended backtracks ON
  (`N ≥ 1`): the committed point `XSL + d^{−m}·DXSL` WAS examined — at extended call 0, rung 0
  (the internal ladder restarts at relative α = 1 on `dxsl_ext = d^{−m}·DXSL`) — and was NOT
  accepted — evaluated and REJECTED [CHANGED 2026-12-14, F-1b: was "rejected, or un-evaluable"; an eval error in the iteration
  diverts to the un-evaluable fallback, `ipm_solver.cpp:4811ff`, `else if (eval_error_log_.count_ >
  eval_errs_before)`, with α → 0, so an exhaustion commit follows only evaluated rejections] — and is committed anyway: committed
  DESPITE REJECTION, not "never examined". The companion `committed_rung_tested_iff` states both
  regimes: `d^{−m}` is in the tested set iff `N ≥ 1`. Scope: the extended chain's exhaustion
  return only; SOC (default off) and the other recovery-chain members are not modelled.]

## IC-2 — the restored (27b) for the ∇φ-faithful dirderiv

`ipm_solver_globalization.cpp:1036-1048` ships
`dirderiv = RHS.prim_dual_grad · DXSL.primals_slacks` (a Lagrangian-contaminated slope;
`T4_27b_fails` proves W&B05 (27b) cannot hold for it at an infeasible iterate with `λᵀc ≠ 0`).
The CONFORM replaces it with a ∇φ-faithful slope; what is proved here is a ONE-DIMENSIONAL
Taylor bound along the step ray — it LICENSES the conform's direction, it does not certify the
patch:
* `corrected_27b`: for `φ` differentiable along the ray with an `L·t`-Lipschitz-at-0 derivative,
  `|φ(α) − φ(0) − α·φ′(0)| ≤ L·α²` on `(0, 1]` — W&B05 Lemma 3's (27b) shape with `C_f = L` for
  the corrected model `m(α) = α·φ′(0)`; the first-order misfit `λᵀc` that `T4_27b_fails`
  exhibits is gone IDENTICALLY for a φ-faithful slope. NOT proved: that `φ` is the IPM barrier
  objective (abstract `φ : ℝ → ℝ`, hypothesis X2), that any concrete C++ expression computes
  `φ′(0)`, or that the per-ray `L` matches W&B05's uniform `C_f` over the iterate sequence.
  `T4_bounded_multipliers` (the bounded-multiplier salvage) is SUPERSEDED IN DIRECTION, not
  replaced by a completed proof: the conformed-patch obligations remain open.

## IC-4 — the Σ sandwich under the extended clamp

`ipm_solver.cpp:616-709` clamps the bound duals `z` into WB06 (16)–(17)'s
`[μ/(κ_Σ x), κ_Σ μ/x]` with `κ_Σ = 1e10`; `λ_i` (the slack Hessian diagonal's v-role) escapes.
Two scalar facts about the clamp FORMULA, at one component, one μ-value:
* `unclamped_ratio_unbounded`: on admissible data (`λ, s, μ > 0`) the unclamped ratio `λ·s/μ`
  exceeds every bound — nothing enforces the WB05 §4.3 sandwich on it (the expected
  counterexample half);
* `clamp_sandwich`: under the clamp formula the sandwich `μ/κ_Σ ≤ v·x ≤ κ_Σ·μ` holds by
  construction — the algebraic ingredient of the CONFORM (extend the κ_Σ projection to λ_i,
  class-unanimous). CAVEATS, not proved here: the shipped clamp runs on a SURROGATE μ in free
  mode (`mu_clip` = average complementarity capped at `kFreeModeClipMuCap`,
  `ipm_solver.cpp:628-685`), not the live barrier μ; equality multipliers stay unclamped; no
  uniform multiplier bound as a slack → 0 follows from a per-component scalar fact; and the
  clamp does NOT remove IC-2's exposure or substitute for the ∇φ correction — the two conforms
  are independent obligations.

## IU-3 — funnel restoration exit: the shipped exit contract, from entry membership

`ipm_solver_globalization.cpp:1964-1979` ships the Uno exit: `θ_r ≤ τ_stash ∧ θ_r ≤ β·θ_ref`,
where `θ_ref` is the FROZEN entry reference (`ipm_solver.cpp:3591-3600`, `:3687-3693`). KLV26
Alg. 2's exit is `θ̂ ≤ β·min(τ_stash, θ_ref)` (`klvExit`: membership, contraction ρ, margin).
* `shipped_exit_implies_klv_gate` / `shipped_exit_contract` / `ipm_shipped_exit_contract`:
  **with entry membership `θ_ref ≤ τ_stash`, the shipped two-comparison exit already implies
  the KLV gate** (`min(τ_stash, θ_ref) = θ_ref`), so `klvExit` applies verbatim: membership,
  contraction `τ⁺ ≤ ρ·τ_stash` (`ρ = 0.99995` at the IPM constants, `ipm_rho_eq`) and the
  interior margin. **Scope**: a GATED exit — the kIterationLimit path that consults
  `is_infeasibility_sufficiently_reduced` — in PROXIMAL mode (one ℓ1 measure on both sides),
  from a membership-respecting entry. Within that scope the shipped exit is NOT the
  contraction-free `ipmExit` worst case.
* **Open exposures (a NON-EXHAUSTIVE list; none covered by the contract above):**
  (a) two resume paths SKIP `is_infeasibility_sufficiently_reduced` and still re-base the
  width: the NESTED exit (subproblem kOptimal/kAcceptable with `θ_orig ≤ 1e2·tol` →
  `exit_feasibility_restoration_nested`, `ipm_solver.cpp:3557-3566`) and the PROXIMAL
  near-feasible resume (`leave_restoration(…, "resumed")`, `:3639-3658`), both gated on
  `kRestoFailureFeasibilityFactor·tol`, not on the funnel.
  (b) NESTED MODE MIXES NORMS: the entry reference and the width are ℓ1
  (`ipm_solver.cpp:1528`; `ipm_solver_globalization.cpp:1036`), but the nested exit measures
  `θ_orig = original_infeasibility_inf()` — an ∞-norm (`:3541-3544`, `:1816-1825`) — and feeds
  it to the gate and the re-base (`:1795-1796`); the SR-6 shape `(1,0) → (0.6,0.6)` passes,
  re-bases to `τ⁺ = 0.8`, and resumes with ℓ1 measure `1.2 > τ⁺`.
  (c) entry membership `θ_ref ≤ τ_stash` can be broken by (non-exhaustively): the UNTESTED
  exhaustion commit (`commitFb`; run-reached: `F2_run`, `F2_commit_not_sound`) [CHANGED
  2026-12-14, F-1: untested with extended backtracks OFF, the shipped default; with them ON the
  committed point was examined at extended call 0, rung 0, and is committed despite
  non-acceptance — see IC-1(a)]; the watchdog
  kArmed/kTrialRelax commits (`ipm_solver_globalization.cpp:1605-1620`); kTrialRevert
  reinstalling the snapshot WITHOUT restoring the width (`:1633-1656`); the ungated exits in
  (a)/(b); and `try_soft_feasibility_step` (`ipm_solver.cpp:4930-4936`), which commits a full
  step unchecked by the strategy.
* A RUN-level `h → 0` statement for the shipped IPM is NOT claimed here:
  `resume_contractive_theorem1` hardcodes KLV switching and `klvUpdate`, while the shipped IPM
  uses the W&B (9)-form switching and the max update (`register_accepted_step`,
  `ipm_solver_globalization.cpp:1935-1950`); a run theorem over that relation is future work.
* WITHDRAWN (this review round): `shipped_resume_run_counterexample` and its claim that the
  menu's option (a) is false. The withdrawn statement modelled the exit's guarantees as
  membership + never-widen only, OMITTING the shipped `θ_r ≤ β·θ_ref` comparison and the entry
  reference entirely; its constant boundary run `h ≡ τ ≡ 1` would need `θ_ref ≥ 1/β > 1`,
  contradicting entry membership. It refuted a gate hven does not ship.

## Code hypotheses

X1. IC-1(a): the seeding discipline as documented (`watchdog.h:33-49`); `d > 1` (validated),
    `m = max_line_search_backtracks ≥ 1`; exhaustion returns one division past the last tested
    rung (`ipm_solver_globalization.cpp:1046-1094`). [CHANGED 2026-12-14, F-1: that is the
    ORIGINAL ladder's return `d^{−m}`, and it is what is committed in both regimes; the extended
    chain's exhaustion does not overwrite it (`:1557-1577`; commit `ipm_solver.cpp:5200`). See
    the IC-1(a) correction above.] C++ validation permits `m = 0`
    (`ipm_options.h:257`, "Must be >= 0"; default 2) — at `m = 0` there is no internal ladder
    and these statements are vacuous, so "at every budget" means every extended-backtrack
    budget with a positive internal ladder length.
X2. IC-2: the CONFORMED dirderiv is `∇φ_μᵀd` on quantities already in the KKT vector; `φ_μ`
    along the ray has an `L·t`-Lipschitz-at-0 derivative on the unit step interval (C² barrier
    away from the boundary; the fraction-to-boundary cap keeps the ray interior, IC-5).
X3. IC-4: the clamp formula is WB06 (16)–(17) with `κ_Σ = 1e10 ≥ 1`, `x > 0` interior, `μ > 0`.
X4. IU-3: the shipped exit transcription — `is_infeasibility_sufficiently_reduced` tests
    `θ_r ≤ τ_eff ∧ θ_r ≤ β·θ_ref` with `τ_eff` the stashed width during the phase
    (`ipm_solver_globalization.cpp:1964-1979`) and `θ_ref` the frozen entry reference
    (`ipm_solver.cpp:3591-3600`, `:3687-3693`); the exit re-bases by Eq. (13).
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
`d^{−m(1+N)}` was never examined and is smaller than everything that was.
[CHANGED 2026-12-14, F-1: `d^{−m(1+N)}` is the committed value only at `N = 0` (extended
backtracks OFF, the shipped default `max_extended_backtracks = 0`, `ipm_options.h:244`), where it
is `d^{−m}` and UNTESTED. With extended backtracks ON (`N ≥ 1`) the code commits `d^{−m}`, not
`d^{−m(1+N)}`: the point `XSL + d^{−m}·DXSL` was evaluated at extended call 0, rung 0, and
REJECTED [CHANGED 2026-12-14, F-1b: was "rejected, or un-evaluable"; an eval error in the iteration
diverts to the un-evaluable fallback, `ipm_solver.cpp:4811ff`, `else if (eval_error_log_.count_ >
eval_errs_before)`, with α → 0, so an exhaustion commit follows only evaluated rejections], and is committed anyway (`ipm_solver_globalization.cpp:1557-1577`;
`ipm_solver.cpp:5200`). The inequality itself is unchanged; see `committed_rung_tested_iff`.] -/
theorem committed_below_every_tested {d : ℝ} (hd : 1 < d) {m N j : ℕ}
    (hj : j < m * (N + 1)) : (1 / d) ^ (m * (N + 1)) < (1 / d) ^ j := by
  have h0 : 0 < 1 / d := by positivity
  have h1 : 1 / d < 1 := by
    rw [div_lt_one (by linarith)]
    exact hd
  exact pow_lt_pow_right_of_lt_one₀ h0 h1 hj

/-- **The committed value is not a tested value** (strat Q1): the capped ladder's exhaustion
commit installs a step size no acceptance test examined, at every extended-backtracks
budget.
[CHANGED 2026-12-14, F-1: "at every extended-backtracks budget" is WRONG as a reading of the
code; the arithmetic statement (`d^{−m(1+N)}` is not in the tested set) is unchanged and the name
is kept. Two regimes, code at f651ed1f8. (i) Extended backtracks OFF, the shipped default
(`max_extended_backtracks = 0`, `ipm_options.h:244`): `N = 0`, the committed rung `d^{−m}` is
UNTESTED — this theorem at `N = 0` says exactly that. (ii) Extended backtracks ON (`N ≥ 1`): the
committed point is `XSL + d^{−m}·DXSL`, not `d^{−m(1+N)}` — the extended chain returns
`kAcceptAsIs` on budget exhaustion without writing `alpha`
(`ipm_solver_globalization.cpp:1557-1577`) and `XSL += alpha * DXSL` commits the original
ladder's `d^{−m}` (`ipm_solver.cpp:5200`). That point WAS examined, at extended call 0, rung 0,
and REJECTED [CHANGED 2026-12-14, F-1b: was "rejected, or un-evaluable"; an eval error in the iteration
diverts to the un-evaluable fallback, `ipm_solver.cpp:4811ff`, `else if (eval_error_log_.count_ >
eval_errs_before)`, with α → 0, so an exhaustion commit follows only evaluated rejections]: it is committed
DESPITE REJECTION, not "never examined". In regime (ii) the value this theorem names is the chain's discarded local `scale`,
not the commit. The name `committed_not_tested` is therefore accurate in regime (i) only; the
companion `committed_rung_tested_iff` states the shipped commit for both regimes.] -/
theorem committed_not_tested {d : ℝ} (hd : 1 < d) {m N : ℕ} :
    (1 / d) ^ (m * (N + 1)) ∉ {a : ℝ | ∃ j < m * (N + 1), a = (1 / d) ^ j} := by
  rintro ⟨j, hj, heq⟩
  exact absurd heq (ne_of_lt (committed_below_every_tested hd hj))

/-- **[ADDED 2026-12-14, F-1] The SHIPPED committed rung, in both regimes.** The exhaustion commit
installs `d^{−m}` (the original ladder's return; the extended chain's exhaustion returns
`kAcceptAsIs` without writing `alpha`, `ipm_solver_globalization.cpp:1557-1577`; commit
`XSL += alpha * DXSL`, `ipm_solver.cpp:5200`; code at f651ed1f8), and `d^{−m}` lies in the set of
rungs the ladders test iff `N ≥ 1`:
* (i) `N = 0` — extended backtracks OFF, the shipped default (`max_extended_backtracks = 0`,
  `ipm_options.h:244`): the committed rung is UNTESTED;
* (ii) `N ≥ 1` — extended backtracks ON: the committed rung is the tested exponent `1·m + 0`,
  i.e. extended call 0, rung 0; since that test did not accept it (else the chain would have
  committed it as a recovered step and returned `kRetry`), the point is committed DESPITE
  REJECTION [CHANGED 2026-12-14, F-1b: was "rejected, or un-evaluable"; an eval error in the iteration
  diverts to the un-evaluable fallback, `ipm_solver.cpp:4811ff`, `else if (eval_error_log_.count_ >
  eval_errs_before)`, with α → 0, so an exhaustion commit follows only evaluated rejections].
Exact arithmetic on the rung values; the acceptance outcome in (ii) is the code's control flow,
not part of this statement. Requires `m ≥ 1` (hypothesis X1). -/
theorem committed_rung_tested_iff {d : ℝ} (hd : 1 < d) {m N : ℕ} (hm : 1 ≤ m) :
    (1 / d) ^ m ∈ {a : ℝ | ∃ j < m * (N + 1), a = (1 / d) ^ j} ↔ 1 ≤ N := by
  constructor
  · rintro ⟨j, hj, heq⟩
    by_contra hN
    have hN0 : N = 0 := by omega
    subst hN0
    have hjm : j < m := by simpa using hj
    have h0 : 0 < 1 / d := by positivity
    have h1 : 1 / d < 1 := by
      rw [div_lt_one (by linarith)]
      exact hd
    exact absurd heq (ne_of_lt (pow_lt_pow_right_of_lt_one₀ h0 h1 hjm))
  · intro hN
    refine ⟨m, ?_, rfl⟩
    nlinarith

/-! ## IC-2: the restored (27b) -/

/-- **(27b) for a ∇φ-faithful model, ONE-DIMENSIONAL along the ray** (X2): for an abstract
`φ : ℝ → ℝ` differentiable with an `L·t`-Lipschitz-at-0 derivative, the true first-order model
satisfies W&B05 Lemma 3's quadratic error-bound SHAPE with `C_f = L`; the `λᵀc` misfit of
`T4_27b_fails` is gone identically for such a slope. NOT proved: that `φ` is the IPM barrier
objective, that any concrete C++ expression computes `φ′(0)` (the shipped dirderiv
`RHS.prim_dual_grad · DXSL.primals_slacks`, `ipm_solver_globalization.cpp:1040-1043`, carries
the Lagrangian contribution this conform removes), or that the per-ray `L` is W&B05's uniform
`C_f` over the run. The lemma licenses the conform's DIRECTION; the patch's obligations remain
open, so it supersedes `T4_bounded_multipliers` in direction rather than replacing it with a
completed proof. -/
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
(`λ, s, μ > 0`, the positivity now part of the statement) it exceeds every bound. The shipped
code clamps `z` only; `λ_i` escapes. A scalar fact about one component at one μ-value. -/
theorem unclamped_ratio_unbounded (B : ℝ) :
    ∃ lam s μ : ℝ, 0 < lam ∧ 0 < s ∧ 0 < μ ∧ B < lam * s / μ := by
  refine ⟨max B 0 + 1, 1, 1, ?_, one_pos, one_pos, ?_⟩
  · have := le_max_right B 0
    linarith
  · have := le_max_left B 0
    simp only [mul_one, div_one]
    linarith

/-- **The sandwich holds under the clamp FORMULA, by construction** (X3): per component, the
projected value satisfies `μ/κ_Σ ≤ v·x ≤ κ_Σ·μ` — the algebraic ingredient of the CONFORM that
would extend the κ_Σ projection to `λ_i`. Caveats (not proved): the shipped clamp runs on the
free-mode SURROGATE `mu_clip` (average complementarity capped at `kFreeModeClipMuCap`,
`ipm_solver.cpp:628-685`), not the live barrier μ; equality multipliers stay unclamped; no
uniform multiplier bound as a slack → 0 follows from this per-component fact; and it does NOT
remove IC-2's exposure or substitute for the ∇φ dirderiv correction — independent conforms. -/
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

/-- **The shipped exit implies the KLV gate, from entry membership** (X4): the shipped second
comparison `θ_r ≤ β·θ_ref` against the frozen entry reference, together with the entry
reference's ordinary funnel membership `θ_ref ≤ τ_stash`, gives exactly KLV26 Algorithm 2's
exit condition `θ_r ≤ β·min(τ_stash, θ_ref)` — the `min` collapses to `θ_ref`. -/
theorem shipped_exit_implies_klv_gate (P : FunnelParams) {τ href hr : ℝ}
    (hmem : href ≤ τ) (hgate : hr ≤ P.β * href) : hr ≤ P.β * min τ href := by
  rwa [min_eq_right hmem]

/-- **The shipped exit contract** (X4): on an exit whose entry reference was inside the funnel
(`θ_ref ≤ τ_stash`), the shipped two-comparison gate plus the (13) re-base delivers `klvExit`'s
full conclusion — membership of the resumed point, contraction `τ⁺ ≤ ρ·τ_stash`, and the
interior margin. The first shipped comparison (`θ_r ≤ τ_stash`) is carried as a hypothesis to
transcribe the gate faithfully; the conclusion does not need it. -/
theorem shipped_exit_contract (P : FunnelParams) {τ href hr : ℝ} (h0 : 0 ≤ hr)
    (hmem : href ≤ τ) (_hgate1 : hr ≤ τ) (hgate2 : hr ≤ P.β * href) :
    hr ≤ P.rebase τ hr ∧ P.rebase τ hr ≤ P.ρ * τ ∧
      P.κ * (1 - P.β) * τ ≤ P.rebase τ hr - hr :=
  P.klvExit τ hr href h0 (shipped_exit_implies_klv_gate P hmem hgate2)

/-- **The shipped exit contract at the IPM's constants** — SCOPED to a GATED kIterationLimit
exit in PROXIMAL mode (one ℓ1 measure on both sides) from a membership-respecting entry: there,
the exit contracts the stashed width by `ρ = 0.99995` and resumes inside the funnel. OUTSIDE
the scope (open exposures, non-exhaustive — see the module header): the nested and proximal
near-feasible resumes skip the gate entirely (`ipm_solver.cpp:3557-3566`, `:3639-3658`); nested
mode feeds an ∞-norm `θ_orig` into an ℓ1-width gate/re-base (`:3541-3544`, `:1816-1825`,
`:1795-1796`); and entry membership can be broken by the untested exhaustion commit [CHANGED
2026-12-14, F-1: untested at the shipped default; with extended backtracks ON, examined and not
accepted, committed anyway — see IC-1(a)], the watchdog commits/revert, and `try_soft_feasibility_step`. No run-level `h → 0` is claimed: the
shipped IPM's switching is the W&B (9) form and its ordinary update the max form, which
`resume_contractive_theorem1` (KLV switching, `klvUpdate`) does not cover. -/
theorem ipm_shipped_exit_contract {τ href hr : ℝ} (h0 : 0 ≤ hr) (hmem : href ≤ τ)
    (hgate1 : hr ≤ τ) (hgate2 : hr ≤ IpmWipe.ipmWipeParams.β * href) :
    hr ≤ IpmWipe.ipmWipeParams.rebase τ hr ∧
      IpmWipe.ipmWipeParams.rebase τ hr ≤ (19999 / 20000) * τ := by
  have h := shipped_exit_contract IpmWipe.ipmWipeParams h0 hmem hgate1 hgate2
  rw [FunnelConstantsTwo.ipm_rho_eq] at h
  exact ⟨h.1, h.2.1⟩

/-- **The CONFORMED exit at the IPM's constants**: with the KLV gate
`θ_r ≤ β·min(τ_stash, θ_ref)` and the (13) re-base, every resume OF THIS GATED RELATION at the
IPM funnel constants (`β = 0.9999`, `κ = 0.5`) contracts the width by `ρ = 0.99995` and keeps
membership. (With entry membership the shipped gate already implies this gate,
`shipped_exit_implies_klv_gate`; the CONFORM's value is confined to entries whose reference
broke membership.) A shipped RUN also contains resumes and commits outside this relation — the
ungated nested/proximal resumes, the nested ∞/ℓ1 norm mix, the watchdog commits/revert and the
soft feasibility step (module header, open exposures (a)–(c)) — none of which this theorem
covers. No run-level conclusion is drawn: see `ipm_shipped_exit_contract`'s note. -/
theorem ipm_klv_resume_contract {X : Type} (D : LSData X) {st st' : St X ℝ}
    (hx : (curM D st').θ ≤ IpmWipe.ipmWipeParams.β * st.s)
    (hs : st'.s = IpmWipe.ipmWipeParams.rebase st.s (curM D st').θ) :
    (curM D st').θ ≤ st'.s ∧ st'.s ≤ (19999 / 20000) * st.s := by
  have h := klvResume_contractive IpmWipe.ipmWipeParams D hx hs
  rw [FunnelConstantsTwo.ipm_rho_eq] at h
  exact h

end IpmConformed

end GlobalizationProofs

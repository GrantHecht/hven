# IPM driver for v0.2.1: statements (a) barrier reductions, (b) slack positivity without the reset, (c) tested point = committed point

Status: **PROVED, REVIEWED 2026-12-17.** Code pin `907091f84`, the 0.2.1 release candidate (re-anchored 2026-12-17 from `d1b883faf`). (a) is proved in
`GlobalizationProofs/IpmV021Barrier.lean`, (b) in `GlobalizationProofs/IpmV021Positivity.lean`,
(c) in `GlobalizationProofs/IpmV021Conform.lean`; the Lean names are listed at the head of each
statements block. One review fix round was applied on 2026-12-17; its statement changes are
listed in "Review fix round (2026-12-17): statement changes" below. The [EMPIRICAL] hypotheses
are the rows of `contracts/ipm-driver-v021-hypotheses.md`.

Every anchor was read in the working tree at `d1b883faf` (`include/` and `src/` byte-identical to
that commit on this branch) and moved to `907091f84` through the diff, the changed ranges re-read
there (`../contracts/README.md`, IPM section, "Re-anchor to `907091f84`": no statement changes;
F3 and F4 are fixed at the pin). File abbreviations:
- IS = `src/ipm/ipm_solver.cpp`
- IG = `src/ipm/ipm_solver_globalization.cpp`
- MG = `include/hven/detail/ipm/monitored_governor.h`
- BM = `include/hven/detail/barrier/barrier_math.h`
- OPT = `include/hven/ipm/ipm_options.h`
- OCC = `src/ipm/ipm_options.cpp`
- REG = `include/hven/detail/core/experimental_registry.h`
- IMPL = `include/hven/detail/ipm/ipm_solver_impl.h`
- CTX = `include/hven/detail/ipm/solver_context.h`

Tags: **[R]** read at the anchor; **[I]** inferred from read code, with the reasoning given.

**Sources.** Papers are cited by equation, step or section number only. The equation numbers
below were checked against the held copies:
- WB06 = Wächter & Biegler 2006, the implementation paper: (5)–(8), (14a)–(14c), (15a)–(15b), (16),
  A-3.1–A-3.3, A-6, §3.3.1 (the paragraph on the phase's first barrier parameter), §3.3.2 R-2–R-4,
  §3.5 (the bound relaxation) and §3.9.
- WB05 = Wächter & Biegler 2005, held, not cited for a new fact.

The comparisons with Ipopt under (c)'s F5 decision (`IpIpoptAlg.cpp` `AcceptTrialPoint`,
`IpIpoptCalculatedQuantities.cpp` `CalculateSafeSlack`) and under F4 (`TrySoftRestoStep`) were
made from its source; files and functions are cited, no text is copied. Other Ipopt behaviour quoted in code comments (the floor `tol/11`, the
restoration-phase first-iteration rule) is cited **as the code comments state it**.

**The default search these statements are about.** At `907091f84` (as at `d1b883faf`), `IpmOptions{}` resolves to:

| Setting | Value | Anchor |
|---|---|---|
| `acceptance_mode` | `kFilter` | OPT:193 |
| `restoration_mode` | `kL1Nested` | OPT:231 |
| `max_second_order_corrections` | 4 | OPT:243 |
| `step_length_rule` | `kEqualityMultipliersPrimal` | OPT:340 |
| `barrier_initial` | 0.1 | OPT:410 |
| `fraction_to_boundary` | 0.99 | OPT:423 |
| `watchdog` | false | OPT:256 |
| `phases` | `{kOptimize}` | OPT:400 |

and to these experimental keys (REG; resolution OCC:143-183; none is unset under `kFilter`):

| Key | Value | Anchor |
|---|---|---|
| `ipm.line_search_alpha_min` | true | REG:136 |
| `ipm.unit_multiplier_start` | true | REG:219 |
| `ipm.slack_multiplier_clamp` | true | REG:246 |
| `ipm.undamped_bound_multiplier_step` | true | REG:270 |
| `ipm.slack_reset_rule` | 2 | REG:281 |
| `ipm.monotone_barrier` | true | REG:299 |

[R]

---

## (a) Finitely many barrier reductions per solve under the monotone schedule

### Code facts

- **A1. The governor.**
  - When `ipm.monotone_barrier` resolves true, the solver builds `MonotoneBarrierGovernor`,
    whatever `barrier_governor_mode` says (IS:1315-1316). [R]
  - `in_monotone_mode()` is always true, and so are `handles_tiny_step_flag()` and
    `provides_restoration_barrier_safeguard()` (MG:258-262). [R]
  - So `force_monotone_barrier` (IS:5110-5111) is false, and `update_barrier_monotone` (IS:5152) is
    unreachable. [I]
  - The non-monotone forced tiny-step decrease (IS:5168-5185) is unreachable for the same reason. [I]
- **A2. The update formula.** `fiacco_mccormick_mu` (IG:2924-2935) computes, in this order:
  - `new = min(κ_μ·μ, μ^θ_μ)` (IG:2927);
  - `new = max(new, floor)` (IG:2929);
  - `new = max(new, μ_lo)` (IG:2932);
  - `new = min(new, μ_hi)` (IG:2933).

  The constants are `κ_μ = kBarrierKappaMu = 0.2` and `θ_μ = kBarrierThetaMu = 1.5` (MG:29-30).
  `μ_lo = ctx.barrier_min()` and `μ_hi = barrier_max` (IG:3183-3185). This is WB06 (7) with Ipopt's
  floor in place of WB06's `tol/10`; the class comment gives the reason (MG:235-239). [R]
- **A3. The floor.**
  - The code expression is
    `floor = std::min(bar_tol, kkt_tol) / (kBarrierTolFactor + 1.0)` (IG:2928), with
    `kBarrierTolFactor = 10` (MG:31).
  - The governor passes
    `bar_tol = tol_c = std::min({effective_complementarity_tol(ctx.opts_), ctx.opts_.common.feasibility_tol, ctx.mu_floor_compl_tol_})`
    (IG:3176-3177) and `kkt_tol = optimality_tol` (IG:3183).
  - `effective_complementarity_tol` is `termination.complementarity_tol`, falling back to
    `optimality_tol` (OPT:473-475).
  - `mu_floor_compl_tol_` is `+∞` (CTX:237) unless `ipm.gradient_scaling` is on, where it is
    `1e-4·|objective factor|` (IS:3740-3741). [R]
  - So the effective floor is
    `μ_flo = min(max(min(tolerances)/11, μ_lo), μ_hi)`.
  - **The changelog's claim "min(tolerances)/11" (CHANGELOG.md:63) holds, with two qualifiers.**
    The result is clamped to `[barrier_min(), barrier_max]`. Under `ipm.gradient_scaling`, the term
    `1e-4·|factor|` joins the minimum and `barrier_min()` is lowered (CTX:243-248); CHANGELOG.md:173
    states that variant. At the defaults, `μ_flo = 1e-6/11 ≈ 9.09e-8`. [R]
- **A4. The schedule.** `schedule` (IG:3109-3134) assigns μ only inside the loop, and only after
  `!(new_mu < mu)` fails (IG:3125). It runs `fm` while the barrier test (WB06 (5)/(6), A-3) holds,
  or once on the tiny-step flag. So **an update never raises μ**: every assignment is a strict
  decrease by `fm`. [R]
- **A5. No decrease** inside an open watchdog window, nor at a nested phase's first update
  (IG:3145). These rules only hold μ. [R]
- **A6. Every write of the solver's μ in `alg_impl`.** [R; completeness by grep of `mu =` over IS,
  IMPL and the globalization headers]
  - `μ := MuI` (IS:3704), the value `barrier_initial` at every phase (IS:8506-8507).
  - The governor update (IS:5162). By A4 it never raises μ.
  - **Nested entry:** the outer μ is stashed, then `μ := μ̄ = max(μ, ‖h‖∞, ‖g+s‖∞)` (IS:1761-1762;
    IG:3368-3376). This is WB06 §3.3.1's first restoration barrier parameter. **μ̄ ≥ μ, it can be
    larger, and it is not clamped to `barrier_max`.**
  - **Nested return:** `μ := stashed` (IS:1904-1906), on every nested exit: IS:2042 (κ_resto
    return), IS:4442 (locally-infeasible teardown) and IS:6561 (post-loop teardown).
  - **Stop return** inside a phase: `μ := stash.mu`, the same outer μ (IS:4887). It is terminal.
- **A7. Phases and episodes.** Each phase starts at `barrier_initial`. The default runs one phase
  (OPT:400). A conditional phase can be skipped (IS:8424-8425).
  - Nested episodes are bounded by `max_restoration_entries` only for episodes that do NOT return:
    under `ipm.line_search_alpha_min`, a returning episode is not counted (restoration.h:120-123;
    OPT:261-267).
  - The number of returning episodes is therefore bounded only by the phase's iteration budget
    (the loop at IS:3832). [R]
- **A8. Can μ increase?**
  - **On the outer problem: never within a phase.** By A4 and A6, the outer μ sequence, with each
    nested episode cut out, is a run of held steps and strict `fm` decreases. The return restores
    exactly the value stashed at entry, and nothing writes the stash in between. [I]
  - **The solver's live μ rises** at a phase start, at each nested entry (μ̄ > μ when the residual is
    larger) and at each nested return (back from the phase's μ to the stash).
  - Inside one nested episode, μ is monotone from μ̄ by A4.
  - So the right form is **monotone between resets, with a bound on resets.** No counterexample
    finding.
- **A9. Free modes (key resolved false).** μ can rise:
  - the monitored governor's free→monotone handoff `μ := 0.8·avgcomp` (IG:2936-2942, IG:3004-3013);
  - its monotone→free re-entry (IG:2979-2983);
  - the free oracles. No statement is made there.

### Statements (proposed module `GlobalizationProofs/IpmV021Barrier.lean`, namespace `GlobalizationProofs.IpmDriverV021.Barrier`)

**PROVED, REVIEWED 2026-12-17** (module `GlobalizationProofs/IpmV021Barrier.lean`, namespace
`GlobalizationProofs.IpmDriverV021.Barrier`):
- definitions: `fm`, `muFlo`, `SchedStep`, `decCount`;
- the map: `fm_ge_flo`, `fm_le`, `fm_no_decrease`; `sched_antitone`;
- (a1) `sched_count_le_kappa`, (a1') `sched_count_le_theta`, (a2) `sched_count_resets` (the
  per-solve bound; its docstring names the two inputs unbounded by design: the number of phases,
  and the number of returning nested episodes, limited only by the iteration budget under
  `ipm.line_search_alpha_min`);
- additions: `sched_count_le_least` ((a1) at the least `N`, `Jwin κ μ₀ μ_flo`, reusing
  `IpmLineSearchTermination`); helpers `cnt_succ`, `decCount_succ`, `sched_step_dec`,
  `fm_le_core`, `fm_lt_of_flo_lt`, `kappa_step`, `theta_step`;
- rule-6 witnesses: `barrierWitness` (the toy run; `bw_*`), the (a2) instance `bw2_resets`,
  `bw2_count`, and the shipped-constant check `shippedWitness` (`ship_*`, with helpers
  `rpow_three_halves_sq`, `ship_fm_ge`, `ship_succ`), PROVED: least κ-bound 9, least θ-bound 5,
  and exactly 5 reductions.
- Amended 2026-12-17: hypotheses the drafted signatures below carried but the proofs do not use
  are dropped, so each statement carries only what it needs: `fm_le`'s `hθ`, `hμ`;
  `sched_count_le_kappa`'s `hθ`, `hμ0` (and `sched_count_le_least`'s `hθ` with it);
  `sched_count_resets`'s `hθ`, `hpos`. The signatures below are the amended ones.

```lean
/-- The clamped Fiacco–McCormick map, transcribed from IG:2927-2933 (WB06 (7), Ipopt's floor). -/
noncomputable def fm (κ θ fl lo hi μ : ℝ) : ℝ := min (max (max (min (κ * μ) (μ ^ θ)) fl) lo) hi
/-- The effective floor `μ_flo` (A3). -/
noncomputable def muFlo (fl lo hi : ℝ) : ℝ := min (max fl lo) hi
/-- One update of the schedule (A4): μ is held, or lowered by `fm` and strictly decreases. -/
def SchedStep (κ θ fl lo hi μ μ' : ℝ) : Prop := μ' = μ ∨ (μ' = fm κ θ fl lo hi μ ∧ μ' < μ)
/-- The number of strict decreases among the first `T` steps. -/
noncomputable def decCount (μ : ℕ → ℝ) (T : ℕ) : ℕ :=
  ((Finset.range T).filter (fun k => μ (k + 1) < μ k)).card

theorem fm_ge_flo : muFlo fl lo hi ≤ fm κ θ fl lo hi μ
theorem fm_le :
    fm κ θ fl lo hi μ ≤ max (min (κ * μ) (μ ^ θ)) (muFlo fl lo hi)
theorem fm_no_decrease (hμ : μ ≤ muFlo fl lo hi) : ¬ fm κ θ fl lo hi μ < μ
theorem sched_antitone (hstep : ∀ k, SchedStep κ θ fl lo hi (μ k) (μ (k + 1))) : Antitone μ
/-- (a1) The κ-bound: at most `N` reductions once `κ^N μ₀ ≤ μ_flo`. -/
theorem sched_count_le_kappa (hκ0 : 0 < κ) (hκ1 : κ < 1) (hflo : 0 < muFlo fl lo hi)
    (hstep : ∀ k, SchedStep κ θ fl lo hi (μ k) (μ (k + 1)))
    {N : ℕ} (hN : κ ^ N * μ 0 ≤ muFlo fl lo hi) (T : ℕ) : decCount μ T ≤ N
/-- (a1') The θ-bound (superlinear), useful when `μ₀ < 1`. -/
theorem sched_count_le_theta (hθ : 1 < θ) (hflo0 : 0 < muFlo fl lo hi) (hflo1 : muFlo fl lo hi ≤ 1)
    (hμ0 : 0 < μ 0) (hstep : ∀ k, SchedStep κ θ fl lo hi (μ k) (μ (k + 1)))
    {N : ℕ} (hN : μ 0 ^ (θ ^ N) ≤ muFlo fl lo hi) (T : ℕ) : decCount μ T ≤ N
/-- (a2) Resets. Between resets the run is a schedule. Each segment starts at most at `M`, and
`κ^N M ≤ μ_flo`. Then the reductions are at most `N · (resets + 1)`. -/
theorem sched_count_resets (hκ0 : 0 < κ) (hκ1 : κ < 1) (hflo : 0 < muFlo fl lo hi)
    {R : Set ℕ} [DecidablePred (· ∈ R)]
    (hstep : ∀ k, k ∈ R ∨ SchedStep κ θ fl lo hi (μ k) (μ (k + 1)))
    {M : ℝ} (h0 : μ 0 ≤ M) (hR : ∀ k ∈ R, μ (k + 1) ≤ M) {N : ℕ} (hN : κ ^ N * M ≤ muFlo fl lo hi)
    (T : ℕ) :
    ((Finset.range T).filter (fun k => k ∉ R ∧ μ (k + 1) < μ k)).card ≤
      N * (((Finset.range T).filter (· ∈ R)).card + 1)
```

**The bound, in words (WITH the code reading A6 as a hypothesis).** Let `N(m)` be the least `N`
with `κ_μ^N · m ≤ μ_flo` (0 when `m ≤ μ_flo`). Under the covered settings:
- **Outer problem, per phase:** at most `N(barrier_initial)` reductions, by (a1) on the outer
  subsequence. With `μ₀ < 1`, the reductions are also at most the least `N` with
  `μ₀^{θ_μ^N} ≤ μ_flo`, by (a1').
- **Per nested episode `e`:** at most `N(μ̄_e)`, where `μ̄_e = max(μ_outer, ‖h‖∞, ‖g+s‖∞)` at the
  entry. This depends on the data; it is not bounded by the options.
- **Per solve:** at most `P · N(barrier_initial) + Σ_e N(μ̄_e)`, with `P ≤ |phases|` phases run.
  The number of episodes is bounded only by the iteration budget (A7). (a2) gives the uniform form,
  with `M = max(barrier_initial, max_e μ̄_e)` and `R` the entries, returns and phase starts.

**Annotation.** [provable] for `fm_*`, `sched_*` (pure real analysis). [empirical] for the code
transcription H-A-SCHED: "every μ write under the covered settings is a `SchedStep`, a phase start,
a nested entry or a nested return (restoring the stash exactly), or the terminal stop-return" (A6).
H-A-SCHED is a row of `contracts/ipm-driver-v021-hypotheses.md`, not a theorem. It is checked by grep (done here) plus a TRACE of `mu`
at IS:5162, :1762, :1905.

**H-A-SCHED [EMPIRICAL], test suggestion.** An assert or a counter at EVERY write of μ:
- at IS:5162 (the governor update), assert `new == mu`, or `new < mu` and
  `new == fiacco_mccormick_mu(mu, …)`; count each strict decrease;
- at IS:1762 (nested entry) and IS:3704 (phase start), count a reset and record the value written;
- at IS:1905 (nested return), assert the restored value equals the stash bit for bit; count a
  reset.

A per-solve test then asserts `reductions ≤ N(M) · (resets + 1)`, with `M` the largest recorded
reset value. The nested entry value `max(μ, ‖h‖∞, ‖g+s‖∞)` is not clamped to `barrier_max`: that
is the published choice (WB06 §3.3.1), recorded, not a finding.

**Covered option settings.** Every option set in which `ipm.monotone_barrier` RESOLVES true
(OCC:143-183): the default; any `acceptance_mode`, `barrier_governor_mode` or barrier mode with the
key set true explicitly (`never_monotone` with the key is refused, OCC:389-393). Within that:
- any `restoration_mode`: `kOff` and the proximal switch have no resets beyond phase starts, and
  `kL1Nested` has the episodes above;
- `watchdog` on or off (A5 only holds μ);
- any `phases` list.

NOT covered: the key resolved false (A9), the `kkt_no_numerics` iterations (no update runs; they
only hold μ), and the reported or returned μ after a stop.

**Rule 6 witness plan.**
- Exact witness `barrierWitness`:
  - constants: `κ = 1/2`, `θ = 2`, `fl = 1/16`, `lo = 0`, `hi = 1`;
  - `μ = 1/2, 1/4, 1/16, 1/16, …`: two strict decreases, then held at `μ_flo = 1/16`;
  - (a1) holds with `N = 3` (`(1/2)^3 · 1/2 = 1/16`), and (a1') with `N = 2`
    (`(1/2)^(2^2) = 1/16`);
  - `hstep` holds at every `k`.
- Shipped-constant check, numeric and [empirical]: `μ₀ = 0.1`, `tol = 1e-6`, `μ_flo ≈ 9.09e-8`. The
  run is `0.1 → 0.02 → 2.83e-3 → 1.50e-4 → 1.84e-6 → μ_flo`: 5 reductions. The κ-bound gives 9, the
  θ-bound gives 5 (tight).
- (a2) witness: the same run with one reset to `M = 1` at `k = 2`.
- NOT exercised: `lo > fl`, `hi < μ` (the clamp-from-above branch reached at a nested entry with
  `μ̄ > barrier_max`), the tiny-step trigger, and a run with several nested episodes.

**Rule 7 gaps.**
- The code's `fm` is IEEE: `fl(0.2·μ)`, `std::pow`, and the floor division. The comparisons and
  `min`/`max` are exact.
- In IEEE, monotonicity is exact: μ is assigned only after `new < mu` on doubles. **Finiteness is
  unconditional:** a strictly decreasing sequence of doubles bounded below by `μ_flo > 0` is finite.
- The κ-bound transfers with `κ` replaced by `κ(1+u)`, `u = 2^{-53}` (no contraction is involved in
  `0.2*mu`).
- The θ-bound needs `std::pow`'s error, which the standard does not bound: **disclosed gap**.
- Release builds use `-ffast-math` (cmake/hven_compile_options.cmake:291); see
  `contracts/ipm-floating-point.md` IFP-14.

**Reused merged results.** None needed. `TinyRowWB06` (IpmV021Commit) is consistent with A4's
forced decrease, and is not restated.

**Not covered.**
- Free modes, and any claim that a reduction ever happens. These are counts, not progress.
- A bound on the number of nested episodes better than the iteration budget.
- Whether `μ̄_e` is bounded along a solve.
- The phase's filter reset at each reduction (A-3.2), which is not read here.

---

## (b) Slack and multiplier positivity without the per-trial reset (`ipm.slack_reset_rule = 2`)

### Code facts

- **B0. Rule 2 is the default, under the monotone search too.** Its registry default is 2 (REG:281).
  Only `kClassicMerit` with the key unset resolves it to 0 (OCC:143, :156-157). It is independent of
  `ipm.monotone_barrier`. [R]
  - Under rule 2, `complete_slack_residuals` writes only the residual `FXI = g + S − relax` and never
    `S` (BM:84-90).
  - This holds at the iteration top (IS:4069-4070), in every trial evaluator (IG:866-867, IG:1619-1620,
    IS:2300) and in the nested completion (IS:2096-2099). [R]
  - So `IpmSlackReset`'s results (rule 0) do not apply here.
- **B1. Every write of `s` (stored slack) in the default search.** [R; completeness by grep of the
  slack segment over IS and IG]
  1. Start (`init_impl`): `s = |g|` if `g < −bound_push`, else `bound_push` (IS:6851-6857).
     Non-finite start: `s = bound_push` (IS:6840-6842). `bound_push > 0` (OCC:262).
  2. Commit: `XSL += alpha*DXSL` (IS:6401). The slack block of `DXSL` was scaled by
     `Smax = min_i ftbAlpha(τ, s_i, ds_i)`, which is also capped by the bound distances and, in a
     nested phase, the elastic caps (IG:972, 1005, 1017, 1032, 1051).
     - `alpha ∈ [0,1]` is the ladder fraction. It is 1 for the tiny step, an SOC point, a soft step
       and a watchdog step, and 0 for every non-step.
     - After a rollback the direction is further scaled by `step_cap ≤ 1` (IS:5581-5584).
  3. Tiny-slack relaxation: rule 2, outside a nested phase, `alpha > 0`, run when
     `min s < s_min = eps·min(1, step_mu)` (IS:6480-6496). Each relaxed slack becomes
     `min(max(μ/λ, s_min), max(s,0) + eps^{3/4})` (BM:100-125). This is WB06 §3.5.
  4. Non-finite rollback: `XSL := rollback_xsl`, an earlier committed vector (IS:3953, snapshot
     IS:6374-6383).
  5. Phase re-init: as item 1 (IS:8662).
  6. Terminal substitutions: return-best `XSL := BestXSL` (IS:3989, :4473, :4574, :4840, :4927,
     :6324) and the stop stash (IS:4881). They are not commits.

  A nested phase moves `s` only through item 2. The nested return keeps `s` (IS:1926-2043 writes only
  multipliers). `nested_grow_slacks` is rule 1 only (IS:4071-4072).
- **B2. Every write of λ_I** (the inequality multiplier, which is the slack's bound multiplier,
  IS:6394-6398).
  1. Start: 1 under the unit start, else `μ/s` (IS:6863-6864). A warm start is clamped to
     `≥ 1e-8` (IS:7074-7077; warmstart/seeding.h:34).
  2. Commit, undamped: `λ_I := λ_I + DXSL.iq`, whose block was scaled by
     `Lmax = min_i ftbAlpha(τ, λ_i, dλ_i)` (also capped by the bound-multiplier caps and the nested
     elastic dual caps). That is `λ_I + α^z dλ_I` for `alpha > 0` (IS:6402-6404; IG:973, 1007,
     1019, 1033, 1055). This is WB06 (14c) with (15b).
  3. κ_Σ clamp (`ipm.slack_multiplier_clamp`, on): `λ_i := max(min(λ_i, κ_Σ μ_c/s_i), μ_c/(κ_Σ s_i))`
     at EVERY non-terminal iteration, `alpha = 0` included (IS:6450-6453 → IS:737-743; clamp
     IS:720-724). Here `κ_Σ = 1e10` (bound_set.h:95) and `μ_c = step_mu` under the monotone
     governor (IS:6450-6451, :683). This is WB06 (16).
  4. Nested entry: `λ_I := min(λ_I, ρ)`, `ρ = 1e3` (IS:1802-1803; l1_restoration.h:21).
  5. Nested return: `λ_I := λ_e + a·Δ`, where `a` is the minimum of the fraction-to-boundary caps
     against the ENTRY multipliers at the outer `τ`; reset to 1 if any multiplier exceeds `1e3`
     (IS:1958-2024).
  6. Rollback: restored with `XSL` (IS:3953).
- **B3. Every write of `z`** (variable-bound multipliers, `bound_duals_`).
  1. Start: 1 under the unit start, else `min(1e3, μ₀/d)` (IS:602-630). A warm start is clamped to
     `≥ 1e-8` (IS:7518-7529).
  2. Commit: `z += α^z dz` with `α^z = alphad = Lmax`; under the undamped key the step is `alphad`
     when `alpha > 0` and 0 otherwise (IS:6407-6412, :666-669).
  3. κ_Σ clamp against `d = x − l` or `u − x` at the NEW `x`, at every non-terminal iteration
     (IS:711-729).
  4. Nested entry `min(z, ρ)` (IS:1806-1811).
  5. Nested return (IS:2006-2024).
  6. Rollback (IS:3954-3957).
- **B4. τ.** `τ = max(fraction_to_boundary, 1 − μ)` under the monotone key (IMPL:1980-1984), at
  `step_mu` (IS:5228) and at the stashed μ on the return (IS:1953).
  - `fraction_to_boundary ∈ (0,1)` (OCC:261), and `μ > 0` (A3), so `τ ∈ (0,1)` in ℝ.
  - **In IEEE, `fl(1 − μ) = 1` once `μ < 2^{-54} ≈ 5.6e-17`.** μ never falls below `μ_flo` (A3),
    so this happens only if `μ_flo < 2^{-54}`, which needs BOTH tolerances below about `6.1e-16`
    (`11·2^{-54}`) AND `barrier_min < 2^{-54}` (default `1e-12`, the clamp at IG:2932; lowered
    under `ipm.gradient_scaling`, CTX:243-248). At the defaults it cannot happen. Then `τ = 1` and
    the margin `(1 − τ)s` is 0. [R; I for the rounding] (Corrected 2026-12-17: the earlier text
    read "tolerances or `barrier_min`".)
- **B5. Positivity of the trial itself.** `btest` takes `log(S)` of the trial slack (IG:870-871).
  The trial's slack block is the same `s + α ds` (IG:823).

### Statements (proposed module `GlobalizationProofs/IpmV021Positivity.lean`, namespace `GlobalizationProofs.IpmDriverV021.Positivity`)

**PROVED, REVIEWED 2026-12-17** (module `GlobalizationProofs/IpmV021Positivity.lean`, namespace
`GlobalizationProofs.IpmDriverV021.Positivity`; `IpmV021Conform` now reads `PosV`, `kSigmaClamp`,
`relaxSlack` from it):
- definitions: `PosV`, `kSigmaClamp`, `relaxSlack`, `PSt`, `Inv`, `PStep` (constructors `step`,
  `stepNC` (added 2026-12-17), `relax`, `entry`, `exit`, `revert`);
- helpers: `kSigmaClamp_pos`, `kSigmaClamp_mem`, `relaxSlack_ge`, `relaxSlack_raises`;
- `pstep_inv`; `prun_inv` (with `τ : ℕ → ℝ`); `trial_slack_pos`;
- addition: `prun_inv_upto` (the prefix form, `τ` and `smin` per iteration);
- added 2026-12-17: `prun_inv_revert` (returns to an earlier index; discharges `revert`'s `Inv`
  premise from the run);
- rule-6 witnesses: `posWitness` (with `pw_hrun`); added 2026-12-17: `stepNCWitness`,
  `revertWitness`.

```lean
open GlobalizationProofs.IpmStepRules (ftbAlpha ftb_keeps_positive block_min_safe)

def PosV {n : ℕ} (v : Fin n → ℝ) : Prop := ∀ i, 0 < v i
/-- WB06 (16) and IS:720-724: the κ_Σ clamp of a multiplier `z` against the distance `d`. -/
noncomputable def kSigmaClamp (κ μ d z : ℝ) : ℝ := max (min z (κ * μ / d)) (μ / (κ * d))
/-- BM:100-125 (WB06 §3.5): the tiny-slack raise, one component. -/
noncomputable def relaxSlack (μ lam smin mv s : ℝ) : ℝ :=
  if s < smin then min (max (μ / lam) smin) (max s 0 + mv) else s

theorem kSigmaClamp_pos (hκ : 0 < κ) (hμ : 0 < μ) (hd : 0 < d) (z : ℝ) : 0 < kSigmaClamp κ μ d z
theorem kSigmaClamp_mem (hκ : 1 ≤ κ) (hμ : 0 < μ) (hd : 0 < d) (z : ℝ) :
    μ / (κ * d) ≤ kSigmaClamp κ μ d z ∧ kSigmaClamp κ μ d z ≤ κ * μ / d
theorem relaxSlack_ge (hsmin : 0 < smin) (hmv : 0 < mv) (μ lam s : ℝ) :
    min smin mv ≤ relaxSlack μ lam smin mv s ∧ 0 < relaxSlack μ lam smin mv s
theorem relaxSlack_raises (hs : 0 < s) (hmv : 0 < mv) (μ lam smin : ℝ) : s ≤ relaxSlack μ lam smin mv s

/-- The blocks the invariant reads: slacks `s`, slack multipliers `lam`, bound multipliers `z`, and
bound distances `d` (one per bound multiplier). -/
structure PSt (m q : ℕ) where
  s : Fin m → ℝ
  lam : Fin m → ℝ
  z : Fin q → ℝ
  d : Fin q → ℝ
def Inv (st : PSt m q) : Prop := PosV st.s ∧ PosV st.lam ∧ PosV st.z ∧ PosV st.d

/-- The committed transitions of the default search (B1–B3), each a constructor. -/
inductive PStep (τ κ ρ smin mv : ℝ) : PSt m q → PSt m q → Prop
  /-- B1.2/B2.2-3/B3.2-3: the fraction-to-boundary step, primal fraction `a` (the absolute rung
  `alpha·Smax`, or `alpha·cap·Smax` after a rollback), multiplier fraction `az` (`α^z`, or 0), then
  the κ_Σ clamps at `μc` against the NEW `s` and `d`. -/
  | step (st : PSt m q) (ds dlam : Fin m → ℝ) (dz dd : Fin q → ℝ) (a az μc : ℝ)
      (ha0 : 0 ≤ a) (ha1 : a ≤ 1) (haz0 : 0 ≤ az) (haz1 : az ≤ 1) (hμc : 0 < μc)
      (hs : ∀ i, a ≤ ftbAlpha τ (st.s i) (ds i)) (hd : ∀ k, a ≤ ftbAlpha τ (st.d k) (dd k))
      (hl : ∀ i, az ≤ ftbAlpha τ (st.lam i) (dlam i)) (hz : ∀ k, az ≤ ftbAlpha τ (st.z k) (dz k)) :
      PStep τ κ ρ smin mv st
        ⟨st.s + a • ds, fun i => kSigmaClamp κ μc (st.s i + a * ds i) (st.lam i + az * dlam i),
         fun k => kSigmaClamp κ μc (st.d k + a * dd k) (st.z k + az * dz k), st.d + a • dd⟩
  /-- B1.3: the tiny-slack relaxation (after `step`, same iteration). -/
  | relax (st : PSt m q) (μ : ℝ) :
      PStep τ κ ρ smin mv st ⟨fun i => relaxSlack μ (st.lam i) smin mv (st.s i), st.lam, st.z, st.d⟩
  /-- B2.4/B3.4: the nested entry. -/
  | entry (st : PSt m q) :
      PStep τ κ ρ smin mv st ⟨st.s, fun i => min (st.lam i) ρ, fun k => min (st.z k) ρ, st.d⟩
  /-- B2.5/B3.5: the nested return. The multipliers restart from the entry values `le`, `ze` (the
  invariant held there) with fraction `a` within their caps, or are reset to 1. -/
  | exit (st : PSt m q) (le dl : Fin m → ℝ) (ze dz' : Fin q → ℝ) (a : ℝ) (reset : Bool)
      (hle : PosV le) (hze : PosV ze) (ha0 : 0 ≤ a) (ha1 : a ≤ 1)
      (hl : ∀ i, a ≤ ftbAlpha τ (le i) (dl i)) (hz : ∀ k, a ≤ ftbAlpha τ (ze k) (dz' k)) :
      PStep τ κ ρ smin mv st
        ⟨st.s, if reset then 1 else le + a • dl, if reset then 1 else ze + a • dz', st.d⟩
  /-- B1.4/B1.5: a rollback or a re-init to a state the invariant holds at. -/
  | revert (st st₀ : PSt m q) (h : Inv st₀) : PStep τ κ ρ smin mv st st₀

theorem pstep_inv (hτ0 : 0 < τ) (hτ1 : τ < 1) (hκ : 0 < κ) (hρ : 0 < ρ) (hsmin : 0 < smin)
    (hmv : 0 < mv) {st st' : PSt m q} (h : PStep τ κ ρ smin mv st st') (hI : Inv st) : Inv st'
theorem prun_inv (hτ0 : 0 < τ) (hτ1 : τ < 1) (hκ : 0 < κ) (hρ : 0 < ρ) (hsmin : 0 < smin)
    (hmv : 0 < mv) {seq : ℕ → PSt m q} (hrun : ∀ k, PStep τ κ ρ smin mv (seq k) (seq (k + 1)))
    (h0 : Inv (seq 0)) : ∀ k, Inv (seq k)
/-- The trial is interior too (B5): every rung's slack is positive, so `log` is defined. -/
theorem trial_slack_pos (hτ0 : 0 < τ) (hτ1 : τ < 1) (hs : PosV s) (ha0 : 0 ≤ a) (ha1 : a ≤ 1)
    (hcap : ∀ i, a ≤ ftbAlpha τ (s i) (ds i)) : PosV (s + a • ds)
```

`τ` is per iteration in the code (B4). `pstep_inv` is per step, so a run with a varying
`τ_k ∈ (0,1)` follows by indexing the relation by `k`; the final signature will carry `τ : ℕ → ℝ`.
`exit`'s `hle`/`hze` are discharged by `prun_inv` at the entry index (strong induction):
`resto_entry_*` is copied BEFORE the entry clamp (IS:1786-1792 before :1800), so it is a committed
state's multipliers.

**Remark (the clamp alone suffices for multipliers).** `kSigmaClamp_pos` needs no sign of `z`. Since
the clamp runs at every non-terminal iteration under the default keys, `λ_I > 0` and `z > 0` hold
after every commit, from `μ_c > 0` and the distance's positivity alone. The fraction-to-boundary rule
is what keeps `s` and `d` positive. Without `ipm.slack_multiplier_clamp`, `λ_I` relies on (15b)
alone, and `pstep_inv` covers it through `stepNC`'s `hl` (2026-12-17; the commit is then a
`stepNC`, not a `step`).

**Annotation.** [provable] for every theorem above. [empirical] for the code transcription
H-B-WRITES: "B1–B3 list every write of `s`, `λ_I`, `z`, `d` under the covered settings, and each is
an instance of a `PStep` constructor, or a return to an earlier committed state". It is done by
grep here; the row H-B-WRITES of `contracts/ipm-driver-v021-hypotheses.md` asserts `Inv` at
IS:6497 (test build).

**Covered option settings.** `ipm.slack_reset_rule = 2` (the default), with
`ipm.undamped_bound_multiplier_step` either way (`az = Lmax` or `alpha·Lmax`) and
`ipm.slack_multiplier_clamp` either way: on, `PStep.step`; off, `PStep.stepNC` (`λ_I` is not
clamped, IS:646-647, and with no bounds `apply_bound_dual_step` does not run, IS:6447-6448;
corrected 2026-12-17: the key-off commit is not a `step` instance). Also covered:
- `watchdog` on: its revert (IG:1997-2004) and cancel (IG:2024-2026) return to the snapshot
  (IG:1959-1961) of an earlier committed state; `prun_inv_revert` discharges their `Inv` from the
  run, as it does for the non-finite rollback (IS:3953-3957);
- the monotone key either way (`μ_c > 0` is needed; in a free mode `μ_c` is the average
  complementarity at the new point, which is positive under `Inv`, IS:681-707);
- `ipm.unit_multiplier_start` either way;
- `restoration_mode` `kL1Nested` or `kOff`;
- the step rule `kEqualityMultipliersPrimal` or `kAllMinimum`.

**Rule 6 witness plan** (`posWitness`, `m = q = 1`, `τ = 1/2`, `κ = 10`, `ρ = 1000`, `smin = 1`,
`mv = 1/4`):
- `step` from `s = λ = z = d = 1`, `ds = −4` (cap 1/8, `a = 1/8`, `s' = 1/2`), `dlam = −1` (cap 1/2,
  `az = 1/2`), `dd = 0`, `μc = 1`. The clamp holds `λ' = 1/2` inside `[1/5, 20]`.
- `relax` at `μ = 1`: `s = 1/2 < 1` becomes `min(max(2, 1), 3/4) = 3/4`.
- `entry`: no change below ρ.
- `exit` with `reset = true`.
- `revert` to the start.
- Every constructor fires. NOT exercised: `n > 1` blocks, a clamp that binds from above, `τ` close
  to 1, and the elastic pairs.

**Rule 7 gaps** (in every docstring that cites code).
- **(i) The cap is rounded.** `an = fl(−τ s/ds)` can exceed the exact cap by one ulp, so
  `fl(s + an·ds)` can fall below `(1−τ)s` by `O(u·s)`. It stays positive while
  `1 − τ ≫ u`, i.e. `μ ≫ 2^{-53}` (B4).
- **(ii) τ rounds to 1** when `μ < 2^{-54}` (B4: needs tolerances below about `6.1e-16` AND
  `barrier_min < 2^{-54}`). Then IEEE positivity of `s + α ds` is NOT
  implied. Outside a nested phase, `relax` restores it at the commit: `relaxSlack_ge` gives
  `s ≥ min(s_min, eps^{3/4}) > 0` from ANY input, including `s ≤ 0`. The min/max are exact, and
  `s_min ≥ DBL_MIN` (BM:112-114). **Inside a nested phase no relax runs, and the gap is open**, as
  it is for the trial's `log(S)` at every rung before the commit.
- **(iii) Underflow and NaN.** `μ_c/(κ_Σ d)` underflows to 0 only for `d > μ_c·~10^{298}`. A NaN
  `z` or `λ` passes through `kSigmaClamp` (`std::max`/`std::min` return their first argument on a
  NaN comparison) and through `relaxSlack`'s `μ/λ`. The non-finite screens (IFP-5) do not cover the
  multipliers.
- **(iv) Same bits at trial and commit.** The trial's `s + α ds` and the commit's are the same
  expression; their bitwise equality under contraction is `contracts/ipm-floating-point.md` IFP-3
  (re-anchored here: IG:823, IS:6401).

**Reused merged results.** `IpmStepRules.ftbAlpha`, `ftb_keeps_positive` (the `step`, `exit` and
`trial_slack_pos` cases), `block_min_safe` (the blockwise form), and `ftbAlpha_le_one`.

**Not covered.**
- The elastic pairs `(n, p, z_n, z_p)` of a nested phase. Their caps join `Smax`/`Lmax`
  (IG:1031-1034), but their own commit (`apply_elastic_step`) and re-centre are not modelled.
- The bound distance `d` under the proximal restoration's prox term.
- The far-slack multiplier recovery (BM:153-162). It changes `dλ` BEFORE the caps (IS:5460, then
  :5584), so it is covered implicitly.
- Rule 0 and rule 1.
- The equality multipliers (free sign; `IpmStepRules.eqmult_sign_unprotected`).

---

## (c) Tested point and committed point: the commit is `post(trial)`

**Reformulated (decided 2026-12-17).** The statement neither restricts the path set nor folds the
post-processing into the trial. The committed point is `post` of the tested point, where
`post = relax ∘ clamp`:
- `clamp`: the κ_Σ clamps of `apply_bound_dual_step` (IS:6450-6453);
- then `relax`: `relax_tiny_slacks` under `slack_reset_rule = 2`, outside a nested phase, for
  `alpha > 0` (IS:6480-6496).

The measures the filter reads are equal in θ; in φ_μ the committed value is at most the tested one.

### Code facts

- **C1. What the test reads.** `modern_eval_trial_point` (IG:811-891):
  - forms `XSL2 = XSL + alpha*DXSL` (IG:823);
  - evaluates `f` and `c` at `x` with NO multipliers (`no_multipliers()`, IG:827-830);
  - completes the inequality residual as `g + S − relax` (rule 2, IG:866-867);
  - `θ = ‖RHS2 constraint block‖₁` (IG:890);
  - `φ_μ = ptest + btest`, with `btest = −μ Σ log S` plus the bound barrier at `x` (IG:870-879).

  Inside a nested phase it also reads the elastic `n, p` at `alpha·primal_fraction`
  (IG:836-838, 881-888). **The measures read `(x, s)` (and, nested, `n, p`), the barrier parameter
  `μ = step_mu`, and the relaxation vector — never `y`, `λ_I` or `z`.** [R]
- **C2. The tested vector and the committed vector differ in the multiplier blocks.**
  - Commit: `XSL += alpha*DXSL` (IS:6401), then, under the undamped key, `λ_I := λ_I + DXSL.iq`
    (IS:6402-6404).
  - `XSL2` carries `λ_I + alpha·α^z dλ_I`; the committed point carries `λ_I + α^z dλ_I`.
  - `z` is not in `XSL2`; it is committed as `z + α^z dz` (IS:6407-6412).
  - The x, s and y blocks are the same expression (IFP-3).
  - Then `post`: the clamp, then relax. [R]
- **C3. Units.** `DXSL`'s x, s and y blocks were scaled by `α^max = Smax`, and its λ_I block by
  `α^z = Lmax` (IG:1049-1055). The ladder's `alpha` is relative.
  - The absolute step is `α = alpha·α^max` (IG:1186-1214: the rung `a_max·alpha`, the first trial
    `a_max`).
  - The merged `Commit`'s rung `αtop x · r^j` is this absolute α, with `αtop = α^max` and
    `r = 1/backtrack_divisor`.
  - The code's `alpha = r^j` is exact for `divisor = 2^k` (IFP-1). [R]
- **C4. Paths from the test to the commit.** Each path is listed with what is committed. Between the
  ladder's verdict and the commit, nothing writes `DXSL`, `alpha`, `alphap` or `alphad` except the
  recovery dispatch (grep of IS:5619-6401). [R]

| Path | Test | Committed point | Anchors |
|---|---|---|---|
| ladder accept | filter test on `XSL2(alpha)` | `post(trial(alpha))` | IG:1287-1291; IS:6401 |
| early SOC accept | filter test on `XSL + 1·dxsl_soc`, with its own caps and `dz` | `DXSL := dxsl_soc`, `alpha := 1` (`commit_recovered_step`), then `post` | IG:1318-1329, 1758-1764, 1793-1805, 1572-1580 |
| capped step after a rollback | ladder on `step_cap·DXSL` | `post(trial)` on the same direction | IS:5574-5598 |
| tiny step (WB06 §3.9) | NONE (evaluated, not tested) | `post(trial(1))`, the merged `NamedExc.tiny` | IG:1263-1271 |
| soft step (WB06 §3.3.2) | R-3 on `XSL + DXSL` with `z + β dz`; reads `λ_I`, `z` | `post(trial(1))`; the clamp moves `λ_I`, `z` after R-3 (finding F1) | IS:6049-6072, 2229-2235, 2266, 2304-2318 |
| watchdog relaxed step | none (off by default) | `post(trial(1))`, the merged `NamedExc.relax` | IS:5969-5979 |
| nested return | outer return test on `(x_R, s_R)` at the stashed μ (filter + acceptable-to-entry) | `(x_R, s_R)` with multipliers re-anchored (B2.5/B3.5), the merged `Commit.restore` with `y = reanchor(x_R, s_R)` | IS:4255-4294, 2136-2150, 1926-2043; IG:2756-2794 |
| restoration entry, re-centre, never-commit exits, eval-error fallback | — | `alpha = 0`: point unchanged, multipliers clamped (`post` with a zero step) | IS:5739-5942, 6007, 6019, 6078-6115 |
| non-finite rollback | — | an earlier committed `XSL`, `z`; `slack_relaxation_` restored with them at the pin (finding F3: not restored at `d1b883faf`, a defect, fixed in `62980eda2`) | IS:3953-3962, 6374-6383 |
| watchdog revert | — | the snapshot `XSL`, `z` (taken at IG:1959-1961), then `alpha = 0`: `post` with a zero step; `slack_relaxation_` restored with them at the pin (finding F3, widened 2026-12-17: not restored at `d1b883faf`, a defect, fixed in `15df022b0`) | IG:1997-2006 |
| watchdog cancel | — | the snapshot `XSL`, `z`, before a restoration entry; `slack_relaxation_` restored with them at the pin (finding F3, widened 2026-12-17: as the revert, fixed in `15df022b0`) | IG:2024-2027; IS:4728, 5781, 5889 |
| return-best, stop stash | — | terminal, not a commit | B1.6 |

- **C5. What `post` does.** [R; I for the consequences]
  - `clamp` changes only `λ_I`, `z` (and, nested, `z_n`, `z_p`).
  - `relax` changes only `s` and the relaxation vector `r`, by the same amount per row:
    `r_i += s_i' − s_i` (BM:120-121). So `g + s − r` is unchanged.
  - For `0 < s_i < s_min`, `s_i' > s_i`: both arguments of the `min` exceed `s_i`.
  - The clamp runs BEFORE relax (IS:6452 then :6449). So `λ_I` lies in the clamp interval at the
    pre-relax `s`, and `z` in its interval at `d` (which relax does not move).
- **C6. Which φ_μ.** Write `v = s − r` for the slack VALUE, so the row is `g + v` and the barrier
  argument is `v + r`. Relax moves `r` (the slack's bound is `−r`), so it **changes the barrier
  problem**.
  - **Tested side:** `φ_μ^{r}(x, v) = f − μ Σ log(v + r) + (bound terms)`, at the old `r`.
  - **Committed side:** the same `(x, v)` under `φ_μ^{r'}`, with `r' ≥ r`. This is the φ the next
    iteration's current measure reads: the top re-evaluates with the stored `s' = v + r'`
    (IS:4069-4070 and the governor's `barrier_objective`, IG:3189).
  - For EVERY point: `φ_μ^{r'} ≤ φ_μ^{r}`, with θ equal.
  - **Filter entries are not re-measured** (no acceptance call after IS:6494; only a μ-event or a
    clear resets the filter). An entry stored before a relaxation over-states its point's φ in the
    new problem. The stored filter is MORE permissive than the re-measured one, and the merged
    filter invariants, which assume one measure per μ-phase, do not hold across a relaxation.
    **Finding F5** (recorded under "Findings" below): a RULE-LEVEL scenario at the shipped constants
    (`γ_φ = 1e-8`, `γ_θ = 1e-5`, filter_acceptance.h:17-20) lets a re-measured earlier iterate pass
    its own stored entry.
  - Only the θ coordinate of a stored entry stays exact.

### Statements (proposed module `GlobalizationProofs/IpmV021Conform.lean`, namespace `GlobalizationProofs.IpmDriverV021.Conform`)

**PROVED, REVIEWED 2026-12-17** (module `GlobalizationProofs/IpmV021Conform.lean`, namespace
`GlobalizationProofs.IpmDriverV021.Conform`):
- post lemmas: `post_x`, `post_theta`, `post_phi_le`, `post_z_mem`, `post_lam_mem_pre`,
  `post_s_pos` (with `post_xsr_of_no_relax`);
- (c) proper: `stepped_eq_tested_xs`, `commit_conform`, `commit_conform_eq`;
- `ipmLS` (with `ipmMeas`), `ipmLS_rung_conform`, `ipmLS_rung_conform_eq`;
- `tiny_conform`; `soc_conform` (with the instance `ipmSoc`); `restore_conform`;
- `relax_stales_filter` (RULE-LEVEL countermodel);
- between relaxations: `RelaxFires`, `not_relaxFires_iff`, `post_eq_clamp_of_no_relax`,
  `clampLS_rung_eq`, `stretch_clamp_only`, `stretch_r_const`;
- tail after the last relaxation: `RelaxFin` (unbounded form), `relaxFin_hlast`,
  `tail_clamp_only`, `tail_ladder_is_trial`, `tail_clamp_only_of_relaxFin`,
  `tail_ladder_is_trial_of_relaxFin` (conditional on H-RELAX-FIN); `relaxFin_bounded_trivial` and
  `relaxFin_window` are retired with the bounded form;
- rule-6 witness: `cw_eq`, `cw_strict`, `cw_run` (with `cwRun_commit`, `cwRun_pre_r`);
- added 2026-12-17 (review fix round): the tail as a run of the merged relations, `testLS`,
  `test_trialM`, `test_reads`, `CodeLadder`, `CodeLadderK`, `tail_lrun`, `tail_lrunA7`,
  `tail_lrunGated`, and the schemas applied to them, `tail_no_cycle`, `tail_theorem1`,
  `tail_theta_tendsto`, `tail_no_cycle_A7`, `tail_theorem1_A7`, `tail_theta_tendsto_A7`,
  `tail_no_cycle_gated`, `tail_theorem1_gated`, `tail_theta_tendsto_gated` (conditional schemas;
  see the F5 decision below); rule-6 witnesses `tailWitness` (degenerate) and `tailWitnessExp`
  (non-degenerate, added 2026-12-17 after the scoped re-review, REVIEWED 2026-12-17).

```lean
/-- The iterate: primal `x`, slacks `s`, equality multipliers `y`, slack multipliers `lam`, bound
multipliers `z`, and the relaxation vector `r` (problem data the measures read; moved only by
`relax`). -/
structure Pt (n m p q : ℕ) where
  x : Fin n → ℝ
  s : Fin m → ℝ
  y : Fin p → ℝ
  lam : Fin m → ℝ
  z : Fin q → ℝ
  r : Fin m → ℝ
structure Dir (n m p q : ℕ) where
  dx : Fin n → ℝ
  ds : Fin m → ℝ
  dy : Fin p → ℝ
  dlam : Fin m → ℝ
  dz : Fin q → ℝ

/-- The code's TESTED vector `XSL2` at relative `alpha` (IG:823): x, s, y at `alpha·αmax`,
`lam` damped at `alpha·αz`, `z` unchanged. -/
def tested (αmax αz alpha : ℝ) (P : Pt n m p q) (d : Dir n m p q) : Pt n m p q :=
  ⟨P.x + (alpha * αmax) • d.dx, P.s + (alpha * αmax) • d.ds, P.y + (alpha * αmax) • d.dy,
   P.lam + (alpha * αz) • d.dlam, P.z, P.r⟩
/-- The code's vector BEFORE `post` (IS:6401-6412): `lam`, `z` undamped at `αz` when `alpha > 0`. -/
def stepped (αmax αz alpha : ℝ) (P : Pt n m p q) (d : Dir n m p q) : Pt n m p q :=
  ⟨P.x + (alpha * αmax) • d.dx, P.s + (alpha * αmax) • d.ds, P.y + (alpha * αmax) • d.dy,
   P.lam + (if 0 < alpha then αz else 0) • d.dlam, P.z + (if 0 < alpha then αz else 0) • d.dz, P.r⟩

/-- `post = relax ∘ clamp` (C5). `dist` gives the bound distances at a point (the new `x`). -/
noncomputable def clampOp (κ μc : ℝ) (dist : Pt n m p q → Fin q → ℝ) (P : Pt n m p q) : Pt n m p q :=
  { P with lam := fun i => Positivity.kSigmaClamp κ μc (P.s i) (P.lam i),
           z := fun k => Positivity.kSigmaClamp κ μc (dist P k) (P.z k) }
noncomputable def relaxOp (on : Bool) (μ smin mv : ℝ) (P : Pt n m p q) : Pt n m p q :=
  if on then
    let s' := fun i => Positivity.relaxSlack μ (P.lam i) smin mv (P.s i)
    { P with s := s', r := fun i => P.r i + (s' i - P.s i) }
  else P
noncomputable def post (κ μc μ smin mv : ℝ) (on : Bool) (dist : Pt n m p q → Fin q → ℝ) :=
  relaxOp on μ smin mv ∘ clampOp κ μc dist

/-- The measures the filter reads (C1): `θ = Σ|c_eq| + Σ|g + s − r|`, and
`φ_μ = f(x) − μ Σ log s + B_μ(x)`, with the stored `s = v + r` as the barrier argument.
`c`, `g`, `f`, `B` are fixed functions of `x`. -/
noncomputable def theta (ceq : (Fin n → ℝ) → Fin p' → ℝ) (g : (Fin n → ℝ) → Fin m → ℝ)
    (P : Pt n m p q) : ℝ := ∑ j, |ceq P.x j| + ∑ i, |g P.x i + P.s i - P.r i|
noncomputable def phi (f B : (Fin n → ℝ) → ℝ) (μ : ℝ) (P : Pt n m p q) : ℝ :=
  f P.x - μ * ∑ i, Real.log (P.s i) + B P.x

-- What `post` does (the list approved 2026-12-17):
theorem post_x : (post κ μc μ smin mv on dist P).x = P.x
theorem post_theta : theta ceq g (post κ μc μ smin mv on dist P) = theta ceq g P
theorem post_phi_le (hμ : 0 ≤ μ) (hs : Positivity.PosV P.s) (hmv : 0 < mv) :
    phi f B μ (post κ μc μ smin mv on dist P) ≤ phi f B μ P
theorem post_z_mem (hκ : 1 ≤ κ) (hμc : 0 < μc) (hd : ∀ k, 0 < dist P k) (k : Fin q) :
    μc / (κ * dist P k) ≤ (post κ μc μ smin mv on dist P).z k ∧
      (post κ μc μ smin mv on dist P).z k ≤ κ * μc / dist P k
/-- `lam` is in its interval at the PRE-relax slack (C5; finding F6). -/
theorem post_lam_mem_pre (hκ : 1 ≤ κ) (hμc : 0 < μc) (hs : Positivity.PosV P.s) (i : Fin m) :
    μc / (κ * P.s i) ≤ (post κ μc μ smin mv on dist P).lam i ∧
      (post κ μc μ smin mv on dist P).lam i ≤ κ * μc / P.s i
theorem post_s_pos (hs : Positivity.PosV P.s) (hsmin : 0 < smin) (hmv : 0 < mv) :
    Positivity.PosV (post κ μc μ smin mv on dist P).s

-- (c) proper:
/-- The tested and stepped vectors agree on `x`, `s`, `y`, `r`; they differ only in `lam`, `z`. -/
theorem stepped_eq_tested_xs : (stepped αmax αz alpha P d).x = (tested αmax αz alpha P d).x ∧
    (stepped αmax αz alpha P d).s = (tested αmax αz alpha P d).s ∧
    (stepped αmax αz alpha P d).r = (tested αmax αz alpha P d).r
/-- **(c)** The committed point is `post` of the tested step. Its θ equals the tested θ, and its
φ_μ is at most the tested φ_μ: the tested side at the old relaxation `r`, the committed side at the
committed `r' ≥ r` (C6). -/
theorem commit_conform (hμ : 0 ≤ μ) (hs : Positivity.PosV (tested αmax αz alpha P d).s)
    (hmv : 0 < mv) :
    let C := post κ μc μ smin mv on dist (stepped αmax αz alpha P d)
    C.x = (tested αmax αz alpha P d).x ∧
    theta ceq g C = theta ceq g (tested αmax αz alpha P d) ∧
    phi f B μ C ≤ phi f B μ (tested αmax αz alpha P d)
/-- Equality on the no-relax branch (`on = false`, or no slack below `smin`): `post` is the clamp
alone, and both measures are exactly the tested ones. -/
theorem commit_conform_eq (hno : on = false ∨ ∀ i, smin ≤ (stepped αmax αz alpha P d).s i) :
    theta ceq g (post …) = theta ceq g (tested …) ∧ phi f B μ (post …) = phi f B μ (tested …)

/-- The concrete `D.trial` of the merged model. Absolute α, `αtop = αmax`, relative `α / αmax P`. -/
noncomputable def ipmLS (meas : Pt n m p q → Meas) (model : Pt n m p q → ℝ → ℝ)
    (dir : Pt n m p q → Dir n m p q) (αmax αz : Pt n m p q → ℝ) (postP : Pt n m p q → Pt n m p q) :
    LSData (Pt n m p q) where
  meas := meas
  trial P α := postP (stepped (αmax P) (αz P) (α / αmax P) P (dir P))
  model := model
/-- What the merged `Commit`/`CommitS` read at a rung (`D.meas (D.trial x α)`) against what the
code's test read (`meas (tested …)`): θ is equal, and φ is at most the tested value. Equality holds
on the no-relax branch. -/
theorem ipmLS_rung_conform (hαmax : 0 < αmax P) …
/-- Tiny step: `NamedExc.tiny`'s target `D.trial x (αtop x)` is the code's `alpha = 1` commit. -/
theorem tiny_conform (hαmax : 0 < αmax P) :
    (ipmLS meas model dir αmax αz postP).trial P (αmax P) =
      postP (stepped (αmax P) (αz P) 1 P (dir P))
/-- SOC: `S.pt P p := postP (stepped (αsoc P p) (αzsoc P p) 1 P (dsoc P p))` gives the same
conformance at the corrected point. -/
theorem soc_conform …
/-- Nested return: re-anchoring changes only `y`, `lam`, `z`, so the outer test's measures at
`(x_R, s_R)` are the committed point's (`Commit.restore`'s `hm`, `hp` read the tested values). -/
theorem restore_conform (hre : ∀ Q, (reanchor Q).x = Q.x ∧ (reanchor Q).s = Q.s ∧ (reanchor Q).r = Q.r) :
    theta ceq g (reanchor Q) = theta ceq g Q ∧ phi f B μ (reanchor Q) = phi f B μ Q
/-- RULE-LEVEL countermodel (finding F5): one relax step makes a stored filter entry over-state its
own point's φ by more than the margin, so a re-measured earlier point passes its own entry. -/
theorem relax_stales_filter : ∃ …, (θ unchanged) ∧ phi f B μ (relaxOp true μ smin mv P) <
    phi f B μ P - γφ * theta ceq g P
```

The filter argument needs exactly `commit_conform`:
- T1 (i)'s "the committed pair is admissible" transfers from the tested pair, because θ is equal
  and φ is not larger, and the filter's forbidden regions are up-closed;
- the h-type augmentation reads the CURRENT point's pair, which is the committed one at the next
  iteration.

What it does NOT give is a single fixed measure for the whole μ-phase (C6, F5).

**Decision on F5, 2026-12-17 (option (C) for v0.2.1; no code change).**
- **The filter theorems are stated BETWEEN relaxations.** On a stretch of commits with no relaxation
  and no commit from a restored point carrying a different `r` (F3, fixed code), `r` is constant,
  so `D.meas` is one fixed measure. The merged T1, no-cycle and A-7 statements apply
  verbatim to the run restricted to that stretch, through `ipmLS`.
- **The convergence schemas are stated on the TAIL after the last relaxation**, under an explicit
  hypothesis:

  ```lean
  /-- H-RELAX-FIN. [EMPIRICAL] Finitely many relaxations in the final, unbounded barrier phase
  (from `a`). The code does NOT enforce it: no counter, no cap. -/
  def RelaxFin (relaxAt : ℕ → Prop) (a : ℕ) : Prop := ∃ K, ∀ k, a ≤ k → relaxAt k → k < K
  ```

  Amended 2026-12-17: the bounded form was vacuous.

  Given `RelaxFin`, every commit of the tail from `K` is the clamp-only post and `r` is constant
  (`tail_clamp_only`). That alone applies no merged schema. **The tail schemas (added 2026-12-17,
  in the review fix round)** make the tail a run of a merged relation and APPLY the schemas to it,
  under three further premises, each an explicit hypothesis:
  - (i) **H-MU-FIN** (`hμfix : ∀ k, K ≤ k → μs k = μ`): one μ from `K` on. In the code this needs
    finitely many μ-events and finitely many nested entries and returns. (a) does not give it: it
    bounds the reductions per phase and per episode, not the number of returning episodes (A7).
    `RelaxFin` presupposes a final phase; H-MU-FIN states that one exists.
  - (ii) **H-TAIL-LADDER**: every commit from `K` on is a ladder accept (no SOC accept, tiny step,
    watchdog relax/revert/cancel, soft step, rollback, nested entry or return from `K` on). It is
    the shape of `hpath`; commits before `K` are unconstrained.
  - (iii) **H-C-PATHS**: the code's verdicts at each rung are the merged acceptance tests READ AT
    THE TESTED POINT (`testLS`), and the filter moves as the relation says (`CodeLadder` for the
    plain rule, `CodeLadderK` for the A-7 and stricter rules).

  The verdicts transfer from the tested point to the committed one by `clampLS_rung_eq`
  (`test_trialM`, `test_reads`). Proved (all conditional schemas, REVIEWED 2026-12-17):
  - the runs: `tail_lrun` (an `LRun` of `IpmV021.Commit`), `tail_lrunA7` (an `LRunA7`, the code's
    default A-7 update), `tail_lrunGated` (an `LRunGated`, the update under
    `ipm.filter_augment_above_theta_min`), each over the clamp-only `ipmLS` at `μ`, all labels
    `none`, the shifted tail `⟨pts (i + K), F (i + K)⟩`;
  - the schemas applied: `tail_no_cycle` (`v021_no_cycle`), `tail_theorem1`
    (`WB_theorem1_from`, from `K + 1`; needs only `F_0 ⊆ F K`), `tail_theta_tendsto`
    (`v021_theta_tendsto`; needs `F K = F_0`, i.e. `K` right after a filter reset);
    `tail_no_cycle_A7` (`v021A_no_cycle`), `tail_theorem1_A7` (`ptRun_theta_tendsto` through
    `commitA7_none_ptStep`), `tail_theta_tendsto_A7` (`v021A_theta_tendsto`);
    `tail_no_cycle_gated` (`v021G_no_cycle`), `tail_theorem1_gated` (`ptRun_theta_tendsto` through
    `commitK_none_ptStep`), `tail_theta_tendsto_gated` (`v021G_theta_tendsto`).
  - NOT instantiated: `v021S_*` with SOC accepts on the tail (a ladder-only tail is an `LRunS` by
    `lrun_toS`, with the conclusions above; SOC accepts additionally need an SOC row of H-C-PATHS,
    the corrected point's verdict read at its tested measures with no relaxation, and SOC
    constructors in the builders); the Theorem 2 forms (`v021A_theorem2`, `v021G_theorem2`,
    `v021S_theorem2`), which are stated at `αtop ≡ 1` on a `CritData`: applying them additionally
    needs the tail data in `α/α_max` units (where W&B05 (9) carries `δ·α_max^{1−s_φ}`), a
    `CritData` over it, `FilterInit` at `K`, and their IL rows on the tail.

  Signatures (shared hypotheses; `D := ipmLS (ipmMeas ceq g f B μ) model dir αmax αz
  (post κ μ μ (sminOf μ) mv false dist)`, `Dt k := testLS (ipmMeas ceq g f B (μs k)) model dir
  αmax αz`):

  ```lean
  theorem tail_lrun (hαmax : ∀ x, 0 < αmax x) (hμfix : ∀ k, K ≤ k → μs k = μ)
      (hpath : ∀ k, K ≤ k → CodeLadder P η r (Dt k) αmax αz αmin dir (pts k) (F k) (F (k + 1))
        (pre k))
      (hcommit : ∀ k, K ≤ k →
        pts (k + 1) = post κ (μs k) (μs k) (sminOf (μs k)) mv on dist (pre k))
      (hlast : ∀ k, K ≤ k → ¬ RelaxFires on (sminOf (μs k)) (pre k))
      (ExcOK : Exc → FSt (Pt n m p q) → FSt (Pt n m p q) → Prop) :
      LRun P η D r αmax αmin ExcOK (fun _ => none) (fun i => ⟨pts (i + K), F (i + K)⟩)
  theorem tail_no_cycle (hη : 0 < η) (hr0 : 0 < r) (hαmax) (hμfix) (hpath) (hcommit) (hlast)
      (hL4 : ∀ k, K ≤ k → theta ceq g (pts k) = 0 → ∀ α, 0 < α → model (pts k) α < 0) :
      ¬ ∃ K' per, 0 < per ∧ ∀ k ≥ K',
        (ipmMeas ceq g f B μ (pts (k + per))).pair = (ipmMeas ceq g f B μ (pts k)).pair
  theorem tail_theorem1 (hη) (hr0) (hαmax) (hμfix) (hpath) (hcommit) (hlast)
      (hF0 : P.F0 ⊆ F K) (hM : 0 < M) (hlin : ∀ x α, model x α = α * s x)
      (hbdd : ∃ L, ∀ k, K ≤ k → L ≤ phi f B μ (pts k)) (hslope : ∀ k, K ≤ k → |s (pts k)| ≤ M) :
      Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0)
  theorem tail_theta_tendsto … (h0 : F K = P.F0 ∧ theta ceq g (pts K) < P.θmax) … :
      Tendsto (fun k => theta ceq g (pts k)) atTop (𝓝 0)
  -- A-7 and stricter forms: `hpath` with `CodeLadderK P η θmin r S (Dt k) (A7Keep P η (Dt k))`
  -- (resp. `CaseIKeep P η (Dt k) θmin`), plus
  -- `hev : ∀ P Q, P.x = Q.x → P.s = Q.s → P.r = Q.r → (S.ev P ↔ S.ev Q)` and, for the schemas,
  -- `hθmin : 0 ≤ θmin`:
  theorem tail_lrunA7 … : LRunA7 P η D θmin r αmax αmin S ExcOK (fun _ => none) (fun i => …)
  theorem tail_lrunGated … : LRunGated P η D θmin r αmax αmin S ExcOK (fun _ => none) (fun i => …)
  theorem tail_no_cycle_A7, tail_no_cycle_gated     -- conclusion as tail_no_cycle
  theorem tail_theorem1_A7, tail_theorem1_gated     -- conclusion as tail_theorem1
  theorem tail_theta_tendsto_A7, tail_theta_tendsto_gated -- conclusion as tail_theta_tendsto
  ```

  Rule-6 witness `tailWitness` (DEGENERATE in the direction: a stationary feasible point, every
  tail commit an h-type accept at the first rung): every new hypothesis holds from `K = 1`, the
  A-7 and stricter runs exist, and `tail_theorem1` applies with all its hypotheses. Not
  exercised: an f-type accept, a rejected rung, an A-7 keep, a nonzero step; IL4 fails there, so
  `tail_no_cycle*` are not instantiated by it (consistently: the constant run is periodic).

  Rule-6 witness `tailWitnessExp` (non-degenerate; added 2026-12-17 after the scoped re-review,
  REVIEWED 2026-12-17): `n = 1`, `m = p = q = 0` (no relaxation can fire), `f(x) = e^{−x}`, `B = 0`,
  `dx = 1`, `α^max = α^z = 1`, the linear model `α·s(x)` with `s(x) = −e^{−x}`, `η = r = 1/2`,
  `θ_min = 1`; the run `x_k = k` from `K = 0`, the filter `F_0` throughout. Rung 0 is an f-type
  accept at every iterate ((20): `e^{−1} ≤ 1 − η`), both keep tests hold, θ = 0, IL4 holds, and
  the pairs `(0, e^{−k})` are pairwise distinct. All nine schemas are instantiated:
  `tail_no_cycle`, `tail_theta_tendsto`, `tail_theorem1` and their `_A7`, `_gated` forms
  (`tailWitnessExp_hyps`, `tailWitnessExp_nondeg`, `tailWitnessExp`). Not exercised: an h-type
  accept and a filter augmentation, a rejected rung and the `α_min` test, a relaxation, a nonzero
  θ (the `θ → 0` conclusions are trivial on this run), the SOC and an evaluability rejection,
  multipliers, the barrier term, a commit before the tail, exception commits.
- **Ipopt comparison.** The comparison with Ipopt (`IpIpoptAlg.cpp` `AcceptTrialPoint`,
  `IpIpoptCalculatedQuantities.cpp` `CalculateSafeSlack`) was made from its source; files and
  functions are cited, no text is copied.
  - Ipopt adjusts the bounds when it accepts a trial, and it does NOT reset or re-measure its filter.
    Not resetting is therefore the published practice.
  - The difference is where the safe slack is computed. Ipopt computes it inside the trial slack
    itself, so its trial barrier objective already contains the adjustment, and tested = committed
    holds there.
  - hven applies the adjustment AFTER the test (IS:6480-6496), which is why (c) reads `post(trial)`.
- **Registered for v0.2.4, evidence first.** (A) a filter reset at a relaxation, versus applying the
  relaxation at the trial point as Ipopt does; and a relaxation counter, so that H-RELAX-FIN can be
  observed. Moving the relaxation to the trial point would also make the clamp act on the relaxed
  slack, which removes F2's ordering issue and F6.

**Annotation.** [provable] for every theorem above (`post_*`, `commit_conform*`, `ipmLS_*`,
`tiny_conform`, `soc_conform`, `restore_conform`, and `relax_stales_filter`, which is RULE-LEVEL).
[empirical] for the code transcription H-C-PATHS: "C4's table is every path to the commit under the
covered settings, and C1 is every read of the measures". It is a row of
`contracts/ipm-driver-v021-hypotheses.md` (added 2026-12-17), checked by grep here. A test-build
TRACE hashes `(x, s, r)` at IG:823 for the accepted rung and at IS:6496. The tail schemas also
read H-MU-FIN and H-TAIL-LADDER, [empirical], rows of the same sheet.

**Covered option settings.** The default search (header table), plus:
- `watchdog` on, which adds the `relax`/`revert` exceptions already in `NamedExc`;
- `restoration_mode` `kOff`: no nested return and no soft step;
- `ipm.slack_multiplier_clamp` or `ipm.undamped_bound_multiplier_step` off, which changes only the
  multiplier blocks and not the conformance. `stepped` hard-codes the undamped key: with it off the
  commit is not `post (stepped …)` (the damped multipliers, IS:6398-6410, 6452). It differs only
  in `λ_I` and `z`. The relaxation does read `λ_I` (its target is `μ/λ`), so a relaxed commit's
  `s` and `r` can differ; the measure statements are unchanged because `post_theta` and
  `post_phi_le` do not depend on `λ` (corrected 2026-12-17: the earlier text said no measure
  reads `λ_I`, which overlooked the relaxation). The tail schemas assume the undamped key ON:
  `CodeLadder` and `CodeLadderK` require `pre = stepped …`.

The relax branch exists only under rule 2. NOT covered: `ipm.line_search_alpha_min` off (the
v0.2.0 untested-step commit, IS:5932-5935) and the classic merit path.

**Disclosed exceptions (no conformance claimed).**
- **Tiny step.** Untested by design (WB06 §3.9). Its point is `D.trial x (αtop x)`, exactly as
  `NamedExc.tiny` states.
- **Soft step (finding F1, a DISCLOSED FACT, decided 2026-12-17).** R-3 reads `λ_I` and `z + β dz`, and the
  κ_Σ clamp follows R-3 in the WB06/Ipopt order. So the committed multipliers equal the tested ones
  only where the clamp does not bind. `(x, s)` conform as on a ladder accept. The merged
  `NamedExc.soft` predicate stays free.
  - **Finding F4** (defect at `d1b883faf`, fixed in `59a035b63`; confirmed against Ipopt's
    `TrySoftRestoStep`, which reads the updated μ): at `d1b883faf` R-3 was called with `eval_mu`,
    the pre-update μ, while the step and the ladder use `step_mu`. At the pin `907091f84` it is
    called with `soft_mu` (IS:6055-6064): `step_mu` under `ipm.line_search_alpha_min` with the
    monotone governor (the default search), 0 in a free mode, `eval_mu` off the key.
- **Commits from a restored point (finding F3; widened 2026-12-17).** The non-finite rollback
  (IS:3953-3957), the watchdog revert (IG:1997-2004) and the watchdog cancel (IG:2024-2026)
  restore `XSL`, `z` from a snapshot but not `r`. The restored point's θ is then measured against
  the advanced `r`. A defect at `d1b883faf` on all three paths, fixed in `62980eda2` (rollback)
  and `15df022b0` (watchdog revert/cancel); fixed at the pin `907091f84` (IS:3958-3962,
  IG:2006, 2027). **The Lean model is of the FIXED code, the pinned one:** each of these
  commits restores `r`, so when a relaxation fired since the snapshot it changes `r` without
  `RelaxFires`, and it ENDS a stretch. `stretch_clamp_only`,
  `stretch_r_const`, `tail_clamp_only` and their `_of_relaxFin` forms take `hcommit` and `hpre`
  on the window (or the tail) only, and `hpre` (`(pre k).r = (pts k).r`) fails at such a commit.
  Design choice (2026-12-17): the stretch event is "`r` changes at a commit", carried by `hpre`
  restricted to the window, rather than a second event predicate beside `RelaxFires`; `post`
  itself moves `r` only through `RelaxFires`, so `hno` and `hpre` together are exactly "`r` does
  not change".

**Rule 6 witness plan** (`conformWitness`, `n = m = 1`, `p = p' = q = 0`):
- `g(x) = x − 1`, `f(x) = x²`, `B = 0`, `μ = 1`, `κ = 10`, `μc = 1`, `smin = 1`, `mv = 1/4`.
- `P = ⟨x = 0, s = 2, lam = 1, r = 0⟩`, direction `dx = 1`, `ds = −2`, `dlam = −1`,
  `αmax = 1/2`, `αz = 1/2`, `alpha = 1/2`.
- Tested: `x = 1/4`, `s = 3/2`, `lam = 3/4`. Stepped: `lam = 1/2` (the multipliers DIFFER). The
  clamp interval at `s = 3/2` is `[1/15, 20/3]`, so `lam` is kept. No relax (`s ≥ smin`).
- `commit_conform_eq` holds with both measures equal.
- A second instance with `s` driven to `1/2 < smin` fires relax: `s' = min(max(1/lam, 1), 3/4)`. θ is
  equal and φ falls by `log(s'/s)`, which exercises the strict branch.

NOT exercised: the nested elastic blocks, the SOC instance at `p ≥ 2`, a binding clamp, and
`relax_stales_filter`'s scenario at the shipped constants. The last is a separate RULE-LEVEL
countermodel, with the shipped-scale numbers in finding F5.

**Rule 7 gaps** (in every docstring that cites code).
- **IFP-3.** The trial's and the commit's `x + fl(alpha·DXSL)` are the same expression, but under
  `-ffast-math` contraction their bits are not guaranteed equal in Release
  (`contracts/ipm-floating-point.md` IFP-3, re-anchored to IG:823 / IS:6401).
- **The absolute α.** The model's `α·d` is the code's `fl(alpha·fl(α^max·d))`.
- **Relax's θ identity.** It holds in ℝ. In IEEE, `r += target − S` then `g + S − r` round
  differently.
- **φ's `log`** is `std::log`.
- **The filter test's margins are FP** (IFP-12).

**Reused merged results.** `LSData`, `Commit`, `LRun`, `NamedExc`, `v021_no_cycle`,
`v021_theta_tendsto`, `WB_theorem1_from`, `commit_none_ref`, `filterRef_mono`,
`filterRef_lands_admissible` (IpmV021Commit); `CommitS`, `SocRule`, `PtStep`,
`ptRun_theta_tendsto`, `ptStep_lands_admissible` (IpmV021Soc, IpmLineSearchTermination); the A-7
and stricter relations with `AccG`, `A7Keep`, `CaseIKeep`, `commitA7_iff_commitK`,
`commitA7_none_ptStep`, `commitK_none_ptStep`, `keepBetween_caseI`, `v021A_no_cycle`,
`v021A_theta_tendsto`, `v021G_no_cycle`, `v021G_theta_tendsto` (IpmV021A7, IpmV021Gated). They
are instantiated with `ipmLS` on the tail only, under the tail premises above (`tail_lrun`,
`tail_lrunA7`, `tail_lrunGated`).

**Not covered.**
- The `current` measures recomputed at the next iteration top, beyond C6.
- The nested phase's own filter, and its measures over `(x, s, n, p)`. The structure is the same
  with `ps` extended, [I] from IG:836-838 and IS:6461-6471, and is not stated.
- The SOC direction itself.
- Any statement over a μ-event, which changes the problem (filter reset, A-3.2).

---

## Review fix round (2026-12-17): statement changes

Every change to a statement of this note's Lean modules in the review fix round of 2026-12-17,
as old → new, with the reason. Names are kept; nothing listed here is reviewed.

- `stretch_clamp_only`, `stretch_r_const`: `hcommit : ∀ k, pts (k+1) = post … (pre k)` and
  `hpre : ∀ k, (pre k).r = (pts k).r` → both required on the window only
  (`∀ k, a ≤ k → k < b → …`); `{a b}` moved before them. Why: the all-`k` form excluded SOC
  accepts, nested returns and exception commits outside the window, and in the fixed code
  (finding F3) a commit from a restored point changes `r`; restricted to the window, `hpre`
  makes such a commit end the stretch. Conclusions unchanged; the theorems are stronger.
- `tail_clamp_only`: `hcommit`, `hpre` at every `k` → from `K` on (`∀ k, K ≤ k → …`); `{K}`
  moved before them. Same reasons.
- `tail_ladder_is_trial`: `hcommit` at every `k` → from `K` on; `{K}` moved before it.
- `tail_clamp_only_of_relaxFin`: `hcommit`, `hpre` at every `k` → from `a` on; `{a}` moved.
- `tail_ladder_is_trial_of_relaxFin`: `hcommit` at every `k` → from `a` on; `{a}` moved.
- `PStep` (b): a constructor `stepNC` is added (`ipm.slack_multiplier_clamp` off). `pstep_inv`,
  `prun_inv`, `prun_inv_upto` keep their names and their statement text, and now cover it (they
  are stronger). Why: with the key off (and no bounds) the commit is not a `step` instance.
- Added (b): `prun_inv_revert` and the witnesses `stepNCWitness`, `revertWitness`. Why:
  `PStep.revert` took its target's `Inv` as an unlinked premise.
- Docstrings only (no statement changed): `relax_stales_filter` (what its point stands for; not
  an observed failure; cycling open), `stepped` (it hard-codes the undamped key), (b)'s τ rounding
  gap (ii) (tolerances below about `6.1e-16` AND `barrier_min < 2^-54`), (b)'s and (c)'s covered
  settings, the process wording in the module headers.
- Added (no existing statement changed): the tail schemas `tail_lrun`, `tail_lrunA7`,
  `tail_lrunGated`, `tail_no_cycle`, `tail_theorem1`, `tail_theta_tendsto` and their `_A7`,
  `_gated` forms, with `testLS`, `test_trialM`, `test_reads`, `CodeLadder`, `CodeLadderK` and the
  witness `tailWitness`. Why: the claim that the merged results apply on the tail was prose
  only; it is now a set of instances, under the explicit premises H-MU-FIN, H-TAIL-LADDER and
  H-C-PATHS (`contracts/ipm-driver-v021-hypotheses.md`, added).

Follow-ups after the scoped re-review (2026-12-17; no existing statement changed):
- The F3 fixes are cited by commit: `62980eda2` (the rollback restores `slack_relaxation_`) and
  `15df022b0` (the watchdog revert and cancel restore it), both merged at `1d86e8968`. Every
  other anchor stayed at `d1b883faf` until the re-anchor to `907091f84` (2026-12-17, below).
- Docstrings and sheet only: `stepped` (the reason the measure statements survive the undamped
  key off is that `post_theta` and `post_phi_le` do not depend on `λ`, although the relaxation's
  target `μ/λ` does; the tail schemas assume the key on), `CodeLadder`, `CodeLadderK`, (c)'s
  covered settings, and the H-C-PATHS row (the plain row's evaluability restriction, which was
  only in `CodeLadder`'s docstring, and the undamped key).
- Added: the non-degenerate tail witness `tailWitnessExp_hyps`, `tailWitnessExp_nondeg`,
  `tailWitnessExp` (REVIEWED 2026-12-17). Why: `tailWitness` is degenerate (a zero step, h-type only) and
  does not instantiate `tail_no_cycle*`.

Re-anchor to `907091f84` (2026-12-17; no statement changed): every IS/IG/BM/CTX/REG/MG anchor
was moved from `d1b883faf` to the release candidate `907091f84` through the diff
(`../contracts/README.md`, IPM section, records the classification). What changed in the cited
ranges: the F3 fixes (the rollback, IS:3958-3962; the watchdog revert and cancel, IG:2006, 2027),
the F4 fix (the soft test's `soft_mu`, IS:6055-6064), comments (the stale "default off" ones,
`kSlackMove` a `constexpr` of the same value, BM:100-108) and the key's registry description
(REG:173-177). (a)'s A6 grep, (b)'s B1–B3 write census and (c)'s H-C-PATHS were re-checked over
the diff: no new write of μ, of `s`, `λ_I`, `z`, `d`, or of `DXSL`, `alpha`, `alphap`, `alphad`
between the verdict and the commit; the new writes are of `slack_relaxation_` and its copies
only, which is the F3 fix the Lean model already assumed.

## Findings (2026-12-17)

- **F1.** Soft step: the κ_Σ clamp after R-3 moves the tested multipliers.
  Decided 2026-12-17: a DISCLOSED FACT, in the published order.
- **F2.** `relax_tiny_slacks` writes `s` after the test.
  Decided 2026-12-17: reformulate (c) as `post(trial)`; done above.
- **F3** (at `d1b883faf`; fixed at the pin). The rollback does not restore `slack_relaxation_`. Widened 2026-12-17: neither do the
  watchdog revert (IG:1997) and the watchdog cancel (IG:2024), which restore `XSL` and `z` from
  `snapshot_xsl_` (IG:1959).
  Decided 2026-12-17: a defect at `d1b883faf` on all three paths, fixed in `62980eda2`
  (rollback) and `15df022b0` (watchdog revert/cancel), both merged at `1d86e8968` on
  `v0.2.1-dev`; FIXED at the pin `907091f84`. The Lean statements model the fixed code (the stretch and tail hypotheses are
  restricted to the window; see "Commits from a restored point" under (c)).
- **F4** (at `d1b883faf`; fixed at the pin). The soft test reads `eval_mu`.
  Decided 2026-12-17: a defect at `d1b883faf`, fixed in `59a035b63`; FIXED at the pin `907091f84` (the soft test reads the step's
  barrier parameter under `ipm.line_search_alpha_min`).
- **F5.** Filter entries stored before a relaxation over-state φ in the relaxed problem; the merged
  filter invariants do not hold across a relaxation. `relax_stales_filter`'s point has
  `s = 1/2 < smin = 1`, which no committed point has: `relaxOp` there stands in for some `Δ > 0`
  coming from a later point's relaxation. It is not an observed solve failure; whether a solve can
  cycle through it is open.
  Decided 2026-12-17: option (C), recorded under (c): the filter theorems are stated between relaxations, the
  schemas on the tail under the [EMPIRICAL] H-RELAX-FIN, and the fix is registered for v0.2.4.
  (The first record of F2 gave the φ drop in its scenario as about `8.3e-7`; the correct value is
  `μ·ln(1.8e-12/1e-24) ≈ 2.8e-7`.)
- **F6.** The slack multiplier is clamped against the pre-relax slack, so after relax it can lie
  outside `[μ/(κ_Σ s'), κ_Σ μ/s']`.
  Decided 2026-12-17: keep the order and the disclosure for v0.2.1. The claim is stated at the pre-relax slack
  (`post_lam_mem_pre`), with the exception on relaxed rows; it lasts one iterate, since the next
  commit re-projects. It joins F5's v0.2.4 item.

## Papers

No paper beyond the held copies (WB06, WB05, CZ16) was needed. The comparison with Ipopt under
(c)'s F5 decision (`IpIpoptAlg.cpp` `AcceptTrialPoint`, `IpIpoptCalculatedQuantities.cpp`
`CalculateSafeSlack`) and F4's (`TrySoftRestoStep`) were made from its source; the other
Ipopt facts are cited as the code comments state them.

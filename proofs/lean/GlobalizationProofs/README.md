# GlobalizationProofs: the acceptance core of filter and funnel line searches

Lean 4 (mathlib) formalization of the step-acceptance core shared by filter and funnel
globalization. It was written to settle by proof a design question in hven's interior-point line
search: the audit `docs/notes/2026-12-design-departures-ipm.md` (branch
`mac/design-departures-audit`), entries 29, 30 and 34 and Appendices A.2/A.3. The core is general.
The strategy is a parameter, and nothing is specific to interior-point methods or to hven's
constants, so the same definitions serve an SQP driver and can carry a later global-convergence
development.

Sources (cited by section, equation and lemma; never copied beyond short quotations):
- **W&B05**: Wächter & Biegler, "Line search filter methods for nonlinear programming: motivation
  and global convergence", SIAM J. Optim. 16(1):1–31, 2005.
- **KLV24**: Kiessling, Leyffer & Vanaret, "A unified funnel restoration SQP algorithm",
  arXiv:2409.09208v1, 2024.
- **Uno**, the reference implementation of KLV24 (MIT), commit `a51dab43`. It was read only, never
  built or run.

Further sources for the convergence layer (`FunnelSeq`, `FunnelRate`, `FunnelConvergence`,
`FunnelVariants`, `FilterEvents`):
- **GT10**: Gould & Toint, "Nonlinear programming without a penalty function or a filter", Math.
  Program. 122:155–196, 2010 (the trust-funnel paper; RAL-TR-2007-016), Algorithm 2.1, (2.41).
- **FL02**: Fletcher & Leyffer, "Nonlinear programming without a penalty function", Math. Program.
  91:239–269, 2002, §3.4 and Algorithm 2 (the upper-bound cut `u = max{ĥ, u/10}`).
- The hven design-departure audits, branch `mac/design-departures-audit` @ def47e84a: IPM
  Appendix A.4 and C.2/C.9/C.10/C.11; SQP entry 31 and Appendix B F1/F2.

Uno citations are at commit `a51dab43` (the copy read here); the audits pin Uno at `8a2f5dc`. The
two have not been diffed for the files cited.

Build: `lake build GlobalizationProofs`. Axiom audit: `lake env lean GlobalizationAxioms.lean`.
The output is recorded in `globalization-axioms.txt`. All 104 audited theorems depend only on
`propext`, `Classical.choice` and `Quot.sound`, the same three axioms the QpdProofs audit admits.
The tree contains no `sorry`, no `admit` and no new axioms. Build times are informational
(mathlib from the cache, `nice -n 19`, 3 threads): see the end of this file.

## The model

| Lean | Paper | What is simplified |
|---|---|---|
| `Meas` `(θ, φ)` | W&B05 θ, f (φ_μ in §4.3); KLV24 h, f | only the measures of a point are kept |
| `LSData` (`meas`, `trial x α = x + α d(x)`, `slope = gᵀd`) | W&B05 (5), (10); KLV24 Alg. 4 | `d` and the model slope are given functions, and their computation is not modelled; the slope is arbitrary, so the definitions cover hven's Lagrangian model |
| `Strategy` (`member`, `switching`, `hProgress`, `hUpdate`, `le`) | KLV24 §2.1 "globalization strategy" | Armijo (W&B05 (11), KLV24 (11)) is shared |
| `Strategy.Lawful` | W&B05 step 6 note; KLV24 §2.4.2 | the five laws the invariant needs |
| `FStep` / `HStep` / `Acceptable` | W&B05 steps 4.3–4.4; KLV24 Alg. 2 | — |
| `RefStep` (`f`, `h`, `restore`) | W&B05 Algorithm I; KLV24 Algs. 2+4 | **over-approximation**: any accepted α > 0 counts, and neither backtracking order nor α_min is enforced, so theorems about all `RefStep` runs hold for the published algorithms; restoration is an oracle with the h-type postcondition, required only when θ > 0 (W&B05 Remark 1) |
| `CapStep N r Fb` | hven `generic_line_search` | rungs `r^j` for `j < N`, first acceptance taken; on exhaustion the fallback relation `Fb` decides |
| `commitFb` | hven default (audit entry 29) | moves to the untested `r^N` trial and leaves the state unchanged |
| `FilterParams.strategy openRegion` | W&B05 (8), (9), (12), (13), F_0 | the region added by (13) is the **open** quadrant (see T0) |
| `FunnelParams.strategy klvUpdate / maxUpdate` | KLV24 (8)–(13); (14) | two width updates: KLV24's published (13) and the max form (14) that hven ships |
| `FunnelParams.strategyS sw upd` | KLV24 (8), (12) with switching `sw` | `sw = P.switching` is KLV24 (10); `sw = Q.switching` (a `FilterParams`) is the W&B05 (9) form hven's IPM funnel uses |
| `FunnelSeqStep`, `SeqStay` | KLV24 Theorem 1, (16)/(17) | the theorem's content on three real sequences `(h, τ, f)`: an h-type step contracts `τ` by `ρ < 1`; an f-type step keeps `τ` and certifies `c·h^p` of decrease in `f` |
| wipe step (`wipe_theorem1`) | hven IPM `FunnelAcceptance::reset_bounds` | any new width `≤ ω_k` with the point inside it; `f` may change |
| `ReductionResume`, resume disjunct of `resume_contractive_theorem1` | hven SQP `sqp_solver.cpp:8328-8412`; KLV24 Alg. 2 exit | the reduction arm from a rejected candidate; the feasibility arm is covered pointwise only (`rebase_feasibility_arm`) |
| `FilterParams.Shrink` | hven `Filter::clear`, `restore_acceptance_state` | `F ← G` with `F_0 ⊆ G ⊆ F`, `G` up-closed |

## What is proved (theorem names, in plain words)

**Generic core (`Core`)**
- `refStep_preserves`, `refRun_invariant`: for any lawful strategy, every iterate of a
  reference-algorithm run is admissible to the current state, and the state only tightens.
- `refStep_dichotomy`: every reference step either leaves the state unchanged and certifies
  switching plus Armijo, or applies `hUpdate` and certifies the h-type test. This is the "k ∉ A ⇒
  (9) ∧ (11)" property of W&B05 Lemma 5's proof and KLV24 Theorem 1's (16)/(17).

**Filter (`Filter`, `FilterCounterexample`)**
- `T0_closed_region_not_lawful`, an erratum in W&B05: with (13) as printed (closed, `≥`) and (8)
  as printed (`≤`), the step-6 note "steps 4.3 and 4.4.2 ensure (θ, f)(x_{k+1}) ∉ F_{k+1}" fails
  on the boundary `θ = (1−γ_θ)θ_k`. The case has measure zero and the convergence analysis does not
  depend on it. The open region cures it, and it is what hven's `Filter::acceptable` implements.
- `strategy_lawful`: the filter with the open region is lawful.
- `T1_filter_invariant`, the T1 statement Lemma 9 and Theorem 1 lean on. Along every run from
  `F_0`: (i) `(θ_k, φ_k) ∉ F_k` (Remark 3; used at (41) and (35)); (ii) `F_j ⊆ F_k` for `j ≤ k`;
  (iii) every `F_k` is up-closed (Remark 3, (19)); (iv) `θ_k < θ_max`.
- `filter_step_cases` and `filter_no_cycle`: no reference run is eventually periodic in `(θ, φ)`.
  This is W&B05 §2.2's argument around (15), assuming `η > 0` and Lemma 4's conclusion (28) at the
  iterates.
- **T2.** `T2_run`, `T2_inside_filter`, `T2_periodic`, `T2_not_reference_run` and
  `T2_commit_not_sound` work on a feasible one-dimensional problem: `c(x) = 1 − x + (3/8)x² +
  (1/8)x³ = 0` with zero objective, the Newton direction (which is exactly W&B05 (3)'s direction in
  one dimension), hven's filter constants and hven's cap `N = 2`, `r = 1/2`. An infinite run of the
  commit relation alternates `x = 0 → 1 → 0 → …`. At every even step the committed iterate lies
  inside the filter, because the corner of `x_0` was added at iteration 0. The run revisits
  `(θ, φ)(x_0)` forever, which is the cycling the filter exists to prevent. Hence the run is not a
  run of Algorithm I, and the commit is not a sound fallback.

**Funnel (`Funnel`, `FunnelCounterexample`)**
- `klv_lawful`, `max_lawful`: both width updates are lawful. The max form's width bound needs the
  current point inside the funnel.
- `klv_update_le_any`: under the published update (13), an h-type step never widens the funnel,
  even from a current point outside it.
- `F1_funnel_invariant`: along every run from `τ_0 = max(τ̄, κ̄h_0)`, `h_k ≤ τ_k` and `τ_k` is
  non-increasing.
- **F2.** `F2_run` and `F2_commit_not_sound` use the same problem from `x_0 = 19/20`, with hven's
  funnel constants. Both rungs are rejected, and the commit lands at `h_1 ≈ 2.90 > τ_1 = 1`, outside
  the funnel. The next accepted h-type step then widens the funnel to `τ_2 ≈ 1.70 > 1` under the max
  form. That is the "residual edge" `funnel_acceptance.h` discloses, here reached by an actual run.
  Under KLV24's (13) the same step would not widen the funnel, so **the published rule tolerates
  the commit as far as monotonicity goes, but not the membership invariant.**

**Repair specification, T3/F3 (`Core`, `AlphaMin`)**
- `FallbackSound`: every fallback transition is a reference step (in practice the restoration
  oracle) or a stay (stop, or hand control to an outer loop without moving). `capStep_ref_or_stay`
  and `capRun_invariant` show that under a sound fallback, any cap `N` keeps the T1/F1 invariant,
  and every step that moves the iterate is a reference step. `restoreFb_sound` and `stayFb_sound`
  confirm that the two repairs qualify. Necessity is shown only by the counterexamples: hven's
  commit is not sound, by `T2_commit_not_sound` and `F2_commit_not_sound`. A stay that repeats
  forever is a trivial cycle, so it must be terminal or must change the outer problem (μ).
- Filter α_min (W&B05 (18)), `FilterParams.alphaMin`. `switching_iff` gives (16).
  `alphaMin_no_switching` covers §2.3 requirement (a): below α_min, (9) fails at the current trial
  and at every smaller one. `alphaMin_models_fail` shows that below α_min the linear models (17)
  satisfy neither (8a) nor (8b). `alphaMin_pos` shows α_min > 0 when θ > 0, and
  `backtracking_finite` covers §2.3 requirement (b).
- Funnel α_min, `FunnelParams.funnelAlphaMin`, which KLV24 does not define and which is derived
  here from (10) and (12): `γ_α · min{δh²/(−gᵀd), 1 − βτ/h}`.
  `funnelAlphaMin_no_switching` and `funnelAlphaMin_model_fails` are the analogues of the filter
  results. `funnelAlphaMin_nonpos_inside` shows the funnel α_min is ≤ 0 whenever `h_k ≤ βτ_k`.

**Where the two strategies need different repair specifications.** For the filter, the threshold
from the h-type test is relative to the current iterate (`α ≥ γ_θ` from (8a)), so α_min is
positive whenever θ > 0. An α_min trigger therefore ends every failing backtrack after finitely
many trials, and the exit is restoration with postcondition "(8) w.r.t. x_k and ∉ F_k, then add
x_k's corner". For the funnel, the threshold is relative to the width (`α ≥ 1 − βτ/h`), so inside
the inner funnel (`h ≤ βτ`) no step is "too small" by the models. α_min alone cannot end a failing
loop there, so a funnel line search needs an explicit floor or iteration cap, and that cap must
also route to restoration or a stop. The funnel's restoration postcondition is also different:
KLV24 Algorithm 2 exits when `h ≤ β·min(τ, h(x_resto))` and updates τ by (13). It is stronger than
the generic postcondition used here, and it says nothing about φ. Uno computes α_min with the
filter-form (18) for every strategy (`BacktrackingLineSearch::compute_minimum_step_length`). On
failure it terminates at an acceptable iterate, switches to the feasibility problem, or throws; it
never commits a rejected trial (`BacktrackingLineSearch::compute_next_iterate`, commit a51dab43).

**T4 (`ModelConsistency`), the Lagrangian model, audit entry 30.**
- `lagr_error_bound` and `holder_l1`: the model error grows by at most `α|λᵀc| ≤ α‖λ‖∞‖c‖₁`.
- `T4_bounded_multipliers`: with (27b) for the true model and `‖λ‖∞ ≤ Λ`, the error of
  `α(gᵀd − λᵀc)` is at most `Cα²‖d‖² + Λαθ_k`.
- `T4_27b_fails`: an O(α²) bound holds for both models only if `λᵀc = 0`. So (27b) fails for
  hven's model at every infeasible iterate with `λᵀc ≠ 0`. This confirms the audit's amended
  wording.
- `T4_lemma1` gives Lemma 1 with `M = M_g + Λθ_max`, where θ_k < θ_max is T1 (iv). `T4_lemma4`
  shows the two models coincide at feasible points.

**Non-monotone filter events (`FilterEvents`).** The previous caveat (model–code item 3) as results.
- `Shrink F G` (`F_0 ⊆ G ⊆ F`, `G` up-closed) models hven's clear and retraction.
  `shrink_keeps`: T1 (i) membership, (iii) up-closedness and (iv) `θ < θ_max` survive every
  shrink. `shrink_not_monotone`: (ii) does not survive.
- `filter_no_cycle_of_member` and `filter_no_cycle_tail`: no-cycling holds for any run that, from
  some index on, is a reference run from an admissible state. So it survives finitely many
  clears, retractions and restarts. `T1_after_restart`: after a `reset_bounds` re-initialization
  (`FilterInit` for the new constants) T1 holds again from that index.
- `clear_cycle_counterexample`: with infinitely many clears no-cycling FAILS. For every
  `θ_max > 0` there is a run (h-type step, clear, repeat) from `F_0` that is periodic in `(θ, φ)`
  with period 4 and has `θ` bounded away from 0. hven caps clears at 5 per phase, but
  `reset_bounds` zeroes the counter, so unbounded clears are reachable in the model only across
  infinitely many μ-phases, where φ_μ itself changes (the instance keeps φ fixed).

**G1: width-update lemmas (`FunnelRate`).** `ρ = 1 − (1−β)(1−κ)` (`ρ_lt_one`, `ρ_pos`, `β_le_ρ`).
- `klv_contract` (IPM C.10a): under the published (13), an accepted h-type step (`h(x̂) ≤ βτ`)
  gives `τ⁺ ≤ ρτ`, with no hypothesis on the current point.
- `max_contract` (C.10b): under the max form (KLV24 (14) = GT10 (2.41) with `κ_tx1 = β`), the same
  bound PROVIDED `h_k ≤ τ`. `max_contract_needs_membership`: without it the width can grow (static
  witness; `F2_width_grows` is the run-reached one).
- `gt_monotone`, `gt_contract`: GT10's own (2.41) gives only monotonicity under its invariant
  `θ(x) ≤ θ^max`. With a KLV-style h-type gate it contracts by `max(κ_tx1, 1−(1−β)(1−κ_tx2))`.
- SQP F1, `rebase_widens`: if `h_r > τ` the Eq. (13) re-base widens the funnel by exactly
  `(1−κ)(h_r − τ)` and leaves the resumed point outside it by exactly `κ(h_r − τ)`.
- SQP F2: `rebase_le_iff` (`τ⁺ ≤ τ ↔ h_r ≤ τ`), `rebase_feasibility_arm` (with `h_r ≤ E`:
  `τ⁺ − τ ≤ (1−κ)E`, non-expansive if `E ≤ τ`), `l1_le_card_mul` (`ℓ₁ ≤ m·ℓ∞`, so
  `E = (m_E + m_I)·ε_feas`), and `klv_width_below` (h-type steps to feasible points give
  `τ_n = κⁿτ_0`, below any `E > 0`; the safety hypothesis `τ ≥ E` is not maintained).
- The three repairs: `clamp_le`, `clamp_member_iff`, `clamp_no_contraction` (the clamp never
  widens, restores membership only if it was already there, and gives no contraction);
  `klvExit` (= C.11a: KLV's exit test gives membership, `τ⁺ ≤ ρτ` and the margin
  `τ⁺ − h_r ≥ κ(1−β)τ`); `flCut_member`, `flCut_le`, `flCut_widens`, `flCut_contract`,
  `flCut_no_rate` (FL02's cut always restores membership; it never widens under FL02's own guard
  `ĥ < u` but does without it; it contracts by `max(β, 1/10)` only if `h_r ≤ βτ`; under the guard
  alone there is no uniform rate). `ipmExit` (= C.11b): the shipped IPM exit keeps membership and
  monotonicity, and at `h_r = τ` gives `τ⁺ = τ`.

**G2: feasibility convergence of the published funnel method (`FunnelSeq`, `FunnelConvergence`).**
- `funnel_seq_feasible` (with `funnel_seq_feasible_or_stays` and `width_tendsto_zero`): KLV24
  Theorem 1 on sequences. If from some index on `0 ≤ h_k ≤ τ_k`, `f_k ≥ L`, and each step either
  contracts `τ` by `ρ < 1` or keeps `τ` and has `c·h_k^p ≤ f_k − f_{k+1}`, then `h_k → 0`. The
  "with stays" version adds the alternative "eventually only stays".
- `KLV_theorem1`: along every run of the reference relation for the published funnel (KLV24 (8),
  (9), (10), (11), (12), (13); line search, Algorithm 4 with Algorithm 2, restoration collapsed into
  the oracle step), from `τ_0 = max(τ̄, κ̄h_0)`, with `σ = η > 0` and `f` bounded below along the
  run: `h(x_k) → 0`. No hypothesis beyond the paper's. The paper's `h(k+n) ≤ βτ(k)` is replaced by
  the proved invariant `h_k ≤ τ_k`.
- Generic forms for reuse: `funnel_run_feasible`, `funnel_run_feasible_or_stays`,
  `refStep_class` (the per-step (16)/(17) dichotomy), `klv_cert` (the f-type certificate
  `σδh²` from (10)+(11)).

**G3: hven's shipped variants (`FunnelConvergence`, `FunnelVariants`).**

| Deviation | Verdict | Theorem or counterexample | What the code must do |
|---|---|---|---|
| (a) max-form width update (IPM "standard") | preserved | `max_theorem1`; capped loop under a sound fallback: `cap_theorem1` (`h → 0` or the run stops) | keep the funnel invariant `h_k ≤ τ_k`; the commit fallback breaks it (`F2_commit_not_sound`), so the fallback must be restoration or a stop |
| (b) W&B05 (9) switching in place of KLV24 (10) (IPM) | preserved under H | `wb_theorem1` (H: model slope `|gᵀd| ≤ M` along the run), `wb_cert`; or every accepted f-type `α ≥ α_min > 0` (`wb_cert_alphaMin`, = C.9a's certificate); necessity of a hypothesis: `wb_unbounded_slope_counterexample`, `wb_counterexample_slope_unbounded` | bounded multipliers (for the Lagrangian slope, `T4_lemma1`), or a positive α floor that routes to restoration/stop |
| (a)+(b) together | preserved under H | `ipm_cap_theorem1` | both of the above |
| (c) μ-event width wipe (IPM), finitely many | preserved | `wipe_theorem1` (the wipe bound is irrelevant when wipes stop) | nothing |
| (c) infinitely many wipes, reset to `max(τ̄, κ̄θ) ≥ τ̄` | not preserved | `wipe_floor_counterexample` (h-type step, wipe, repeat: `h ≡ βτ̄`) | do not wipe (KLV/Uno), or make the wipe value tend to 0 (`wipe_theorem1`: e.g. tie the floor to μ, `max(c·μ, κ̄θ)`, given θ at a μ-event is `O(μ)`) |
| (d) SQP resume (unconditional reduction arm, Eq. (13) re-base), finitely many | preserved | `resume_finite_theorem1` (no membership needed at the last resume: one ordinary step repairs it, `klv_refStep_member`) | nothing |
| (d) infinitely many, as shipped | not preserved | `resume_shipped_counterexample` (`h ≥ 1` forever); the width can also grow, `rebase_widens` | require a contractive resume |
| (d) with repair 1 (clamp) | not preserved | `resume_clamp_counterexample` | the clamp alone gives monotonicity only |
| (d) with repair 3 (FL02 cut, even with FL02's guard) | not preserved | `resume_flcut_counterexample`; with `h_r ≤ βτ` added: preserved (`flCut_contract` + `resume_contractive_theorem1`) | add the β-gate |
| (d) with repair 2 (KLV exit `h_r ≤ β·min(τ, h_entry)`) | preserved | `resume_contractive_theorem1` + `klvResume_contractive` | use KLV's exit test |

Scope of every counterexample, as for T2: a legitimate run of the relation (the Lean model of the
variant) on which the theorem's conclusion fails. The instances are abstract (`LSData` on a small
point type, chosen measure tables), not C² problems, and nothing is claimed about hven's
behaviour on a problem. The wipe and resume counterexamples hold for every `FunnelParams`, so in
particular for KLV24 Table 1's and hven's constants. The resume counterexample uses a gate
STRONGER than hven's (it also imposes FL02's `h_r < τ`), so it applies to the shipped gate too.

**G4: the feasibility half of the filter method (`FilterFeasibility`).**
- `WB_theorem1` (W&B05 Theorem 1): along every reference filter run from `F_0`, with `η > 0`, `φ`
  bounded below along the run and the model slope bounded (`|g_kᵀd_k| ≤ M`, W&B05 Lemma 1):
  `θ(x_k) → 0`. W&B05 Lemma 4 is not needed for this half.
- `filter_step_class` (Lemma 5's (31) with `c = ηδM^{1−s_f}`, via `wb_cert`), `filter_separation`
  (later iterates avoid an augmenting iterate's region), `filter_aug_finite` (Lemma 6: for each
  `ε > 0`, finitely many augmentations at θ ≥ ε). Lemma 6 is proved by pigeonhole on the θ-axis.
  It needs φ bounded below only, as W&B05 states it, not the packing argument of Fletcher, Leyffer
  & Toint that W&B05 cite. The (32)–(35) subsequence argument is replaced by a direct descent chain.

## Stated, not proved

- **Bounded multipliers suffice (entry 30).** This is W&B05 Theorems 1–2 for Algorithm I (barrier
  version, Assumptions B) with the model `α(gᵀd − λᵀc)`, the measure φ_μ and `sup‖λ_k‖∞ < ∞`. The
  proof obligations, each needed with the extra `Λαθ_k` term:
  - Lemma 2: `m_k(α) ≤ −αε₂` near feasibility. This needs `Λθ_k ≤ ε₂/2` eventually, which uses
    θ_k → 0 (Theorem 1).
  - Lemma 3: (27b) replaced by `T4_bounded_multipliers`. Done abstractly.
  - Lemmas 7, 9 and 10: the step size is bounded below and the Armijo/switching thresholds are
    reachable. The extra first-order term must be absorbed into c₃ on subsequences with θ → 0, as
    §4.1 argues for (56).
  - α_min must be computed from the same model (§2.3).
  - Theorem 1 uses only (31), which survives verbatim (`refStep_dichotomy`).
  - Theorem 1 (feasibility) is now proved abstractly under bounded slope (`WB_theorem1`). For
    hven's model the bounded-slope hypothesis is `T4_lemma1`'s bound, which needs bounded
    multipliers.
- **Optimality halves of either method** (W&B05 Theorem 2; KLV24 Theorem 2, trust region only).
  These are not attempted; the last section of this file covers them.
- **C.9b as the audit poses it (θ → 0 across μ-segments under the monitored governor's schedule).**
  Settled only in the model's terms: `wipe_theorem1` (a vanishing wipe bound suffices) and
  `wipe_floor_counterexample` (a fixed floor does not). The schedule-specific question — does
  hven's μ-event rule make θ at a wipe `O(μ)` and is the wipe value then tied to μ — is a fact
  about the code, not a theorem here.
- **The feasibility arm of the SQP resume at run level.** It is covered pointwise only
  (`rebase_feasibility_arm`). Infinitely many feasibility-arm resumes with `h_r ≤ E` are
  harmless for `h → 0` only if the resumed `h_r → 0`, which nothing in the arm forces.
- **Restoration termination (well-definedness).** KLV24 Lemma 5 for the line search, and W&B05's
  well-definedness of step 8, are assumed through the oracle. An infinite restoration phase is
  KLV24 Theorem 2's outcome 1 and is outside every theorem here.

## Findings: corrections to the papers and the audits

Papers:
1. **KLV24 Theorem 1's standing hypothesis does not hold on the algorithm's runs.** It assumes
   `h(k+n) ≤ βτ(k)` for all `k, n`. An f-type step only requires (8), `h ≤ τ`, so
   `h(k+1) ∈ (βτ(k), τ(k)]` is legal. As printed the theorem is true, but it does not apply to the
   runs it is meant for. The proof needs only `h(k) ≤ τ(k)` (the §2.4.2 invariant), which is used
   implicitly in case 1 to pass from `τ → 0` to `h → 0`. `KLV_theorem1` states and proves the
   corrected version.
2. **(17) presumes switching and Armijo read the same step.** `f(k) − f(k+1) ≥ σδh²` follows
   from (10)+(11) when both use the trial step's predicted reduction, as Uno does (`a51dab43`,
   `SwitchingMethod::switching_condition`). The proof's line-search remark instead reads (10) at
   the full step and needs `α ≥ α_min > 0` on every f-type step, so the constant gains a factor
   `α_min`. Both readings are covered here: `klv_cert` for the first, and `wb_cert_alphaMin` (with
   `s_f = 1`) for the second.
3. **Restoration is outside (16)/(17).** Restoration iterates may raise `f`. The theorem concerns
   the optimality-phase sequence with each restoration phase collapsed into one step. KLV24's exit
   test makes that step an h-type step (`klvExit`), and an infinite restoration phase is
   Theorem 2's outcome 1. The statement does not say this.
4. **GT10 (2.41) and KLV24 (14) are not the shipped "standard" rule verbatim.** GT10's
   c-iteration has no `θ⁺ ≤ βθ^max` gate and its update gives monotonicity only (`gt_monotone`),
   with no uniform rate. The `else βτ` branch (when `θ⁺ > θ`) is Uno's addition. The rate `ρ`
   needs the KLV24 (12) gate plus membership (`max_contract`, `gt_contract`).

Audits (branch `mac/design-departures-audit` @ def47e84a):
5. **SQP F2's "iff" should be "if".** The feasibility-arm re-base is non-expansive iff `h_r ≤ τ`
   (`rebase_le_iff`). `τ ≥ (m_E+m_I)·ε_feas` is sufficient, not necessary. The widening bound
   sharpens to `(1−κ)(E − τ)` (`rebase_feasibility_arm` proves the stated `(1−κ)E` for `τ ≥ 0`).
6. **SQP F3's hypothesis "no resume-widening event" is not enough.** Excluding widening does not
   save Theorem 1. Infinitely many non-widening, non-contractive resumes already defeat it:
   `resume_clamp_counterexample` never widens, and `resume_shipped_counterexample` widens nowhere
   along its run (`τ` decreases strictly to a positive limit). The correct hypothesis is finitely
   many resumes (`resume_finite_theorem1`) or a contractive resume (`resume_contractive_theorem1`).
   The same applies to SQP F1's consequence sentence and to entry 31's list of candidate fixes:
   of the three, only KLV24's exit test restores the guarantee. The clamp gives monotonicity
   only. FL02's cut "never grows" only under FL02's own guard `ĥ < u` (`flCut_widens`), and even
   then has no rate (`flCut_no_rate`, `resume_flcut_counterexample`).
7. **IPM C.9b is answered in the model.** Per-segment F6 plus μ ↓ 0 does not suffice by itself.
   With a fixed wipe floor (`τ̄ = 1.0`), `h` can stay bounded away from 0 across segments
   (`wipe_floor_counterexample`). A wipe value tending to zero suffices (`wipe_theorem1`). If
   hven's μ-events are gated on `θ ≤ κ_ε μ`, the wipe-instant subsequence has `θ → 0` trivially,
   but that is not the whole sequence.
8. **IPM C.9a is correct** and proved (`wb_cert_alphaMin`). There is also an α_min-free
   alternative under a slope bound (`wb_cert`). The conclusion holds for the hybrid funnel only
   with a sound fallback (`ipm_cap_theorem1`).
9. **IPM C.10a/b/c and C.11a/b are correct as stated** (`klv_contract`, `max_contract`,
   `max_contract_needs_membership` with `F2_run`, `klvExit`, `ipmExit`). C.11a's membership needs
   `θ̂ ≥ 0`, which holds for a violation measure.
10. **C.2 F6** lists "every accepted f-type step has α ≥ α_min". Under the trial-step reading of
    (10) (finding 2) this is not needed for F6. It is needed under the full-step reading and for
    the W&B05-form switching without a slope bound (`wb_unbounded_slope_counterexample`).

## The model–code gap (each item is a candidate test or assert)

The proofs assume the following facts about hven's code. None is checked by the proofs. Citations
are to origin/m8.

1. Acceptance in `BacktrackingLineSearch::generic_line_search`
   (`src/ipm/ipm_solver_globalization.cpp:1029`) is exactly `FStep ∨ HStep` with:
   - `member` = `Filter::acceptable` plus the θ_max ceiling;
   - `switching` = `compute_switching_holds` (W&B05 (9) with s_f = 2.3, s_θ = 1.1, δ = 1, gated by
     θ ≤ θ_min, Remark 4);
   - Armijo = `armijo_holds`;
   - `hProgress` = `is_acceptable_to_current`. The code's extra objective-max-increase rule only
     makes acceptance stricter.
2. The filter entry added on an h-type accept is the open corner `((1−γ_θ)θ_k, φ_k − γ_φθ_k)` of
   the **current** iterate (`Filter::augment`), and nothing else ever adds entries.
3. The filter only grows within a fixed-μ phase. The code departs from this, outside the model:
   `kFilterResetTrigger` / `kFilterMaxResets` (≤ 5 clears), `restore_acceptance_state` (retraction)
   and `reset_bounds` on μ changes. T1 (ii) and `filter_no_cycle` assume none of them fire;
   `FilterEvents` states what each event preserves and breaks.
4. Trials are `α_j = 2^{-j}` for `j < max_line_search_backtracks` (default 2), and the first
   acceptance is taken. On exhaustion the loop returns `α = 2^{-N}`, `NoopRecovery` answers
   `kAcceptAsIs`, and `XSL += alpha * DXSL` commits (`src/ipm/ipm_solver.cpp:5121`) with no filter
   update. This is `commitFb`.
5. The same scalar `dirderiv` feeds switching, Armijo and (after a repair) α_min. The model's
   `slope` is that scalar.
6. θ = ‖c‖₁ (after the slack reset) and φ = `prim_obj + barr_obj`. The current measures used for
   augmentation are those of the committed iterate.
7. Funnel (`funnel_acceptance.h`): `member` is θ ≤ τ, `hProgress` is θ ≤ βτ, and the update is the
   max form. Switching is the W&B05-form test shared with the filter, not KLV24 (10).
8. Restoration, when enabled, exits only when `is_infeasibility_sufficiently_reduced` holds and the
   strategy admits the point. This is the oracle postcondition.

9. Convergence-layer assumptions. `KLV_theorem1` and its variants read `f` as the merit function
   φ of one fixed problem. For the IPM that is φ_μ, so these results hold per μ-segment unless
   stated (`wipe_theorem1` allows φ to change at wipes). `hbdd` (φ bounded below along the run)
   follows from KLV24 Assumption 1 / W&B05 G1 and is not checked by the code. The slope bound
   `|g_kᵀd_k| ≤ M` (`wb_theorem1`, `ipm_cap_theorem1`, `WB_theorem1`) holds for hven's Lagrangian
   model only with bounded multipliers (`T4_lemma1`). Audit entries 11/20 permit unbounded
   multipliers.
10. hven SQP (`funnel.cpp`): `member` is h ≤ τ, `hProgress` is h ≤ βτ, the update is (13) and the
    switching is KLV24 (10) with the predicted reduction of the trial step (audit A.7). The resume
    is `ReductionResume` with `R = rebase` (`funnel.cpp:129`) or the feasibility arm. The watchdog
    exit is the clamp (`sqp_solver.cpp:9478-9501`). Full-step mode (audit F5) is outside the
    model: no inequality constrains committed iterates while it is armed.
11. hven IPM funnel wipe: `reset_bounds` at a μ-event re-derives `τ = max(τ̄, κ̄θ)` from the next θ,
    which is the wipe of `wipe_floor_counterexample` with `ω = τ̄`.

Suggested Debug asserts:
- At the top of each IPM iteration, `filter.acceptable(φ_k, θ_k)` (filter) or `θ_k ≤ τ_k`
  (funnel). A violation is reachable on the commit path in the model (the T2/F2 runs); it has not
  been observed in an hven run, because no probe has instrumented it.
- After a repair, `!Citer.accepted ⇒` restoration invoked, solve stopped, or α = 0.

Suggested counter: committed-but-rejected steps (audit entry 29, experiment ii).

## Prior mechanizations (web search, 2026-12-12)

Found nearby:
- Lean 4, line search: Zhang & Shum, "Formalization of Line Search Methods by Lean",
  arXiv:2606.25412. It covers Armijo, Goldstein and Wolfe conditions and the Zoutendijk theorem
  (abstract only read; no repository listed).
- Lean 4, optlib (https://github.com/optsuite/optlib): first-order method complexity
  (arXiv:2403.11437) and constrained optimality conditions (KKT, LICQ; arXiv:2503.18821).
- Isabelle: gradient descent convergence (arXiv:2511.20550), and AFP `Projected_Gradient_Descent`.

No formalization of filter methods (Fletcher–Leyffer, Wächter–Biegler), of funnel or trust-funnel
methods (Gould–Toint, KLV24), of trust-region methods or of SQP/interior-point convergence was
found in Lean, Isabelle, Coq/Rocq or other searched sources. HOL Light, HOL4, PVS and Mizar were
not searched directly. This is a statement about the search, not a claim of novelty.

## Toward a full global-convergence proof

Now proved: the feasibility halves of both methods (`KLV_theorem1`, `WB_theorem1`) on the
abstract core, under explicit hypotheses (φ bounded below, slope bounded for W&B-form switching).
What a complete mechanized convergence proof through the optimality results would still need,
with a frank rating of each piece:

1. **A concrete problem layer** (moderate). ℝⁿ with C² `f, c`, a compact set containing the
   iterates, and the Hessian bound (KLV24 Assumption 1; W&B05 G1–G2). It also needs a theorem
   that discharges this file's abstract hypotheses (φ bounded below, slope bounded, Lemma 1–3
   Taylor bounds) from those assumptions. Mathlib has the Taylor and compactness tools. The work
   is bookkeeping heavy but not deep.
2. **The step computation** (substantial). W&B05 Lemma 4 (the null-space curvature assumption
   G3, and the bound `m_k(α) ≤ −αε` near feasible non-stationary points) and KLV24 Lemmas 2–4 (the
   QP/TR model: feasible QP step, MFCQ neighbourhood, (20)/(21)). This needs the QP subproblem's
   KKT conditions and MFCQ as Lean objects. Mathlib/optlib have KKT and LICQ for smooth problems
   (optlib, arXiv:2503.18821), but not MFCQ-neighbourhood lemmas or QP solution sensitivity.
3. **Step-size lower bounds and eventual f-type steps** (substantial, the core of the analysis).
   W&B05 Lemmas 7–10 and Theorem 2; KLV24 Lemma 5 and Theorem 2's case analysis, where the TR
   radius interval argument is elementary once item 2 is in place. These are uniform-constant
   arguments over subsequences, long but first-order.
4. **The line-search funnel's optimality theorem** (open in the literature). KLV24 proves Theorem 2
   for the trust-region variant only (§4.2: "here we analyze only trust-region methods"). A
   line-search funnel stationarity theorem would be new mathematics: a W&B05-style Lemma 7–10
   chain with the funnel's width-relative h-type test, and this file's observation that the
   funnel α_min is non-positive inside the inner funnel (`funnelAlphaMin_nonpos_inside`) is the
   first obstacle to such a chain.
5. **hven-specific links**. Bounded multipliers for the Lagrangian model (C.3 / entry 30), a
   floor-routing (never committing) line-search exit (C.1b), the KLV exit test on the SQP resume
   (entry 31) and a vanishing or absent μ-event wipe (C.9b). Each is a code change plus a short
   lemma connecting it to the hypotheses already stated here.

Rough size: items 1–3 for one method are several thousand lines of Lean (the abstract layer here is
about 1,500). The funnel trust-region chain (KLV24) is shorter than W&B05's because its state is a
scalar and its Theorem 2 argument is a radius interval. A sensible next target is KLV24 Lemmas 3
and 5 plus Theorem 2 on a concrete ℝⁿ layer, with the QP step treated as an oracle with the
postconditions of Lemma 4.

Build time (informational): a clean build of the sixteen `GlobalizationProofs` modules took 41 s
wall time (mathlib from the cache, `nice -n 19`, 3 threads).

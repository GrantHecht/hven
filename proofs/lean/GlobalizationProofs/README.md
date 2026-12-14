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
The output is recorded in `globalization-axioms.txt`. All 124 audited theorems depend only on
`propext`, `Classical.choice` and `Quot.sound`, the same three axioms the QpdProofs audit admits.
The tree contains no `sorry`, no `admit` and no new axioms. Build times are informational
(mathlib from the cache, `nice -n 19`, 3 threads): see the end of this file.

## Three kinds of statement

Every verdict below is one of three kinds, and the G3 table labels each cell:
- **(A) about hven as shipped**: a theorem about a relation whose clauses cite the code they model
  (file:line), with a reachability note saying whether the hypothesis can hold in ONE shipped solve.
- **(B) about a rule in the abstract**: a theorem about a relation that shares hven's formula but not
  its triggers, schedule or caps (a hypothetical or uncapped variant). It tells you what the rule
  would do if it recurred without bound; it is not a statement that hven does so.
- **(C) about the published method**: KLV24, W&B05, GT10 or FL02 as printed.

Reachability. Every shipped solve is finite: it has an iteration budget (`common.max_iterations`).
"Infinitely many X" therefore always means the budget-free idealization the papers analyse. The
question each hypothesis below answers is whether X is bounded INDEPENDENTLY of the budget (then
the idealization has finitely many X, and a tail theorem applies) or only by the budget (then "X
recurs forever" is the idealized behaviour and the abstract result is the relevant one).

## The model

| Lean | Paper | What is simplified |
|---|---|---|
| `Meas` `(θ, φ)` | W&B05 θ, f (φ_μ in §4.3); KLV24 h, f | only the measures of a point are kept |
| `LSData` (`meas`, `trial x α`, `model x α`) | W&B05 (5), (10); KLV24 (5b)/(6b), Alg. 4 | the trial and its model value are given functions; their computation is not modelled. `model x α` is the model value `m(α)` paired with `trial x α`, and switching and Armijo read the SAME value. `LSData.Linear D s` is W&B05 (10) (`m = α gᵀd`); `LSData.Quadratic D g q` is KLV24 (5b)/(6b) along `αd` (`m = α gᵀd + (α²/2) dᵀWd`). `α` is the trial parameter: `RefStep` quantifies over all `α > 0`, so a trust-region trial family (hven SQP judges the full QP step `p(Δ)`) is covered by reading `α` as an index |
| exact reals | — | **every quantity is an exact real and every comparison exact.** hven uses IEEE doubles, finiteness screens, overflow behaviour and some tolerance-scaled comparisons; none is modelled. This matters most at exact boundaries: the filter's open/closed corner (T0) and `h = τ` funnel membership |
| `Strategy` (`member`, `switching`, `hProgress`, `hUpdate`, `le`) | KLV24 §2.1 "globalization strategy" | Armijo (W&B05 (11), KLV24 (11)) is shared |
| `Strategy.Lawful` | W&B05 step 6 note; KLV24 §2.4.2 | the five laws the invariant needs |
| `FStep` / `HStep` / `Acceptable` | W&B05 steps 4.3–4.4; KLV24 Alg. 2 | — |
| `RefStep` (`f`, `h`, `restore`) | W&B05 Algorithm I; KLV24 Algs. 2+4 | **over-approximation**: any accepted α > 0 counts, and neither backtracking order nor α_min is enforced, so theorems about all `RefStep` runs hold for the published algorithms; restoration is an oracle with the h-type postcondition, required only when θ > 0 (W&B05 Remark 1), and its state update is the strategy's ordinary `hUpdate`. hven's IPM funnel exits restoration with the Eq. (13) re-base of the stashed width (`ipm_solver_globalization.cpp:2011-2032`) while its ordinary update is the max form, so with the max-form strategy `restore` does not transcribe the IPM exit (both keep membership and contract under the coded exit gate: `ipmExit`/`klvExit`, `max_contract`) |
| `CapStep N r Fb` | hven `generic_line_search` | rungs `r^j` for `j < N`, first acceptance taken; on exhaustion the fallback relation `Fb` decides |
| `commitFb` | hven default (audit entry 29) | moves to the untested `r^N` trial and leaves the state unchanged |
| `FilterParams.strategy openRegion` | W&B05 (8), (9), (12), (13), F_0 | the region added by (13) is the **open** quadrant (see T0). hven stores an empty filter plus a separate θ_max ceiling; acceptance is the same |
| `FunnelParams.strategy klvUpdate / maxUpdate` | KLV24 (8)–(13); (14) | two width updates: KLV24's published (13) and the max form (14) that hven's IPM ships. `member` is `h ≤ τ` only: hven's IPM checks a shared θ_max ceiling BEFORE funnel membership (`ipm_solver_globalization.cpp:1833-1854`), which is redundant while the funnel invariant holds but not after an untested commit and a max-form re-widening (`F2_run`); the model omits it |
| `FunnelParams.strategyS sw upd` | KLV24 (8), (12) with switching `sw` | `sw = P.switching` is KLV24 (10); `sw = Q.switching` (a `FilterParams`) is the W&B05 (9) form hven's IPM funnel uses |
| `FunnelSeqStep`, `SeqStay` | KLV24 Theorem 1, (16)/(17) | the theorem's content on three real sequences `(h, τ, f)`. `SeqStay` says only that these three measures do not change; it does not say the point, the direction, the multipliers or the solver state stop changing |
| wipe step (`wipe_theorem1`) | hven IPM `FunnelAcceptance::reset_bounds` | any new width `≤ ω_k` with the point inside it; `f` may change. No μ-event trigger, θ–μ coupling or μ schedule |
| `SqpResume.HvenResume` (+ `ResumeEligible`, `ResumeObs`, `SeedStart`) | hven SQP `sqp_solver.cpp:7263-7326, 8339-8407`; `funnel.cpp:129` | **hven's resume, clause by clause** (each constructor and field cites its line): the reduction arm compares `h_r` with `κ_r·h(REQUESTING iterate)`; a candidate only seeds the phase's start (the code takes a finite candidate iff its violation is below the requesting iterate's; `SeedStart` is an over-approximation: every code seed is a `SeedStart`, not conversely); the width appears in neither arm; the re-base is unconditional Eq. (13) |
| `FunnelVariants.CandidateRelativeResume` | — | a HYPOTHETICAL gate relative to a rejected trial; not hven's (see Review history) |
| `FilterParams.Shrink` | hven `Filter::clear`, `restore_acceptance_state` | `F ← G` with `F_0 ⊆ G ⊆ F`, `G` up-closed; no trigger (any shrink at any step) |

## What is proved (theorem names, in plain words)

**Generic core (`Core`)**
- `refStep_preserves`, `refRun_invariant`: for any lawful strategy, every iterate of a
  reference-algorithm run is admissible to the current state, and the state only tightens.
- `refStep_dichotomy`: every reference step either leaves the state unchanged and certifies
  switching plus Armijo, or applies `hUpdate` and certifies the h-type test. This is the "k ∉ A ⇒
  (9) ∧ (11)" property of W&B05 Lemma 5's proof and KLV24 Theorem 1's (16)/(17).
- `LSData.ofSlope_linear`: data built from a slope has the linear model.

**Filter (`Filter`, `FilterCounterexample`)**
- (C) `T0_closed_region_not_lawful`, an erratum in W&B05: with (13) as printed (closed, `≥`) and (8)
  as printed (`≤`), the step-6 note "steps 4.3 and 4.4.2 ensure (θ, f)(x_{k+1}) ∉ F_{k+1}" fails
  on the boundary `θ = (1−γ_θ)θ_k`. It is a boundary inconsistency between (8) and (13), fixed by
  compatible strictness: the open region, which is what hven's `Filter::acceptable` implements
  (strict blocking comparison, `filter_acceptance.h:38-57`), or strict inequalities in (8). Exact
  and floating-point arithmetic can hit the boundary, so it is not dismissed as negligible.
- `strategy_lawful`: the filter with the open region is lawful.
- `T1_filter_invariant`, the T1 statement Lemma 9 and Theorem 1 lean on. Along every run from
  `F_0`: (i) `(θ_k, φ_k) ∉ F_k` (Remark 3; used at (41) and (35)); (ii) `F_j ⊆ F_k` for `j ≤ k`;
  (iii) every `F_k` is up-closed (Remark 3, (19)); (iv) `θ_k < θ_max`.
- `filter_step_cases` and `filter_no_cycle`: no reference run is eventually periodic in `(θ, φ)`.
  This is W&B05 §2.2's argument around (15), assuming `η > 0` and Lemma 4's conclusion (28) at the
  iterates, stated on the model value (`m(α) < 0` at feasible iterates), so no linearity is used.
- **T2** (A, for the acceptance core). `T2_run`, `T2_inside_filter`, `T2_periodic`,
  `T2_not_reference_run` and `T2_commit_not_sound` work on a feasible one-dimensional problem:
  `c(x) = 1 − x + (3/8)x² + (1/8)x³ = 0` with zero objective, the Newton direction (which is exactly
  W&B05 (3)'s direction in one dimension), hven's filter constants and hven's cap `N = 2`,
  `r = 1/2`. An infinite run of the commit relation alternates `x = 0 → 1 → 0 → …`. At every even
  step the committed iterate lies inside the filter, because the corner of `x_0` was added at
  iteration 0. The run revisits `(θ, φ)(x_0)` forever, which is the cycling the filter exists to
  prevent. Hence the run is not a run of Algorithm I, and the commit is not a sound fallback. It is
  not a machine execution of the full solver; every modelled acceptance predicate and the commit
  match the code.

**Funnel (`Funnel`, `FunnelCounterexample`)**
- `klv_lawful`, `max_lawful`: both width updates are lawful. The max form's width bound needs the
  current point inside the funnel.
- `klv_update_le_any`: under the published update (13), an h-type step never widens the funnel,
  even from a current point outside it.
- `F1_funnel_invariant`: along every run from `τ_0 = max(τ̄, κ̄h_0)`, `h_k ≤ τ_k` and `τ_k` is
  non-increasing.
- **F2** (A, for the acceptance core). `F2_run` and `F2_commit_not_sound` use the same problem from
  `x_0 = 19/20`, with hven's funnel constants. Both rungs are rejected, and the commit lands at
  `h_1 ≈ 2.90 > τ_1 = 1`, outside the funnel. The next accepted h-type step then widens the funnel
  to `τ_2 ≈ 1.70 > 1` under the max form. That is the "residual edge" `funnel_acceptance.h`
  discloses, here reached by an actual run of the relation. Under KLV24's (13) the same step would
  not widen the funnel, so **the published rule tolerates the commit as far as monotonicity goes,
  but not the membership invariant.**

**Repair specification, T3/F3 (`Core`, `AlphaMin`)**
- `FallbackSound`: every fallback transition is a reference step (in practice the restoration
  oracle) or a stay (the modelled state is unchanged: stop, or hand control to an outer loop
  without moving; a μ change that alters the measures or the acceptance state is a separate
  transition). `capStep_ref_or_stay` and `capRun_invariant` show that under a sound fallback, any
  cap `N` keeps the T1/F1 invariant, and every step that moves the iterate is a reference step.
  `restoreFb_sound` and `stayFb_sound` confirm that the two repairs qualify. Necessity is shown
  only by the counterexamples: hven's commit is not sound, by `T2_commit_not_sound` and
  `F2_commit_not_sound`. A stay that repeats forever is a trivial cycle, so it must be terminal or
  must change the outer problem (μ).
- Filter α_min (W&B05 (18), linear model (10)), `FilterParams.alphaMin`. `switching_iff` gives
  (16). `alphaMin_no_switching` covers §2.3 requirement (a): below α_min, (9) fails at the current
  trial and at every smaller one. `alphaMin_models_fail` shows that below α_min the linear models
  (17) satisfy neither (8a) nor (8b). `alphaMin_pos` shows α_min > 0 when θ > 0, and
  `backtracking_finite` covers §2.3 requirement (b).
- Funnel α_min for the **linearized line-search model** `m(α) = α gᵀd`,
  `FunnelParams.funnelAlphaMin`, which KLV24 does not define and which is derived here from (10)
  and (12) with the linear model: `γ_α · min{δh²/(−gᵀd), 1 − βτ/h}`. It is NOT derived from KLV24's
  quadratic model. `funnelAlphaMin_no_switching` and `funnelAlphaMin_model_fails` are the analogues
  of the filter results. `funnelAlphaMin_nonpos_inside` shows the funnel α_min is ≤ 0 whenever
  `h_k ≤ βτ_k` (this one reads only the h-type threshold, so it holds for any objective model).
  For KLV24's quadratic model: `funnelAlphaMin_no_switching_quad` — with nonnegative curvature
  `dᵀWd ≥ 0` the quadratic switching test also fails below the linearized α_min;
  `quad_switching_negcurv` — with negative curvature it can hold at any `α > 0` even where the
  linear test never holds, so a quadratic-model α_min needs curvature information.

**Where the two strategies need different repair specifications.** For the filter, the threshold
from the h-type test is relative to the current iterate (`α ≥ γ_θ` from (8a)), so α_min is
positive whenever θ > 0. An α_min trigger therefore ends every failing backtrack after finitely
many trials, and the exit is restoration with postcondition "(8) w.r.t. x_k and ∉ F_k, then add
x_k's corner". For the funnel, the threshold is relative to the width (`α ≥ 1 − βτ/h`), so inside
the inner funnel (`h ≤ βτ`) no step is "too small" by the models. α_min alone cannot end a failing
loop there, so a funnel line search needs an explicit floor or iteration cap, and that cap's
exhaustion must be handled by a sound fallback (`FallbackSound`: a reference step — restoration is
one — or an unchanged modelled state, e.g. a stop or a hand-off to an outer loop). The funnel's restoration postcondition is also different:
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
- `T4_lemma1` gives Lemma 1 with `M = M_g + Λθ_max`, where θ_k < θ_max is T1 (iv). It needs BOTH a
  bound `M_g` on the true objective slope and the multiplier bound `Λ`: bounded multipliers control
  only the `λᵀc` term. `T4_lemma4` shows the two models coincide at feasible points.

**Non-monotone filter events (`FilterEvents`).**
- `Shrink F G` (`F_0 ⊆ G ⊆ F`, `G` up-closed) models the effect of hven's clear and retraction (not
  their triggers). `shrink_keeps`: T1 (i) membership, (iii) up-closedness and (iv) `θ < θ_max`
  survive every shrink. `shrink_not_monotone`: (ii) does not survive.
- `filter_no_cycle_of_member` and `filter_no_cycle_tail`: no-cycling holds for any run that, from
  some index on, is a reference run from an admissible state. So it survives finitely many
  clears, retractions and restarts. `T1_after_restart`: after a `reset_bounds` re-initialization
  (`FilterInit` for the new constants) T1 holds again from that index.
- (B) `clear_cycle_counterexample`: in the ABSTRACT clear relation, with infinitely many clears,
  no-cycling FAILS: for every `θ_max > 0` there is a run (h-type step, clear, repeat) from `F_0`
  that is periodic in `(θ, φ)` with period 4 and has `θ` bounded away from 0. A valid abstract
  warning, not a fixed-phase hven run: hven clears only after `kFilterResetTrigger = 5` successive
  filter rejections, at most `kFilterMaxResets = 5` times per phase
  (`ipm_solver_globalization.cpp:2145-2150`); `reset_bounds` zeroes the count (`:2054-2059`) and
  is reached through `reset()` on two channels, a μ change and a feasibility-phase entry
  (`notify_switch_to_feasibility`, `:2225-2257`; the exit restores the stashed optimality-phase
  count, `:2286-2289`). So unbounded clears need unboundedly many reset epochs (μ changes or
  feasibility-phase entries); one shipped solve is finite (its iteration budget), so the run is not
  reachable in one solve. The witness models neither the phase triggers, nor the entry/exit filter
  augmentations, nor the cross-segment merit: across μ-phases φ_μ changes where the instance keeps
  φ fixed.

**G1: width-update lemmas (`FunnelRate`).** `ρ = 1 − (1−β)(1−κ)` (`ρ_lt_one`, `ρ_pos`, `β_le_ρ`).
- `klv_contract` (IPM C.10a): under the published (13), an accepted h-type step (`h(x̂) ≤ βτ`)
  gives `τ⁺ ≤ ρτ`, with no hypothesis on the current point.
- `max_contract` (C.10b): under the max form (KLV24 (14); the algebraic form of GT10 (2.41) with
  `κ_tx1 = β`, not identity of the complete algorithms), the same bound PROVIDED `h_k ≤ τ`.
  `max_contract_needs_membership`: without it the width can grow (static witness; `F2_width_grows`
  is the run-reached one).
- `gt_monotone`, `gt_contract`: GT10's own (2.41) gives only monotonicity under its invariant
  `θ(x) ≤ θ^max`. With a KLV-style h-type gate it contracts by `max(κ_tx1, 1−(1−β)(1−κ_tx2))`.
- Eq. (13) re-base, pointwise and gate-free: `rebase_widens` (if `h_r > τ` it widens by exactly
  `(1−κ)(h_r − τ)` and leaves the resumed point outside by exactly `κ(h_r − τ)`), `rebase_le_iff`
  (`τ⁺ ≤ τ ↔ h_r ≤ τ`), `rebase_feasibility_arm` (with `h_r ≤ E`: `τ⁺ − τ ≤ (1−κ)E`,
  non-expansive if `E ≤ τ`), `l1_le_card_mul` (`ℓ₁ ≤ m·ℓ∞`, so `E = (m_E + m_I)·ε_feas`), and
  `klv_width_below` (h-type steps to feasible points give `τ_n = κⁿτ_0`, below any `E > 0`; the
  safety hypothesis `τ ≥ E` is not maintained).
- The three candidate repairs, pointwise, under their OWN weak guards (B): `clamp_le`,
  `clamp_member_iff`, `clamp_no_contraction` (the clamp never widens, restores membership only if
  it was already there, and gives no contraction); `klvExit` (= C.11a: KLV's exit test gives
  membership, `τ⁺ ≤ ρτ` and the margin `τ⁺ − h_r ≥ κ(1−β)τ`); `flCut_member`, `flCut_le`,
  `flCut_widens`, `flCut_contract`, `flCut_no_rate` (FL02's cut always restores membership; it
  never widens under FL02's own guard `ĥ < u` but does without it; it contracts by `max(β, 1/10)`
  only if `h_r ≤ βτ`; under the guard alone there is no uniform rate). `ipmExit` (= C.11b): the
  shipped IPM exit keeps membership and monotonicity, and at `h_r = τ` gives `τ⁺ = τ`. Under hven
  SQP's ACTUAL gate these verdicts change: see `SqpResume` below.

**G2: feasibility convergence of the published funnel method (`FunnelSeq`, `FunnelConvergence`).**
- `funnel_seq_feasible` (with `funnel_seq_feasible_or_stays` and `width_tendsto_zero`): KLV24
  Theorem 1 on sequences. If from some index on `0 ≤ h_k ≤ τ_k`, `f_k ≥ L`, and each step either
  contracts `τ` by `ρ < 1` or keeps `τ` and has `c·h_k^p ≤ f_k − f_{k+1}`, then `h_k → 0`. The
  "with stays" version adds the alternative "eventually the three measures stay constant".
- (C) `KLV_theorem1`: along every run of the reference relation for the published funnel (KLV24
  (8), (9), (10), (11), (12), (13); line search, Algorithm 4 with Algorithm 2, restoration collapsed
  into the oracle step), from `τ_0 = max(τ̄, κ̄h_0)`, with `σ = η > 0` and `f` bounded below along
  the run: `h(x_k) → 0`. No hypothesis beyond the paper's. The paper's `h(k+n) ≤ βτ(k)` is
  replaced by the proved invariant `h_k ≤ τ_k`. **Model**: the theorem holds for ANY model value
  supplied to switching and Armijo alike (`LSData.model`), in particular for KLV24's quadratic
  (5b)/(6b) along the trial step (`LSData.Quadratic`); its certificate `klv_cert` reads one value.
  It does not cover a reading in which (10) is evaluated at the full step and Armijo at `αd`
  (paper finding 2).
- Generic forms for reuse: `funnel_run_feasible`, `funnel_run_feasible_or_stays`,
  `refStep_class` (the per-step (16)/(17) dichotomy), `klv_cert` (the f-type certificate
  `σδh²` from (10)+(11)).

**`SqpResume`: hven SQP's restoration resume as the code does it** (A where marked, else B).
- The relations (A): `SeedStart` (the start point: the requesting iterate, or a candidate with
  strictly lower violation; `sqp_solver.cpp:7268-7326`; an over-approximation: every code seed is a
  `SeedStart`, not conversely, since the code must take a finite, strictly less violated candidate
  while `SeedStart` also allows the requesting iterate), `ResumeObs`/`ResumeEligible` (the
  reduction arm's non-feasible, box-held, certified-nothing, not-stopped conditions;
  `:8339-8356`), `HvenResume` (feasibility arm `kkt_r.feasibility ≤ ε`; reduction arm
  `κ_r > 0 ∧ ResumeEligible ∧ h_r ≤ κ_r·h(requesting iterate)`; both re-base by Eq. (13)).
  `seedStart_le`: the start is never worse than the requesting iterate; the gate never reads it.
  `hvenResume_cases`: every resume is a `ReductionArm` step or a feasibility-arm step.
- The re-base under the actual gate, with `h_e` the requesting iterate's violation:
  - `gate_rebase_bound`: `τ⁺ ≤ (1−κ)κ_r h_e + κτ`, i.e. `τ⁺ − τ ≤ (1−κ)(κ_r h_e − τ)`.
  - `gate_contract`: if `h_e ≤ τ` (requesting iterate inside the funnel) and `0 ≤ κ_r < 1`, then
    `h_r ≤ τ⁺ ≤ (κ + (1−κ)κ_r)τ` (`ρr`, `ρr_lt_one`; 0.55 at hven's `κ = 0.5`, `κ_r = 0.1`).
  - `gate_widen_iff`: some admissible `h_r` widens the funnel iff `τ < κ_r h_e` — at the default,
    iff the requesting iterate carries `h_e > 10τ`. A large candidate start cannot cause it.
  - `gate_uniform_iff`: every admissible `h_r` gives `τ⁺ ≤ (κ + (1−κ)c)τ` iff `κ_r h_e ≤ cτ`; so
    "never widens" iff `κ_r h_e ≤ τ`, and contraction by `ρr` whenever `h_e ≤ τ`.
  - Repairs under the gate, from inside the funnel: `clamp_gate` (the clamp is inactive, equals the
    re-base and contracts by `ρr`), `flCut_gate` (FL02's cut: membership and contraction by
    `max(κ_r, 1/10)`), `flCut_gate_eq` (at `κ_r ≤ 1/10` the cut is exactly `τ/10`),
    `gate_implies_klvExit` (for `κ_r ≤ β`, hven's gate implies KLV's exit test, so `klvExit`
    applies). They differ only when `h_e > τ`, where KLV's test still bounds `h_r ≤ βτ` and hven's
    gate does not.
- Runs:
  - (B, conditional) `sqp_capped_resume_outcome_of_reference_steps`: the rule, given that all
    other accepted steps are reference steps. If every accepted transition is a published-funnel
    reference step or an `HvenResume` (either arm), and resumes are capped (at most
    `max_restoration_entries` per solve), then the resumes stop and, with `f` bounded below,
    `h → 0` — no membership hypothesis (via `eventually_of_count_le` and
    `resume_finite_theorem1`). A refused later request ends the solve (a finite run).
  - (B, conditional) `sqp_capped_resume_outcome_of_eventual_reference_steps`: the same conclusion
    when that transition hypothesis holds only from some index on, i.e. when every transition
    outside it occurs only finitely often (the prefix is arbitrary).
  - **Verdict for hven's SQP resume AS SHIPPED: not established.** The hypothesis of the first
    theorem fails for three kinds of accepted transition the driver takes (model–code item 16):
    warm full-step accepts (`src/sqp/globalization/funnel.cpp:58-60` returns an accept before every
    funnel test while the mode is armed; `warm_full_step` defaults to true,
    `include/hven/sqp/sqp_options.h:166`), the watchdog restore (`sqp_solver.cpp:9456-9513`), and
    unjudged zero-step commits (`sqp_solver.cpp:11224-11226`, `:11250-11252`, `:11298-11302`). The
    second theorem's hypothesis needs these to be finitely many: the watchdog restore happens at
    most once per solve, but full-step mode and zero-step commits have no per-solve bound
    independent of the iteration budget. Failed-QP, elastic, SOC and ordinary trust-region accepts
    are judged by the funnel and fit `RefStep`.
  - (B) `reduction_theorem1`: reference steps plus UNCAPPED reduction-arm resumes under the actual
    gate, from inside the funnel, with `f` bounded below: `h → 0`. Membership is preserved by both
    kinds of step, so every resume contracts by `ρr`. The reduction arm would be safe without the
    cap.

**G4: the feasibility half of the filter method (`FilterFeasibility`).**
- (C) `WB_theorem1` (W&B05 Theorem 1): along every reference filter run from `F_0`, with `η > 0`,
  `φ` bounded below along the run, the linear model (10) (`D.Linear s`) and its slope bounded
  (`|g_kᵀd_k| ≤ M`, W&B05 Lemma 1): `θ(x_k) → 0`. W&B05 Lemma 4 is not needed for this half.
- `filter_step_class` (Lemma 5's (31) with `c = ηδM^{1−s_f}`, via `wb_cert`), `filter_separation`
  (later iterates avoid an augmenting iterate's region), `filter_aug_finite` (Lemma 6: for each
  `ε > 0`, finitely many augmentations at θ ≥ ε). Lemma 6 is proved by pigeonhole on the θ-axis.
  It needs φ bounded below only, as W&B05 states it, not the packing argument of Fletcher, Leyffer
  & Toint that W&B05 cite. The (32)–(35) subsequence argument is replaced by a direct descent chain.

**Which results depend on the model's form.** Independent of linearity (any model value read alike
by switching and Armijo): `klv_cert`, `KLV_theorem1`, `max_theorem1`, `cap_theorem1`,
`funnel_run_feasible(_or_stays)`, `refStep_class`, `wipe_theorem1`, `resume_finite_theorem1`,
`resume_contractive_theorem1`, everything in `FunnelSeq`, `FunnelRate` and `SqpResume`, every
membership and width lemma in `Funnel`, the filter invariant T1, `filter_step_cases`,
`filter_no_cycle` (hypothesis stated on the model value), `FilterEvents`, and
`funnelAlphaMin_nonpos_inside`. Dependent on the LINEAR model (W&B05 (10), hypothesis
`D.Linear s` or a scalar slope): `wb_cert`, `wb_cert_alphaMin`, `wb_theorem1`, `ipm_cap_theorem1`,
`filter_step_class`, `WB_theorem1`, `wb_unbounded_slope_counterexample`, the filter α_min lemmas,
and `funnelAlphaMin`, `funnelAlphaMin_no_switching`, `funnelAlphaMin_model_fails` (the latter
carried to the quadratic model only for nonnegative curvature, `funnelAlphaMin_no_switching_quad`).
The W&B-form results are about W&B05's own linear model and hven's IPM `dirderiv` model, which is
linear; they are not claimed for KLV24's quadratic model.

**G3: hven's shipped variants (`FunnelConvergence`, `FunnelVariants`, `SqpResume`).** Kind: A = hven
as shipped (code-cited relation + reachability), B = the rule in the abstract, C = the published
method.

| Deviation | Kind | Verdict | Theorem or counterexample | What the code must do |
|---|---|---|---|---|
| (a) max-form width update (IPM "standard") | B | preserved under membership and a sound fallback | `max_theorem1`; capped loop: `cap_theorem1` (`h → 0` or the three measures eventually constant) | keep `h_k ≤ τ_k`; the shipped commit fallback breaks it (`F2_commit_not_sound`, A for the acceptance core), so the fallback must satisfy `FallbackSound`: a reference step (restoration is one) or an unchanged modelled state (a stop or a hand-off to an outer loop) |
| (b) W&B05 (9) switching in place of KLV24 (10) (IPM) | B | preserved under H | `wb_theorem1` (H: linear model with slope bounded along the run), `wb_cert`; or every accepted f-type `α ≥ α_min > 0` (`wb_cert_alphaMin`, = C.9a); the unrestricted relation needs one of the two (`wb_unbounded_slope_counterexample`, a run with `α_k → 0`; not a capped-hven run) | either a bound on the true objective slope PLUS bounded multipliers (`T4_lemma1`), or a positive accepted-step floor whose exhaustion goes to a sound fallback (`FallbackSound`: a reference step such as restoration, or an unchanged modelled state). hven's capped ladder `r^j, j < N` already supplies the floor `r^{N−1}` once its fallback is sound |
| (a)+(b) together | B | preserved under H | `ipm_cap_theorem1` (`h → 0` or the three measures eventually constant) | a sound fallback, and either H or (via the ladder floor) nothing more |
| (c) μ-event width wipe (IPM), finitely many | B | preserved | `wipe_theorem1` | nothing |
| (c) infinitely many wipes to `max(τ̄, κ̄θ) ≥ τ̄` | B | not preserved in the abstract wipe relation | `wipe_floor_counterexample` (h-type step, wipe, repeat: `h ≡ βτ̄`) | **no code verdict.** Sufficient repairs in the abstract wipe relation are finitely many wipes or a wipe bound tending to zero (`wipe_theorem1`). An hven verdict additionally requires the μ-event trigger, the θ–μ relation at events, the μ schedule and the cross-segment change of φ_μ (model–code items 12–13). Reachability: the number of μ-events per solve is bounded only by the iteration budget |
| (d) SQP resume, as shipped | B (conditional) | **not established** as shipped; preserved under the hypothesis that every other accepted transition is a reference step (or, for the second theorem, that the others are finitely many) | `sqp_capped_resume_outcome_of_reference_steps`, `sqp_capped_resume_outcome_of_eventual_reference_steps` (resumes capped at `max_restoration_entries`, default 10 per solve; then `resume_finite_theorem1`, no membership needed); a refused later request ends the solve (finite run). The hypothesis fails for warm full-step accepts (`funnel.cpp:58-60`; no per-solve bound independent of the budget), the watchdog restore (`sqp_solver.cpp:9456-9513`; at most once per solve) and unjudged zero-step commits (`sqp_solver.cpp:11224-11226`, `:11250-11252`, `:11298-11302`; no per-solve bound found) — item 16 | establish (or enforce) that full-step mode and zero-step commits occur finitely often, or extend the run relation to cover them (stated, not proved) |
| (d) reduction arm as a rule, uncapped | B | preserved, contraction `κ + (1−κ)κ_r` | `reduction_theorem1`, `gate_contract` | nothing |
| (d) reduction arm from a requesting iterate outside the funnel | B | widens iff `τ < κ_r h_e` (default: `h_e > 10τ`), by at most `(1−κ)(κ_r h_e − τ)` | `gate_widen_iff`, `gate_rebase_bound`, `gate_uniform_iff` | nothing for convergence under the cap, given the transition hypothesis (`sqp_capped_resume_outcome_of_reference_steps`); KLV's exit test (`h_r ≤ β·min(τ, h_e)`) would also bound this case |
| (d) feasibility arm | B | can widen iff `h_r > τ`, by at most `(1−κ)E` | `rebase_le_iff`, `rebase_feasibility_arm`, `klv_width_below` | nothing under the cap; run-level effect of an uncapped feasibility arm not proved (stated, not proved) |
| (d) repairs under the actual gate (clamp, FL02 cut, KLV exit) | B | each contracts from inside the funnel; clamp inactive, cut `= τ/10` at `κ_r ≤ 1/10`, KLV test implied for `κ_r ≤ β` | `clamp_gate`, `flCut_gate`, `flCut_gate_eq`, `gate_implies_klvExit` | none needed for the reduction arm |
| (d) a hypothetical candidate-relative uncapped gate | B | not preserved | `candResume_counterexample` and the `candResume_*` instances | not an hven rule (Review history) |
| watchdog exit (clamp, `sqp_solver.cpp:9456-9513`) | B | never widens; membership iff `h_best ≤ τ`; no contraction | `clamp_le`, `clamp_member_iff`, `clamp_no_contraction` | nothing (one exit per solve at most: armed only at funnel start on a warm-state ingest, `:9373`, `:9412-9416`); this does not bound how long full-step mode lasts before it |

Scope of every counterexample: a legitimate run of the relation (the Lean model of the variant) on
which the theorem's conclusion fails. The instances are abstract (`LSData` on a small point type,
chosen measure tables), not C² problems, and nothing is claimed about hven's behaviour on a
problem. A counterexample about hven additionally needs the relation to match the code at the
disputed transition and the run to be reachable in one solve; only T2 and F2 meet the first for
the acceptance core, and none is a full-solver execution.

## Stated, not proved

- **Bounded multipliers PLUS a bounded true slope suffice (entry 30).** This is W&B05 Theorems 1–2
  for Algorithm I (barrier version, Assumptions B) with the model `α(gᵀd − λᵀc)`, the measure φ_μ,
  `sup‖λ_k‖∞ < ∞` and a bound on the true objective slope (or the compactness/direction
  assumptions that give one). The proof obligations, each needed with the extra `Λαθ_k` term:
  - Lemma 2: `m_k(α) ≤ −αε₂` near feasibility. This needs `Λθ_k ≤ ε₂/2` eventually, which uses
    θ_k → 0 (Theorem 1).
  - Lemma 3: (27b) replaced by `T4_bounded_multipliers`. Done abstractly.
  - Lemmas 7, 9 and 10: the step size is bounded below and the Armijo/switching thresholds are
    reachable. The extra first-order term must be absorbed into c₃ on subsequences with θ → 0, as
    §4.1 argues for (56).
  - α_min must be computed from the same model (§2.3).
  - Theorem 1 uses only (31), which survives verbatim (`refStep_dichotomy`).
  - Theorem 1 (feasibility) is proved abstractly under bounded slope (`WB_theorem1`). For hven's
    model the slope bound is `T4_lemma1`'s, which needs both bounds.
- **Optimality halves of either method** (W&B05 Theorem 2; KLV24 Theorem 2, trust region only).
  Not attempted; the last section covers them.
- **C.9b as the audit poses it (θ → 0 across μ-segments under the monitored governor's schedule).**
  Settled only in the abstract wipe relation: `wipe_theorem1` (a vanishing wipe bound or finitely
  many wipes suffice) and `wipe_floor_counterexample` (a fixed floor, with wipes allowed after
  every step and φ fixed, does not). Obligations for an hven verdict: model the μ-event predicate
  (`ipm_solver.cpp:4416-4418`, events set at `ipm_solver_globalization.cpp:2389-2395` and
  `:2407-2413`), the gate `sub_err ≤ 10μ` at monotone advances (`:2389`) and its absence at
  free→monotone handoffs, the μ schedule and its floor, and the change of φ_μ across segments.
- **The feasibility arm of the SQP resume at run level, uncapped.** It is covered pointwise only
  (`rebase_feasibility_arm`). Infinitely many feasibility-arm resumes with `h_r ≤ E` are harmless
  for `h → 0` only if the resumed `h_r → 0`, which nothing in the arm forces. Not reachable in one
  shipped solve (cap).
- **The requesting iterate's membership in hven SQP.** `gate_contract` and `reduction_theorem1`
  need `h_e ≤ τ` at a resume's requesting iterate. It holds after any ordinary step
  (`klv_refStep_member`) and at the first entry (KLV24 (9)); the entry rule's "a step accepted since
  the previous resume" (`restoration.h:129-132`) makes every later request follow an accepted
  step. Whether every accepted step is a reference step (warm full-step accepts and unjudged
  zero-step commits are not, item 16) is a code fact, not proved here.
- **hven SQP's resume outcome as shipped.** Proved only conditionally
  (`sqp_capped_resume_outcome_of_reference_steps`,
  `sqp_capped_resume_outcome_of_eventual_reference_steps`). Obligations for a shipped verdict
  (model–code item 16): a per-solve bound on warm full-step accepts (or a proof that they are
  reference steps, or a run relation that includes them with its own argument); a per-solve bound on
  unjudged zero-step commits (or a near-stay theorem for steps within the no-motion tolerance with
  the width unchanged); the watchdog restore needs nothing beyond the finite-prefix theorem, since
  it happens at most once.
- **Restoration termination (well-definedness).** KLV24 Lemma 5 for the line search, and W&B05's
  well-definedness of step 8, are assumed through the oracle. An infinite restoration phase is
  KLV24 Theorem 2's outcome 1 and is outside every theorem here. hven's phase has its own budget.

## Findings: corrections to the papers and the audits

Papers:
1. **KLV24 Theorem 1's standing hypothesis: a defect in applicability — the printed conditional
   theorem is not false.** It assumes `h(k+n) ≤ βτ(k)` for all `k, n`. An f-type step only
   requires (8), `h ≤ τ`, so `h(k+1) ∈ (βτ(k), τ(k)]` is legal. The theorem is true under its
   hypothesis, but the hypothesis is not an invariant of Algorithm 2, so the theorem does not apply
   to all runs it is meant for. The proof needs only `h(k) ≤ τ(k)` (the §2.4.2 invariant), used
   implicitly in case 1 to pass from `τ → 0` to `h → 0`. `KLV_theorem1` states and proves that
   version.
2. **(17) under the line-search reading (model scaling along α).** In Algorithm 2 (10) and (11)
   read the same `Δm_f(d)`, and (17) follows directly. The ambiguity is confined to the line
   search: `f(k) − f(k+1) ≥ σδh²` follows from (10)+(11) when both read the predicted reduction of
   the same trial step, as Uno does (`a51dab43`, `SwitchingMethod::switching_condition`); the
   proof's line-search remark instead reads (10) at the full step and needs `α ≥ α_min > 0` on every
   f-type step, so the constant gains a factor `α_min`. Both readings are covered: `klv_cert` (any
   model, including the quadratic one) for the first, `wb_cert_alphaMin` (with `s_f = 1`) for the
   second.
3. **Restoration is outside (16)/(17).** Restoration iterates may raise `f`. The theorem concerns
   the optimality-phase sequence with each restoration phase collapsed into one step. KLV24's exit
   test makes that step an h-type step (`klvExit`), and an infinite restoration phase is
   Theorem 2's outcome 1. The statement does not say this.
4. **GT10 (2.41) and KLV24 (14) are not the shipped "standard" rule verbatim.** GT10's
   c-iteration has no `θ⁺ ≤ βθ^max` gate and its update gives monotonicity only (`gt_monotone`),
   with no uniform rate. The `else βτ` branch (when `θ⁺ > θ`) is Uno's addition. The rate `ρ`
   needs the KLV24 (12) gate plus membership (`max_contract`, `gt_contract`).
5. **W&B05 (8)/(13) boundary.** See T0: a boundary inconsistency fixed by compatible strictness.

Audits (branch `mac/design-departures-audit` @ def47e84a):
6. **SQP F2's "iff" should be "if".** The feasibility-arm re-base is non-expansive iff `h_r ≤ τ`
   (`rebase_le_iff`). `τ ≥ (m_E+m_I)·ε_feas` is sufficient, not necessary. The widening bound
   sharpens to `(1−κ)(E − τ)` (`rebase_feasibility_arm` proves the stated `(1−κ)E` for `τ ≥ 0`).
7. **SQP F1/F3 and entry 31, corrected.** The reduction arm is gated relative to the REQUESTING
   iterate, so from inside the funnel it always contracts (`gate_contract`), and it can widen only
   from a requesting iterate with `h_e > τ/κ_r` (`gate_widen_iff`). Resumes are capped per solve,
   so the resume preserves feasibility convergence UNDER THE HYPOTHESIS that every other accepted
   transition is a reference step, or that the others are finitely many
   (`sqp_capped_resume_outcome_of_reference_steps`,
   `sqp_capped_resume_outcome_of_eventual_reference_steps`; conditional, kind B). For hven's SQP AS
   SHIPPED this is not established: the hypothesis fails for warm full-step accepts, the watchdog
   restore (at most once per solve) and unjudged zero-step commits (full-step mode and zero-step
   commits have no per-solve bound independent of the iteration budget; model–code item 16).
   Under the actual gate all three candidate fixes contract from inside the funnel (`clamp_gate`,
   `flCut_gate`, `gate_implies_klvExit`); none is needed for the reduction arm. An earlier
   revision of this file stated the opposite (only KLV's exit test restores the guarantee); that
   statement was about a candidate-relative gate hven does not have and is withdrawn (Review
   history). F3's "no resume-widening event" hypothesis remains insufficient for a hypothetical
   uncapped rule (`candResume_clamp_counterexample` never widens), which is a statement about that
   rule only.
8. **IPM C.9b is answered only in the abstract wipe relation.** A fixed wipe floor admits an
   abstract run with `h` bounded away from 0 (`wipe_floor_counterexample`); a wipe value tending
   to zero, or finitely many wipes, suffices (`wipe_theorem1`). Whether hven's μ-event schedule
   admits the failing run is open (stated, not proved).
9. **IPM C.9a is correct** and proved (`wb_cert_alphaMin`). There is also an α_min-free
   alternative under a slope bound (`wb_cert`). The conclusion holds for the hybrid funnel only
   with a sound fallback (`ipm_cap_theorem1`).
10. **IPM C.10a/b/c and C.11a/b are correct as stated** (`klv_contract`, `max_contract`,
    `max_contract_needs_membership` with `F2_run`, `klvExit`, `ipmExit`). C.11a's membership needs
    `θ̂ ≥ 0`, which holds for a violation measure.
11. **C.2 F6** lists "every accepted f-type step has α ≥ α_min". Under the trial-step reading of
    (10) (finding 2) this is not needed for F6. It is needed under the full-step reading and for
    the W&B05-form switching without a slope bound (`wb_unbounded_slope_counterexample`).

## The model–code gap (each item is a candidate test or assert)

The proofs assume the following facts about hven's code. None is checked by the proofs. Citations
are to the hven tree at `m8-api-round` @ a1bcf9a30 (items 1–8 were taken at origin/m8). The
`sqp_solver.cpp` citations were re-read from the commit itself (`git show a1bcf9a30:<path>`), not
from a working tree.

1. Acceptance in `BacktrackingLineSearch::generic_line_search`
   (`src/ipm/ipm_solver_globalization.cpp:1029`) is exactly `FStep ∨ HStep` with:
   - `member` = `Filter::acceptable` plus the θ_max ceiling (for the funnel the ceiling is NOT in
     the model, see item 14);
   - `switching` = `compute_switching_holds` (W&B05 (9) with s_f = 2.3, s_θ = 1.1, δ = 1, gated by
     θ ≤ θ_min, Remark 4);
   - Armijo = `armijo_holds`;
   - `hProgress` = `is_acceptable_to_current`. The code's extra objective-max-increase rule only
     makes acceptance stricter.
2. The filter entry added on an h-type accept is the open corner `((1−γ_θ)θ_k, φ_k − γ_φθ_k)` of
   the **current** iterate (`Filter::augment`), and nothing else ever adds entries.
3. The filter only grows within a fixed-μ phase. The code departs from this, outside the reference
   relation: `kFilterResetTrigger` / `kFilterMaxResets` (≤ 5 clears per phase, `:2145-2150`),
   `restore_acceptance_state` (retraction) and `reset_bounds` on μ changes (count zeroed at
   `:2059`). `FilterEvents` states what each event's EFFECT preserves and breaks; the triggers are
   not modelled (`Shrink` may fire at any step).
4. Trials are `α_j = 2^{-j}` for `j < max_line_search_backtracks` (default 2), and the first
   acceptance is taken. On exhaustion the loop returns `α = 2^{-N}`, `NoopRecovery` answers
   `kAcceptAsIs`, and `XSL += alpha * DXSL` commits (`src/ipm/ipm_solver.cpp:5122-5123`) with no
   filter update. This is `commitFb`. The ladder's smallest rung `2^{-(N−1)}` is a positive floor on
   accepted step sizes (relevant to (b)).
5. The same scalar `dirderiv` feeds switching, Armijo and (after a repair) α_min: the IPM model is
   linear, `LSData.Linear D dirderiv`.
6. θ = ‖c‖₁ (after the slack reset) and φ = `prim_obj + barr_obj`. The current measures used for
   augmentation are those of the committed iterate.
7. Funnel (`funnel_acceptance.h`): `member` is θ ≤ τ, `hProgress` is θ ≤ βτ, and the update is the
   max form. Switching is the W&B05-form test shared with the filter, not KLV24 (10).
8. IPM restoration, when enabled, exits only when `is_infeasibility_sufficiently_reduced` holds and
   the strategy admits the point (the oracle postcondition), but the funnel's exit update is the
   Eq. (13) re-base of the stashed width (`ipm_solver_globalization.cpp:2011-2032`), not the max
   form `RefStep.restore` applies with the max-form strategy (ordinary updates `:1939-1953`).
9. Convergence-layer assumptions. `KLV_theorem1` and its variants read `f` as the merit function
   φ of one fixed problem. For the IPM that is φ_μ, so these results hold per μ-segment unless
   stated (`wipe_theorem1` allows φ to change at wipes). `hbdd` (φ bounded below along the run)
   follows from KLV24 Assumption 1 / W&B05 G1 and is not checked by the code. The slope bound
   `|g_kᵀd_k| ≤ M` (`wb_theorem1`, `ipm_cap_theorem1`, `WB_theorem1`) holds for hven's Lagrangian
   model only with a bound on the TRUE objective slope AND bounded multipliers (`T4_lemma1`). Audit
   entries 11/20 permit unbounded multipliers.
10. hven SQP (`funnel.cpp:62-114`): `member` is h ≤ τ, `hProgress` is h ≤ βτ, the update is (13),
    and the switching is KLV24 (10) on `pred_df`, the QUADRATIC predicted decrease of the step it
    judges (`sqp_solver.cpp:1219-1227`, fed at `:11196-11201`): `LSData.model` with
    `LSData.Quadratic`. hven SQP judges the full step of a radius-limited QP (no backtracking α), so
    its `α` is the trial-family index; second-order-correction trials are not modelled separately.
    The resume is `SqpResume.HvenResume`. Full-step mode (audit
    F5) and its watchdog exit (`sqp_solver.cpp:9456-9513`, clamp) are outside the run model: no
    inequality constrains committed iterates while the mode is armed (item 16).
11. **SQP restoration entries are capped per solve**: `max_restoration_entries`, default 10, `0`
    refuses (`include/hven/sqp/sqp_options.h:541-555`; `restoration.h:129-132`; applied
    `sqp_solver.cpp:7116-7122`, counted `:7166`); a refused request ends the solve
    `kNumericalError`/`kRestorationRefused` (`:7122-7146`). Hence finitely many resumes in one
    solve, independent of the iteration budget.
12. **SQP reduction baseline and seed.** The gate compares `h_r` with the REQUESTING iterate's
    violation (`sqp_solver.cpp:7263-7266`, `:8349`); a candidate only seeds the phase's start, iff
    finite and strictly less violated (`:7268-7326`; `SeedStart` over-approximates this). The seed guard compares caller-unit
    violations, the gate engine-unit ones (equal without row scaling).
13. **IPM μ-event wipe.** `FunnelAcceptance::reset_bounds` restores the `∞` sentinel and the next
    capture sets `τ = max(τ̄, κ̄θ)` with compile-time `τ̄ = 1.0`, `κ̄ = 1.5`
    (`ipm_solver_globalization.cpp:1904-1921`, `funnel_acceptance.h:14-17`) — the formula of
    `wipe_floor_counterexample` with `ω = τ̄`. It is not tied to μ. It fires when
    `acceptance_->reset()` runs on a μ-event (`ipm_solver.cpp:4416-4418`): a monotone advance, gated
    on `sub_err ≤ 10μ` (`ipm_solver_globalization.cpp:2389-2395`, so κ̄θ vanishes with μ on that
    channel), or a free→monotone handoff, which re-derives μ with no θ gate (`:2407-2413`). The
    number of μ-events per solve is bounded only by `max_iterations`. φ_μ changes at each event.
    None of the trigger, the coupling, the schedule or the changing objective is in the model.
14. **IPM funnel θ_max ceiling** (`ipm_solver_globalization.cpp:1833-1854`) is checked before
    funnel membership and is absent from `FunnelParams.strategy`.
15. **Exact arithmetic.** Lean does not model floating-point finiteness checks, overflow or
    comparison tolerances (see "The model").
16. **hven SQP accepted transitions outside `RefStep` and `HvenResume`** (all at
    `m8-api-round` @ a1bcf9a30). These are why the SQP resume theorems are conditional (kind B):
    - *Warm full-step accepts.* While full-step mode is armed, `FunnelStrategy::judge` returns
      `kAcceptObjectiveStep` after the non-finite guard and before every Algorithm 2 test
      (`src/sqp/globalization/funnel.cpp:58-60`); the width is not touched. Armed once, at funnel
      start (`sqp_solver.cpp:9373`), on a warm-state ingest with `warm_full_step` on
      (`:9412-9416`; default true, `include/hven/sqp/sqp_options.h:166`). It ends only at the
      watchdog exit (`:9456-9513`) or a restoration resume (`:8388`, and `funnel.cpp:132`). **No
      per-solve bound independent of the iteration budget**: the watchdog fires after
      `kWarmResidualGrowthMax = 2` majors of growth in a row or `kWarmFullStepWindow = 5` majors
      without a new best (`include/hven/sqp/sqp_solver_types.h:49`, `:54`), and every new best
      resets the window (`sqp_solver.cpp:9438-9444`).
    - *The watchdog restore* (`sqp_solver.cpp:9456-9513`): moves the iterate to the best one seen
      and re-bases with `min(h_best, τ)`. **At most once per solve** (armed only at funnel start,
      cleared at `:9513`, never re-armed).
    - *Unjudged zero-step commits* (`sqp_solver.cpp:11224-11226`, `:11250-11252`,
      `:11298-11302`): a step that passes the QP no-motion test with the radius inactive is
      accepted without calling `judge`, unless it is the elastic-exhaustion case (routed to
      restoration, `:11248-11250`) or the equality-basis hand-off (`:11236-11242`, no commit). The
      funnel width is unchanged (`note_unjudged_commit` only clears the retraction flag,
      `include/hven/detail/sqp/globalization/funnel.h:451`), but the commit is NOT an exact stay:
      it installs `x + p` (`:11193`, `:11966`) with `‖p‖∞` at most the no-motion tolerance
      (`include/hven/detail/qp/qp_problem.h:212-214`), so `h` and `f` may change. Hence no stay
      constructor is modelled for it. **No per-solve bound found** independent of the iteration
      budget.
    Failed-QP steps (`sqp_solver.cpp:10981-11044`, judged by the unchanged funnel), elastic
    trials and SOC trials (judged by the same tests) and ordinary trust-region accepts fit
    `RefStep` with `α` as the trial-family index.

Suggested Debug asserts:
- At the top of each IPM iteration, `filter.acceptable(φ_k, θ_k)` (filter) or `θ_k ≤ τ_k`
  (funnel). A violation is reachable on the commit path in the model (the T2/F2 runs); it has not
  been observed in an hven run, because no probe has instrumented it.
- After a repair, `!Citer.accepted ⇒` restoration invoked, solve stopped, or α = 0.
- hven SQP, at a restoration request: `h(requesting iterate) ≤ τ` (the hypothesis of
  `gate_contract`); a violation is exactly the case in which a reduction resume can widen.

Suggested counter: committed-but-rejected steps (audit entry 29, experiment ii).

## Review history

An independent review of statement faithfulness (against the papers and the hven code) found two
blockers and two major issues in the revision at `95b796503`. Resolutions:
- **B1, wrong resume gate.** The relation then called `ReductionResume` measured restoration
  progress against a rejected trial; hven measures it against the requesting iterate, and a
  rejected trial only seeds the start (and would have been refused as a seed in the witness).
  Resolved: hven's resume is modelled clause by clause with code citations (`SqpResume`); the
  old relation is renamed `CandidateRelativeResume` and its counterexamples `candResume_*`,
  relabelled as statements about a hypothetical gate; new lemmas characterize the actual gate
  (`gate_contract`, `gate_widen_iff`, `gate_uniform_iff`, the repairs under the gate) and the
  shipped and uncapped run-level outcomes (`sqp_shipped_resume_outcome`, `reduction_theorem1`).
  The verdict for hven reversed: the shipped resume preserves feasibility convergence.
- **B2, reachability.** "Infinitely many resumes, as shipped" was unreachable in one solve
  (`max_restoration_entries`). Resolved: every "infinitely many" hypothesis now carries the code
  fact that bounds it (cap, budget, schedule) or "not established"; recurring-event results are
  labelled rule-level (B).
- **M1, linear model.** `LSData` fixed the model `α · slope`, while KLV24 (and hven SQP) use a
  quadratic one. Resolved: `LSData` now carries a model value `model x α`; the KLV/funnel results
  hold for any model read alike by switching and Armijo; the W&B results take `D.Linear s`; the
  funnel α_min is relabelled "linearized line-search model" with its quadratic carry-over
  (`funnelAlphaMin_no_switching_quad`, `quad_switching_negcurv`); "exact transcription" is
  withdrawn.
- **M2, wipe and clear verdicts.** The fixed-floor wipe counterexample was presented as a
  necessary code change. Resolved: the G3 cell now states sufficient repairs in the abstract wipe
  relation and that an hven verdict needs the μ-event trigger and cross-segment merit changes
  (model–code item 13); `clear_cycle_counterexample` and `wb_unbounded_slope_counterexample` are
  labelled abstract (not fixed-phase / not capped-hven runs).
- Minor findings were applied as wording corrections: the independent true-slope bound beside
  bounded multipliers; the IPM funnel's θ_max ceiling and its Eq. (13) restoration exit disclosed;
  `SeqStay` described as constancy of three measures; the W&B boundary case no longer called
  "measure zero"; exact-real semantics disclosed; KLV24 Theorem 1 described as a defect in
  applicability; the (17) finding narrowed to the line-search reading.

A scoped re-review of the revision at `f82ccb4d1` found no blocker, one major issue and three
minor ones. Resolutions:
- **M-R2-1, a conditional theorem labelled as shipped.** The SQP resume theorem assumed every
  accepted transition is a reference step or a capped resume, but was presented as kind A, "as
  shipped | preserved". The driver also takes warm full-step accepts, a watchdog restore and
  unjudged zero-step commits, which fit neither. Resolved: the theorem is renamed
  `sqp_capped_resume_outcome_of_reference_steps` (statement unchanged) and relabelled kind B,
  conditional; `sqp_capped_resume_outcome_of_eventual_reference_steps` adds the same conclusion
  when those transitions occur only finitely often; the verdict for the shipped SQP resume is now
  "not established", with the three transitions, their code lines and their per-solve bounds in
  model–code item 16 and a "stated, not proved" entry. No stay constructor was added for zero-step
  commits: the code installs `x + p` with `p` within the no-motion tolerance, which is not an exact
  stay.
- **N-R2-1, `SeedStart` exactness and stale citations.** `SeedStart` is now described as an
  over-approximation (every code seed is a `SeedStart`; not conversely). Every `sqp_solver.cpp`
  line citation in this directory was re-read from commit a1bcf9a30 itself; several earlier ones
  (and the re-review's suggested replacements) had been read from an uncommitted working tree
  whose lines were shifted.
- **N-R2-2, filter-clear reachability.** The clear count is renewed by `reset()` on two channels,
  μ changes and feasibility-phase entries; the note now names both. The conclusion (not reachable
  in one shipped solve) is unchanged.
- **N-R2-3, "fallback must be restoration or a stop".** Reworded everywhere to the exact
  condition `FallbackSound`: a reference step (restoration is one) or an unchanged modelled state.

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
abstract core, under explicit hypotheses (φ bounded below; for W&B-form switching, the linear
model with bounded slope).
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
5. **hven-specific links**. Bounded multipliers plus a bounded true slope for the Lagrangian
   model (C.3 / entry 30), a floor-routing (never committing) line-search exit (C.1b), the
   requesting-iterate membership behind the SQP reduction resume (stated, not proved), and a model
   of the IPM μ-event schedule (C.9b) to decide whether the wipe needs changing. Each is a code fact
   or change plus a short lemma connecting it to the hypotheses already stated here.

Rough size: items 1–3 for one method are several thousand lines of Lean (the abstract layer here is
about 1,500). The funnel trust-region chain (KLV24) is shorter than W&B05's because its state is a
scalar and its Theorem 2 argument is a radius interval. A sensible next target is KLV24 Lemmas 3
and 5 plus Theorem 2 on a concrete ℝⁿ layer, with the QP step treated as an oracle with the
postconditions of Lemma 4.

## Additions after the 2026-12-12 faithfulness review (UNREVIEWED)

Nothing above this section is modified by the entries below; every wording covered by the
2026-12-12 review and the scoped re-review stands as written. Each entry here is dated and
UNREVIEWED: its status is "proved (statement under review)". Code citations in this section are
pinned at `m8-api-round` @ f651ed1f8 (the v0.2.1 globalization-menu pin), not a1bcf9a30.

**2026-12-14 — SF-1 (`SqpQuadratic`), menu entry SF-1: KLV Theorem 1 at hven SQP's quadratic
`pred_df`.** Status: proved (statement under review). The module makes the SQP instantiation of
the model-generalized convergence layer a named artifact: `PredData` is the predicted-reduction
oracle (`ctx.pred_df` as `src/sqp/sqp_solver.cpp:11415-11416` computes it, quadratic form
`predicted_decrease` `sqp_solver.cpp:1218-1226` = KLV24 (6b)); `toLS_quadratic` connects it to
`LSData.Quadratic`; `fStep_iff_code` / `hStep_iff_code` show the model's acceptance tests are
exactly the code's tests (`funnel.cpp:63`, `:86`, `:90`, `:98` at f651ed1f8), making the
shared-model axiom definitional; `klv_cert_needs_shared_model` shows that axiom NECESSARY (with
different model values in (10) and (11), the (17) certificate fails); `sqp_funnel_invariant`,
`sqp_width_monotone`, `sqp_KLV_theorem1`, `sqp_KLV_theorem1_quadratic`, `sqp_klv_cert` are the
membership invariant, width monotonicity and h → 0 at the oracle and at its quadratic instance
(update (13), `funnel.cpp:109`). Code hypotheses H1–H7 are listed in the module docstring; the
finiteness axiom is the non-finite guard `funnel.cpp:47-52`. Kind: (A) for the acceptance-core
relation (judged commits + restoration oracle only; unjudged commits are SF-3/SF-6/SR-1's
entries, covered conditionally in `SqpResume`).

**2026-12-14 — SQ-1 layers 1+2 (`SqpCauchy`), menu entry SQ-1 / strat F12.** Status: proved
(statement under review). Kind: (B) throughout — statements about the v0.2.1 REPAIR (Cauchy
safeguard + Δ° reset, disposition LABEL+SAFEGUARD), not about shipped behaviour; the shipped
code is the gap the module header cites (`funnel.cpp:47-114` no decrease condition;
`qp_inexact_acceptance.h:39-64`; `sqp_solver.cpp:11236-11238` failed-QP gate;
`trust_region.h:28`, `:37-55`, `sqp_solver.cpp:12449` exit floor, no Δ°). Layer 1:
`CauchyContract` is GT10 (2.24)'s modified Cauchy condition (display re-verified in the held
PDF by this pass: `δ_k^{f,t} ≥ κ_tC·π_k·min(π_k/(1+‖G_k‖), Δ_k)`); `cauchy_ray_value` (the
classical Cauchy-step computation, c₁ = 1/2), `dominating_pred_contract` (any dominating step
satisfies it), `qp1d_global_contract` (the global QP solution satisfies it, 1-D model),
`contract_threshold_pos`; the F12 witness `q(d) = −d − d²/2`, `1 < Δ < 2`, `d = −Δ`:
`f12_witness_pred_neg`, `f12_witness_local_min`, `f12_witness_excluded` (every `c₁ > 0`),
`f12_global_min` + `f12_global_contract` (the same QP's global answer passes). Layer 2:
`inner_loop_finite`, `accepted_radius_lb` (`min(Δ°, γ·Δacc)`, history-independent under the
reset), `reset_radii_not_vanishing`, `reset_radii_not_summable` (the FLT02 Theorem 7
summability premise is structurally unreachable under the reset),
`carry_forward_vanishing_run` (without the reset a legal run's accepted radii tend to 0 and
are summable — the repair's justification, not an hven reachability claim). The per-major
positive acceptance radius is layer 3's analytic obligation (FLT02 Lemma 5 / KLV26 Lemma 5),
named as a hypothesis, not assumed silently. Code hypotheses C1-C4 in the module docstring.

**2026-12-14 — SR-1 (`SqpResumeClamped`), menu entry SR-1: the clamped resume re-base (conform
candidate) and the shipped form's missing invariant.** Status: proved (statement under review).
The corrected statement set (i)–(iii) the menu carries is largely this tree's existing
`SqpResume` work (the 2026-12-12 review's blockers were resolved there): (i) =
`gate_contract` + `clamp_gate` (membership at the requesting iterate forces τ⁺ ≤ 0.55τ at the
defaults and the clamp is inactive); (ii) pointwise = `gate_widen_iff` (widening only at
h_e > 10τ); (iii) = `sqp_capped_resume_outcome_of_reference_steps` /
`..._of_eventual_reference_steps` (capped resumes; conditional, kind B). NEW here:
`ClampedResume` (hven's resume, clause-by-clause as `HvenResume`, with the re-base argument
clamped `min(h_r, τ)` — the watchdog caller's own form `sqp_solver.cpp:9706-9708` applied at
`funnel.cpp:129`'s site); `clampRebase_cap` (the clamp is exactly a cap at the old width and
agrees with the shipped form iff h_r ≤ τ — it alters no contractive resume);
`clampedResume_never_widens`; `refStep_klv_width_le` (reference steps never widen, no
membership hypothesis); `clamped_run_width_mono` (KLV's run-wide τ-monotonicity restored BY
CONSTRUCTION — the invariant `rebase_widens` shows the shipped form loses);
`clamped_capped_theorem1` (h → 0 under the cap, both arms, no membership hypothesis);
`reduction_run_never_widens` (statement (ii)'s run half for the SHIPPED reduction arm: along
reference steps + gated reduction resumes from inside, membership is invariant and nothing
widens, so a widening resume is reachable only through a non-modelled transition — model–code
item 16's routes; the "only via SF-3's armed mode" identification is that lemma plus item 16's
enumeration, a code fact). Code hypotheses K1–K3 in the module docstring. SR-2's remaining
run-level composition folds in: `clamped_capped_theorem1` and the existing capped theorems
cover both arms.

**2026-12-14 — IC-3 (`IpmSlackReset`), menu entry IC-3 / ipm C.4: the two-sided slack reset,
prove-or-refute.** Status: proved (statement under review). Against the shipped
`apply_reset_slacks` (`barrier_math.h:35-55`, transcribed per component as `resetSlack`).
**(ii) REFUTED, as the menu expected**: `reset_raises_barrier` — a downward reset (`g < 0`,
`r ≤ −g < s`) strictly raises `φ_μ` by exactly `μ·ln(s/(−g)) > 0` while zeroing the same
component's measured residual (merit up, infeasibility down, one trial — the cross-contamination
WMNO06's upward-only rule avoids); `upward_reset_barrier_monotone` proves WMNO's justification
(the CONFORM candidate's guard: an upward-only reset never raises the barrier term).
**(i) SPLIT with the boundary exact**: above the floor the reset is measure-exact and
non-increasing (`reset_exact_normal`, `reset_exact_zero` — the zeroing branch lands ON the
slacked manifold, `g + s' = 0` — and `reset_measured_le`: θ_R ≤ θ componentwise, so a
(27a)-type bound transfers); AT the floor the measured θ_R is the violation of NO stored state
(`reset_zero_misreport`: measured 0, true `g + r > 0`, for `−r < g < 0`;
`reset_clamp_misreport`: measured `g + r`, true `g + s < g + r`, for `s < r`), so (27a) — a
statement relating states — cannot transfer there. Code hypotheses J1–J4 in the module
docstring.

**2026-12-14 — IU-1 (`IpmWipe`), menu entry IU-1 / ipm C.9b: the fixed wipe floor at shipped
constants, and the μ-tied repair.** Status: proved (statement under review).
`ipmWipeParams` fixes the shipped constant set (`τ̄ = 1`, `κ̄ = 3/2`, `β = 9999/10000`,
`κ = 1/2`; `funnel_acceptance.h:14-23`; the KLV δ field is inhabited by 1/2 and never consulted
by the instance). `wipe_floor_counterexample_shipped` instantiates the proved abstract
counterexample at those constants: a run of reference steps and shipped wipes
(`τ⁺ = max(1, 1.5·θ)`, `ipm_solver_globalization.cpp:1900-1921`; μ-event site
`ipm_solver.cpp:4454-4456`) with `φ ≡ 0` whose h sits at `β·τ̄ = 0.9999` forever
(`shipped_floor_level`). Kind (B): reachability in one solve is budget-bounded (model–code
item 13) — the entry's point is that only solve-finiteness stands between the code and this
run. `mu_tied_wipe_theorem1` proves the REPAIR: with the floor tied to μ
(`τ⁺ = max(c·μ⁺, κ̄·θ)`), every wipe an ADVANCE wipe (gated `θ ≤ G·μ`, shipped
`G = kBarrierTolFactor = 10`, `monitored_governor.h:31`) and the event-μ sequence tending to 0,
cross-segment `h → 0` holds (`ω_k = max(c·μ⁺_k, κ̄·G·μ_k) → 0`, then `wipe_theorem1`).
Ungated HANDOFF wipes are outside the hypothesis — the hole the menu's CONFORM disposition
(drop the wipe) closes entirely. Code hypotheses W1–W4 in the module docstring.

**2026-12-14 — IM-1 (`IpmClassicMerit`), menu entry IM-1 / strat Q11: the classic-merit
2-cycle.** Status: proved (statement under review). Against `ClassicMeritAcceptance`'s shipped
l1 variant (`ipm_solver_globalization.cpp:350-410`, acceptance `:391` `merit-decrease OR
secondary_accept`; `secondary_accept` `:261-265`; `compute_penalties` `:255-259` with `l2` the
SQUARED norm; scale `sc ≥ 0.1` always, `:361-363`). `classic_merit_two_cycle`: smooth (affine)
`f(t) = t/100`, `c(t) = (3 + 3t/2, 4 − 4t)` on ℝ, `x = 0 ≠ x′ = 1`, give
`ACC(x,x′) ∧ ACC(x′,x)` — forward through the merit arm for EVERY `sc ≥ 0.1` (`‖c‖²` falls
25 → 20.25 against a 0.01 objective rise), back through the scale-free secondary arm (`f` and
`‖c‖_∞` fall while `‖c‖²` rises: the secondary OR's two norms move oppositely). The alternating
run is an infinite accepted run with no measure decreasing monotonically — the formal retire
rationale. `secondary_not_cyclic`: the secondary arm alone is antisymmetric in `f`, so every
2-cycle mixes the arms — the defect is the disjunction, not either test. Instance slice: two
equality rows, no slacks, `λ = 0` (code hypotheses M1–M3 in the module docstring).

**2026-12-14 — SF-2 (`SqpSignature`), menu entry SF-2 / sqp-rep F4: the restoration
signature.** Status: proved (statement under review). The judge's rejection branch
(`funnel.cpp:63-77`) transcribed as a verdict function (positive-condition form of the (8)
test); `judge_eq_restore_iff` characterizes `kRestore` as (8)-failure plus the full signature.
F4(a) `no_restore_without_rejections` (no request below the count gate); F4(b)
`restore_only_outside_funnel` (a request only from a trial that failed (8) — no accepted step is
converted) and `restore_needs_signature`; F4(c) `restore_monotone_in_rejections` +
`verdict_count_independent` (the gate only delays requests; the count is read nowhere else);
F4(d) `shrink_four_iff` (`(1/2)^r ≤ 1/10 ⟺ r ≥ 4`, the `kRestoreMinRejections = 4` /
`kTrShrinkFactor = 0.5` coupling, `funnel.h:152`, `trust_region.h:28`). Fail-safety only: the
lever's value stays with the register. Code hypotheses S1–S4 in the module docstring.

**2026-12-14 — SF-4 (`SqpRetraction`), SF-5 (`SqpBoxInvariance`), SF-6 (`SqpZeroStep`),
SF-7 (`FunnelConstantsTwo`).** Status: proved (statements under review).
*SF-4* (sqp-rep #22): the retraction state machine (`funnel.h:441-451`, `funnel.cpp:38-39`)
transcribed; `retract_judge_width_id` (retraction restores the pre-judge width for every
verdict), `retract_noop_unjudged` + `retract_idempotent` (no standing judgement → no-op; a
double rollback cannot undo the previous major), `unjudged_commit_shields`
(`note_unjudged_commit` protects the older judgement), `judge_after_retract` (from the next
judge call on, the rolled-back judgement is invisible — the strategy-state half of "equals a
driver that never committed the non-finite point"; the iterate half is the driver's, pinned by
`SqpSolverNonfiniteRollback.*`). The `dynamic_cast` interface gap stays a CONFORM finding for a
second strategy, not Lean work.
*SF-5* (sqp-rep F6): `box_run_invariant` (invariant propagation over the commit-site
enumeration, one hypothesis per site — B1 QP box hard `sqp_solver.cpp:1181-1210`, B2 failed-QP
gate in-box `:1291`, B3 elastic folds TR into the original box `elastic.h:182-190`, B4
restoration carries the box + resume box conjunct `:8443`, B5 start projected);
`boxViol1_eq_zero_iff`, `h_eq_full_on_box`, `boxViol1_pos_of_outside` (the bound-free h IS the
KLV h exactly on the invariant set, and genuinely differs off it).
*SF-6* (sqp-rep #20): `zero_step_inactive_kkt` (d = 0 solving the QP with the radius INACTIVE
forces `g = 0` — the unjudged accept commits a model-stationary point, 1-D model),
`zero_step_active_not_kkt` (at `Δ = 0` a zero step is "optimal" at `g = −1`: the TR-inactive
conjunct is strictly necessary), `unjudged_zero_commit_preserves` (the exact-zero idealization
is a modelled stay; the tolerance gap remains model–code item 16's).
*SF-7* (strat F10): `hvenSqpFunnelParams` (KLV Table 1 verbatim, `funnel.h:90-113`) and the IPM
set (`IpmWipe.ipmWipeParams`); named corollaries `sqp_rho_eq` (ρ = 0.995), `ipm_rho_eq`
(ρ = 0.99995), `sqp_klv_contract`, `ipm_klv_contract`, `rho_gap` (the IPM bound is strictly
weaker) — the "which funnel" claim as a checked artifact; the constants decision stays the
register's A/B.

**2026-12-14 — SR-2, SR-3, SR-4, SR-6 (`SqpRestorationGuards`).** Status: proved (statements
under review). *SR-2* adds no new module: the run-level composition the menu asked for is
`SqpResume.clamped_capped_theorem1` / `reduction_run_never_widens` (the SR-1 row above) over the
corrected relation — closed there. *SR-3* (`restoration_entry_admissible`,
`restoration.h:129-132`, applied `sqp_solver.cpp:7214-7222`, cap `sqp_options.h:544`):
`entries_le_max` (at most `max_entries` = 10 resumes per solve), `resume_count_le_max` (the
`Finset`-count form the capped-run theorems consume), `accept_between_resumes` (the mark stored
at a resume survives to the next, so admissibility forces a strictly larger accepted count — an
accepted step between consecutive resumes; the phase-switch graph is well-founded, review
blocker 2's formal content); refusal-terminal stays code hypothesis G1. *SR-4*
(`RestorationStallWindow::observe`, `restoration.h:65-78`; the deque's latest-reference verdict
is transcribed in the equivalent existential form — equivalence argued in the module header
from the running best's monotonicity): `stall_needs_passes` + `no_stall_early` (a verdict rests
on ≥ 6 passes and a reference ≥ window back; one expensive pass cannot fire it),
`stall_monotone_window` (larger windows strictly more patient), `no_stall_of_decreasing` (≥ 10%
per-window decrease never stalls). The 73 open slow/stall cells stay empirical. *SR-6* (the
failure exit, `sqp_solver.cpp:8740-8770`): `handback_no_worse` (keep-if-no-worse else restore
the entry point verbatim ⟹ the hand-back has `h ≤ h_entry` and the box), and
`episodes_never_increase` (back-to-back episode chains never raise the incumbent violation
above the first entry's; SR-3 bounds the chain). Code hypotheses G1–G4 in the module header.

**2026-12-14 — SS-1, ST-1, ST-2 (`SqpTrustRegion`).** Status: proved (statements under review).
*SS-1* (sqp-rep #19; gate `sqp_solver.cpp:11529-11531`): `soc_step_sound` — SOC acceptance
soundness inherited from `refStep_preserves` because the SOC trial is judged by the UNCHANGED
strategy; the oracle quantification covers the reused original `pred_df` (the invariant
conclusions never read the model value); `soc_trigger_subset` — hven's five-conjunct one-shot
trigger ⊆ FL02 §3.1's every-rejection trigger. The SLIQUE-practice note stays unverified (paper
not held). *ST-1* (sqp-rep #16/F11; `trust_region.h:37-55`): `hven_grows_klv_grows` (hven's
conjuncts strictly stronger), `hven_step_klv_compliant` + `hven_run_klv_compliant` (every hven
radius trajectory, growth cap included, satisfies the KLV-compliant step relation — the
dominance/simulation lemma). *ST-2* (floor `sqp_solver.cpp:12449`): `shrink_count_bound`
(`2ⁿ ≤ Δ₀/Δ_min` while above the floor), `shrink_run_finite` + `rejection_run_ends` (the floor
forces an exit after finitely many shrinks — no unbounded α-ladder; the structural answer to
IC-1's capped ladder), `judge_verdict_total` (no third verdict; rejected trials are never
commits — the commit-site sweep stays hypothesis T3/sqp-rep A.6). Code hypotheses T1–T3 in the
module header.

**2026-12-14 — SE-1, SE-2, SE-3 (`SqpElastic`).** Status: proved (statements under review).
*SE-2* (sqp-rep #25/F7, strat Q4; `elastic.h:146-234`, one row modelled): `no_loss` (relaxed row
⊇ original), `witness_feasible` (`(p_ref, |residual|)` feasible at any radius — the elastic QP
feasible by construction), `relaxed_iff_no_overshoot` (the slack is forced to `σ(b − row p)`;
the exclusion is exactly paid overshoot), `penalty_in_violation_units` (`ρ·s = ρ·|b − row p|`),
`exact_penalty_zero_slack` (`ρ > |λ|` ⇒ `s = 0` at every elastic optimum, with the Lagrangian
lower bound as hypothesis E1 — convex duality not re-proved). The pair-variant A/B stays
empirical. *SE-3* (sqp-rep F8, strat Q5; `elastic.h:256-271`, `:85-100`): `open_slack_price`
(an open slack's stationarity forces `|λ| = ρ·c` — zeroing on hand-back is derived-correct,
KLV Alg. 5), `exhaustion_gain_symmetric`, `exhaustion_eps_mono`,
`real_worsening_not_exhausted`, `real_gain_not_exhausted`. *SE-1* (sqp-rep #28;
`funnel.h:487-495`): `trigger_implies_admissible`, `trigger_strict_at_boundary`,
`infeasible_persists_under_shrink` (the radius-feasible set only shrinks — the floor route can
never again commit a QP step), `elastic_trigger_floor_equivalent` (refusal-equivalence: from a
trigger-firing state the floor route reaches, in finitely many shrinks, a restoration request
admissible with the same counters, under N1 — no intervening commit/resume; the retry-trial
half of N1 stays empirically pinned). Code hypotheses N1, E1–E4 in the module header.

**2026-12-14 — IC-5 (`IpmStepRules`), IF-1 remaining (`IpmFilterBudget`), IM-2
(`IpmOptionLattice`).** Status: proved (statements under review).
*IC-5 Q2* (`barrier_math.h:62-73`, `ipm_solver_globalization.cpp:933-961`): `ftbAlpha_pos`,
`ftbAlpha_le_one`, `ftb_keeps_margin` + `ftb_keeps_positive` (EVERY α in (0, cap] keeps
`(1−bfrac)·s > 0` — the whole backtracking ladder), `block_min_safe` (both shipped rules
preserve interiority of every capped block; the shipped enum has exactly two rules — the
removed variants' hole is guarded by `refuse_removed_enumerator`), `eqmult_sign_unprotected`
(no cap is derived from λ_e; a full admissible step can flip its sign — the formal retire
rationale). *IC-5 Q3* (`feasibility_stall.h`): `kNone_dispatch_never` (accept-everything stage
⇒ rejected-trial dispatch identically false), `observe_fires_iff` (exact per-step
characterization), `plateau_or_decrease_never_fires`, `zero_best_never_fires` (the finishing
guard), `elevated_window_fires` (50 consecutive elevated observations DO fire — the detector is
the exact compensating rule). *IF-1 remaining* (`filter_acceptance.h:17-30`,
`ipm_solver.cpp:4454-4456`): `budgeted_clears_bound` (clears ≤ 5·(μ-events+1) in every prefix),
`clears_eventually_stop` (the period-4 clear cycle of `clear_cycle_counterexample` is
unreachable in any budgeted run). *IM-2* (`ipm_options.cpp:294-316`,
`ipm_solver_presets.h:61-131`): `allTriples_complete`, `valid_card` (the valid set is exactly
10 of 16), `presets_valid` (all five shipped presets valid), `refusals` (both guard families
checked). Code hypotheses Y1–Y3, V1–V2, L1 in the module headers.

**2026-12-14 — IR-4 (`IpmWatchdog`), strat Q8 / ipm-rep #35.** Status: proved (statements under
review). `WatchdogState` (`watchdog.h:95-174`, trigger 10 / trial cap 3 at `:25-26`)
transcribed; `revert_characterized` (a revert EXACTLY from an armed, same-μ, exhausted,
no-progress window), `relax_characterized` + `window_closes` (at most `M − 2` relaxed outcomes
after an arming; each activation commits ≤ `M − 1` relaxed iterates — 2 at the shipped cap —
before progress or revert), `snapshot_invariant_along_relax` (the revert target is the
arming-time snapshot verbatim; the driver-side installer exactness is hypothesis W1),
`arming_consec_lb` + `consec_le_calls` + `accept_breaks_run` (≥ 10 consecutive shortened
iterations, unbroken by an accept or μ-change, precede every arming),
`mu_change_resets_not_reverts` (a μ-change mid-window resets, never reverts). The "shortened"
narrowing stays hypothesis W2 (hven-original, ON/OFF empirical). Code hypotheses W1–W3 in the
module header.

**2026-12-14 — IR-5 (`IpmL1Condensation`), ipm-rep #37 / C.8.** Status: proved (statements
under review). The condensed l1 restoration's per-row block elimination
(`l1_restoration.h:60-125`; `update_pivots`, `condensed_residuals`, `recover_elastic_steps` at
`ipm_solver_globalization.cpp:2628-2784`) against WB06 §3.3's explicit elastic system, one row
(elastic groups of different rows never couple, so the scalar identity is the block identity):
`pivot_pos`; `recovered_satisfy_eliminated` (the shipped recovery honors (E2)–(E5) for every
Δy); `eliminated_forces_recovery` (the elimination is invertible — the recovered steps are the
unique consistent completion); `condensed_iff_row` (the shipped pivot and r̃ are algebraically
exact — this one needs no interiority: it is a ring identity in the quotient atoms);
`step_identity` (C.8: the condensed (Δx, Δy) are exactly the enlarged system's projections —
every divergence is floating-point, not algebraic; STEENBRD's 116.7× miss stays empirical and
gates the M8 decision, per deviation (a)'s disclosed 1/μ pivot conditioning asymmetry). Code
hypotheses C1–C3 in the module header.

**2026-12-14 — IC-1(a), IC-2 restored (27b), IC-4, IU-3 (`IpmConformed`).** Status: proved
(statements under review). *IC-1(a)* (strat Q1; `watchdog.h:33-49`): `ladder_exponents_cover`
(the extended ladder's seeding arithmetic is exact — tested exponents are
`{0, …, m(1+N) − 1}`, no re-test, no gap), `committed_below_every_tested` +
`committed_not_tested` (the exhaustion commit `d^{−m(1+N)}` was never examined, at every
budget). *IC-2* (the CONFORM's restored half): `corrected_27b` — with the ∇φ-faithful dirderiv
the model is the true first-order model and W&B05 (27b) holds along the ray with `C_f = L`
(Lipschitz-at-0 derivative, hypothesis X2); the `λᵀc` misfit of `T4_27b_fails` is gone
identically — this replaces the 500-line bounded-multiplier salvage. *IC-4* (ipm-rep #20/C.5;
`ipm_solver.cpp:616-709`, WB06 (16)–(17)): `unclamped_ratio_unbounded` (the expected
counterexample half — nothing bounds the unclamped λ_i ratio), `clamp_sandwich`
(`μ/κ_Σ ≤ v·x ≤ κ_Σ·μ` by construction under the clamp — extending the projection to λ_i
restores WB05 §4.3 verbatim and removes IC-2's exposure at its source). *IU-3* (ipm-rep C.11;
`ipm_solver_globalization.cpp:1964-2005`): `ipm_klv_resume_contract` (the CONFORMED KLV exit at
the IPM constants contracts every resume by ρ = 0.99995; `resume_contractive_theorem1` then
applies verbatim), `shipped_resume_run_counterexample` (the menu's option (a) is FALSE: the
shipped exit's guarantees admit a boundary-resume-forever run with `h ≡ 1` — no per-phase
budget shape rescues the shipped form; the one-comparison CONFORM is the repair; the review's
N3 disclosure carries into the statement). Code hypotheses X1–X4 in the module header.

Build time (informational): a clean build of the seventeen `GlobalizationProofs` modules took 41 s
wall time (mathlib from the cache, `nice -n 19`, 3 threads).

**Crit-lane sign-off (2026-12-14).** Every entry from here to the end of this section (SQ-1
layer 3, SQ1-T6, IF-2, the N4 consistency models, the F2/F5 labels, the F3 cap-cost pair and
the fix rounds) is REVIEWED: review by Opus at `61935b2de`, scoped re-review by Opus at
`748e45a17`, final wording checked by the lead at `26d49fdcd`; signed off 2026-12-14.
"Reviewed" means the statements and prose are faithful as scoped, nothing more: it is not a
solver-run convergence claim, and a conditional schema stays conditional. The per-entry
"UNREVIEWED" tags below are replaced by "reviewed 2026-12-14". The entries are dated appends:
where an earlier entry's wording was corrected, the correction is in the later fix-round
append (and in the module docstrings), and the later text governs.

**2026-12-14 — SQ-1 layer 3 part 1 (`SqpCriticality`), the criticality/trichotomy skeleton
(APPROVED-WITH-CONDITIONS implementation, statements-first).** Status: proved (statement reviewed
2026-12-14) for the green core; SIGNATURES ONLY for the trichotomy itself — the long-proof
statements live in `proofs/lean/notes/criticality-statements.md` and are the lead's review
object; no proof of them is in this tree. The shared `CriticalityRun` skeleton (classified
reference runs — kind ∈ {fStep, hStep, restore} with per-kind coherence, committed radius,
criticality oracle `CritData.crit` read as KLV26's optimality measure / GT10's π_k) is
parameterized by an ABSTRACT per-step decrease certificate (`Certified`); only the SQ-1
instantiation `Sq1Cert c₁ κH` (= `SqpCauchy.CauchyContract`, GT10 (2.24)) exists — the IF-2
filter instantiation is HELD until the skeleton is reviewed. Green: `isRun`,
`fFilter_neBot_iff`, `kind_dichotomy`, `fstep_decrease`, `fTail_pred_floor_false` (abstract
all-f-tail divergence), `cauchy_pred_floor`, `sq1_fTail_false` +
`sq1_fTail_crit_frequently_small` (the f-branch core, committed-radius floor as an explicit
hypothesis; the floor's discharge from L5+L6+L7 is the deferred long proof),
`crit_run_h_tendsto` (h → 0 on all classified funnel runs, via SF-1), `crit_run_width_pos`.
The h-branch's criticality content is the LABELLED HYPOTHESIS `HBranchCriticality` — a def,
not a theorem; outcome (ii) does not absorb it. Hypotheses L1–L7 (all constants named
binders; L7 = KLV26 Lemma 2 displays (18)/(19) exactly) with anchors and assert shapes, the
per-accept-type L5 audit — f-accepts and h-accepts carry NO Δ° floor at f651ed1f8
(`sqp_solver.cpp:12127-12147`, keep-or-grow only: a FINDING, gap (ii) confirmed at the accept
site), the restoration re-entry does (`:8484`, `max(trust_region_min, 0.1·Δ_base)`,
`:12456-12461`, `restoration.h:38`) — and the FLT02 discipline (structure follows FLT02 Thm 7
as reported by KLV26; UNVERIFIED-AGAINST-SOURCE, with a disclosure: an FLT02 PDF was found in
the session scratchpad after that condition was set, consulted for branch structure only,
label retained pending the lead's ruling) are all in `criticality-statements.md`. Kind: (A)
for the green core over the classified run model; (B) for everything touching L3/L5 (the
v0.2.1 safeguard + Δ° reset contracts, not shipped behaviour).

**2026-12-14 (later the same day) — SQ-1 layer 3 part 2: review changes and the approved proof
push.** The lead's statement review returned APPROVED TO PROVE with required change R1 (the
per-trial hypotheses hL3/hL7f/hL7h are gated at a named compatibility scale `μc·h_k ≤ Δ` —
below it the radius-Δ QP can be infeasible and the oracle's trial is a fiction; T2's `μ` comes
out `≥ μc` in the signature; L6 asserts rejection only at compatible rungs, an incompatible
rung being a restoration request; the CQ lives in the uniformity over k of μc/c₁/the
certificate — hypothesis, not theorem) and small changes S1–S3 (HBranchCriticality
vacuity/mixed-case notes; hL5 as a tail `∀ k ≥ K₀`; T4's liminf boundedness carried
explicitly). All applied in `criticality-statements.md` and the module header. Then the proof
push landed, same signatures, all green and audited: `sq1_ladder_floor` (T2b),
`sq1_accept_radius` (T2), `sq1_trichotomy` (T3), `sq1_fTail_liminf` (T4),
`sq1_trichotomy_with_hb` (T5), helper `CriticalityRun.fTail_width_const`. SQ1-T6 (the no-reset
alternative under a named `hNoSub`) is signature-only in the statements doc, awaiting the
lead's ruling — not proved. FLT02 standing per the lead: the scratchpad copy may be consulted
for structure; UNVERIFIED-AGAINST-SOURCE stays until the faithfulness reviewer lifts it. Kind:
(A) over the classified run model for the theorems as stated; (B) in force for L3/L5's contract
reading (safeguard + Δ° reset, not shipped at f651ed1f8 — §5 findings unchanged).

**2026-12-14 (third entry, same day) — SQ1-T6 ruled PROVE AS STATED; proved, with corollary.
Reviewed 2026-12-14.** The lead's ruling on the proof-push hand-back: T6 signatures accepted, T6 to be
proved as stated. `sq1_carry_forward_floor` is green: induction with invariant
`min(Δ_{K₀}, γ·Δacc) ≤ Δ_k`; at major k+1 the ladder's `hstart` comes from `hNoSub` at k+1 plus
the rung bound `Δ_{k+1} = Δstart(k+1)·γ^j ≤ Δstart(k+1)` (γ < 1) — the route the lead flagged,
not from `hcf`, and no monotonicity of `h` is used; `hcf` only carries the invariant into the
next start radius. Docstring states plainly that `hNoSub` is NOT assertable in code (`μ` is an
analysis constant); its role is to identify what the v0.2.1 Δ° reset buys
(`SqpCauchy.carry_forward_vanishing_run` is the matching negative). Corollary
`sq1_carry_forward_fTail_false` (SQ1-T6c): T6's floor discharges `sq1_fTail_false`'s
committed-radius floor hypothesis, so the f-branch conclusion holds under carry-forward +
`hNoSub` with NO L5. Audit: 280 declarations, three standard axioms, zero sorry. Kind: (A)
over the classified run model; `hNoSub` itself is explicitly non-assertable — analysis-only.

**2026-12-14 (fourth entry, same day) — IF-2 released statements-first: the filter/WB05
instantiation's statements document and green structural core. Reviewed 2026-12-14.** The lead
released IF-2 (held since SQ-1's condition 1) as statements-first, judged against WB05 only
(Wächter & Biegler, SIAM J. Optim. 16(1):1–31 (2005); source held and read — no
UNVERIFIED-AGAINST-SOURCE label needed for it). New module `FilterCriticality.lean` holds
only the cheap green core: `Wb05Cert` (the certificate slot at WB05 Lemma 2's slope form —
instantiating SQ-1's skeleton, nothing duplicated), `wb_crit_run_theta_tendsto` ((51a) for
classified runs, a one-line wrapper over `WB_theorem1`), `mem_of_pair_le` (the
(19)/(42)/(43) membership mechanism). Everything substantive is a type-checked SIGNATURE in
`notes/filter-criticality-statements.md`, awaiting the lead's statement review: IF2-PM
(Lemma 4 (29) margin), T2 (Lemmas 7+9 acceptance window), T2b (ladder floor from α=1), T3
(Lemma 8 contradiction core, last-rejected-rung route), T3c (Lemma 8's FULL limit), T10
(Lemma 10, restores and h-steps excluded at criticality), T5 (Theorem 2, (51a) ∧ (51b)
liminf) — notable: NO labelled h-branch hypothesis and no μc compatibility gate (both
differences argued in the doc §1). The document also carries the per-accept-type IPM audit
@ f651ed1f8 (findings F1–F9): the headline is F3 — the shipped default ladder is capped at
N=2 rungs with a commit-untested-rung fallback and exhaustion-triggered (not (18)-triggered)
restoration, so the acceptance-governed asymptotics stop binding once c₆·θ_k < r^N; plus
the θ_min switching gate (F2, tail-only kind-faithfulness), the capped filter-reset
heuristic (F5, reference-faithful tail via `IpmFilterBudget.clears_eventually_stop`), the
faithful restoration entry/exit transcription (F6, positive), eval-error rejections (F7),
SOC/watchdog exclusions (F8), and per-μ-phase scoping (F9). Audit: 282 declarations, three
standard axioms, zero sorry. Kind: (A) for the two green theorems over the classified run
model; the statements are unproved signatures and carry no kind yet.

---

**2026-12-14 (append, reviewed 2026-12-14 — IF-2 proof push):** the seven approved IF-2 statements in
`FilterCriticality.lean` are now PROVED: `wb_crit_run_pos_margin` (PM, WB05 Lemma 4 (29)),
`wb_ladder_floor` (T2b), `wb_accept_window` (T2, Lemmas 7+9 with Lemma 10's (46)/(47)),
`wb_fTail_false` (T3, Lemma 8's last-rejected-rung contradiction — switching at the
rejected rung via the LINEAR model, `switch_rpow_linear`), `wb_fTail_crit_tendsto` (T3c,
full limit on an all-f tail), `wb_nonopt_eventually_fstep` (T10, Lemma 10), and
`wb_theorem2` (T5, Theorem 2: θ → 0 ∧ liminf χ = 0, per barrier subproblem — see its
docstring's F9 scope note). Helpers: `toLS_model`, `cert_rpow_bound`,
`switch_rpow_linear`. Signature delta vs the reviewed statements doc: PM gained
`hΔ1 : ∀ k, R.Δ k ≤ 1` (N2's gated hL4 needs it; consumers derive it from IL6). Status and
the N3 field-consumption table: `notes/filter-criticality-statements.md` §8.

**2026-12-14 (append, reviewed 2026-12-14 — N4 consistency models):** `CriticalityModels.lean` proves the
headline hypothesis sets CONSISTENT (lead's N4 standing requirement): `sq1_trichotomy` and
`sq1_trichotomy_with_hb` hold on the stationary feasible-critical `Unit` run `sqRun`
(funnel switching is non-strict, so a zero-progress f-step is acceptable); `wb_theorem2`
holds on the halving run `ifRun` on ℝ (WB05's strict (9) + the gated hL4 exclude stationary
models — the structural observation the file records). Classification per the lead's
standing rule: RULE-LEVEL, both — toy oracle data, no solver-run claim.

**2026-12-14 (append, reviewed 2026-12-14 — labels, F3 signature, flag closures):** F2/F5 ruled LABEL,
keep — recorded in `notes/globalization-menu.md` (dated append): F2 conforms to the published
θ_min variant (WB05 Remark 4; WB06 §2.3, gated (19)); F5 is WB06 §3.2 Case I's filter
re-initialization heuristic (hven bounds it by a per-phase cap instead of the θ_max decrease;
tail fact: `IpmFilterBudget.clears_eventually_stop`). The F3 "what the cap costs" NEGATIVE
signature is type-checked and recorded in `notes/filter-criticality-statements.md` §9 —
SIGNATURE AWAITING RULING, DO NOT PROVE; classified RULE-LEVEL (shipped facts: the N = 2
cap, divisor 2, commit-untested fallback; everything else oracle abstraction). Flag closures
(dated appends in the module headers, reviewed wording untouched): SS-1's SLIQUE note now
cites BGNW 2004 §7 (7.1)/(7.2) pp. 36–37 with the residual pred-denominator ambiguity named
(BGNW 2005 has no SOC treatment); IR-4's watchdog note now cites CPLP82 §2 Steps 3–5,
pp. 4–5. Review-lens pass (lead's tranche-1 addendum): T5's docstring and the statements doc
§8 now state the conditional-schema reading explicitly.

**2026-12-14 (append, reviewed 2026-12-14 — F3 proved with paired positive):** the lead ruled PROVE on
the F3 negative signature. `wb_cap_cost_theta_stall_exists` (FilterCriticality.lean): under
the shipped ladder structure (N = 2 cap, divisor 2, commit-untested fallback — the shipped
defaults) an oracle run satisfying IL1–IL5, IL7 and the IL2 package stalls at θ ≡ 1 forever —
Theorem 1's θ → 0 fails. Paired positive `wb_uncapped_first_accept_on_cap_witness`: on the
SAME data the uncapped factor-1/2 ladder accepts at α = 1/8 (shipped (8a) margin:
15/16 ≤ 1 − 1e-5; rung 1/4 fails both (8a) and (8b)) and θ strictly decreases — the cap is
the sole cause. Witness runs the SHIPPED filter constants. Classified RULE-LEVEL; the
ε₁ < θlo disclosure and the feasibility-half scoping are in the docstring. Statements doc §9
addendum records the ruling and the margin arithmetic.

**2026-12-14 (append, reviewed 2026-12-14 — faithfulness-review fix round on the crit lane):** the
tranche review of this lane came back SIGNOFF NO on three SQ-1 items (IF-2 ruled well
calibrated); one fix round landed, scoped re-review pending.

- **A (blocker)**: the SQ-1 certificate/accuracy rows hL3/hL7f/hL7h were strictly stronger
  than KLV26 Lemma 4 / FLT02 Lemma 5 and unsatisfiable on ordinary runs; they are RE-GATED to
  per-ε packages (`∀ ε > 0, ∃ K₀ c₁ μc, ∀ k ≥ K₀, ε ≤ χ_k → ∀ Δ ≥ μc·h_k, Sq1Cert …`), T2
  gains the tail/ε gates, T3/T4/T5 are re-proved, hL6's gate constant μ₆ is split out, and
  the GT 2010 (2.24) total-vs-tangential difference is labelled (`Sq1Cert` docstring). The
  statements doc's L3 assert row is corrected: an unconditional total-pred assert would fire
  on legitimate iterates; the Lean proofs need the GATED TOTAL-pred form.
- **B**: the "infeasible QP = restoration request / every judged trial is at a QP-feasible
  radius" prose was wrong about the code (elastic ladder, `sqp_solver.cpp:2044ff`, judged
  `:11465-11467`); corrected everywhere, planned asserts restricted to
  `elastic_applied == false`, and SOC commits / unjudged zero-step kAcceptObjectiveStep
  commits / full-step mode added to the outside-the-run-model list.
- **C**: T6's reading restated (carry-forward + hNoSub SUFFICES; the reset removes the NEED
  for hNoSub; exactness open); "a cheaper guard would do the same job" deleted; new
  RULE-LEVEL `CriticalityModels.carry_forward_vanishing_without_floor` proves hNoSub is
  load-bearing (a run with all other T6 rows, vanishing radii, and hNoSub failing at every
  major).
- FLT02's UNVERIFIED-AGAINST-SOURCE labels (two earlier appends above) are LIFTED: the
  reviewer verified Thm 7's branch structure against the SIAM PDF (case 1 pp. 55–56, case 2
  pp. 56–57; KLV26's "[16, Lemma 4]" is Lemma 5 in the SIAM numbering).
- F3 corrections to the append above: the cap theorems now run the SHIPPED `η = ηφ = 1e-8`
  (η = 1/2 was not a shipped constant; η enters no branch of the proofs); "the cap is the
  sole cause" is tightened to "the sole cause of this fixed point"; qualifier added that the
  IL2 package holds VACUOUSLY on the witness (ε₁ < θlo — the run never enters the
  near-feasible region); and at θ = 1 shipped code would enter restoration for the first two
  exhaustions per phase, so the modelled fallback is the post-refusal one.
- F5's label is corrected to "a VARIANT of the published IPOPT heuristic" (hven counts
  successive ACCEPTED iterations whose last rejection was filter-caused; WB06 §3.2 Case I
  p. 37 triggers on > 4 successive first-trial-rejected iterations AND θmax > θ/10).
- New positive consistency models (`CriticalityModels`): `sq1_trichotomy_pos_consistent`
  (h, χ > 0 at every major under the re-gated rows, nontrivial per-ε tail indices) and
  `wb_theorem2_pos_consistent` (θ > 0 at every major with one genuine backtrack); the
  degenerate witnesses are relabelled and their non-exercised features listed. wb_theorem2
  gains the IL7θ-vs-δ_c regularization disclosure (WB06 (13)).

**2026-12-14 (append, UNREVIEWED — P-1: does `hNoSub` propagate?):** new module
`SqpNoSubPropagation.lean` (statements doc §10). PROVED, with one quantifier correction to the
reviewer's sketch.
- **The correction.** L7h's `h_{k+1} ≤ ½·n·m·M·Δ_k²` gives `μ·h_{k+1} ≤ Δ_k` only while
  `μ·C·Δ_k ≤ 1` and `Δ_k ≤ ν`. Larger radii need `h_{k+1}` small at the analysis scale. So
  "`hNoSub` once" means once at an index past an analysis-determined, code-unknown tail `K⋆`.
- **What is proved.** `sq1_noSub_step` / `sq1_noSub_propagates`: carry-forward + `hNoSub` at
  ONE such index + L7h ⇒ `hNoSub` on the whole tail and the committed-radius floor
  `min(Δ_{K₁}, γ·Δacc)`, with no Δ° reset. `sq1_noSub_once_fTail_false` is SQ1-T6c with
  `hNoSub` assumed once. `sq1_noSub_of_start_floor` is the code-side discharge: a start radius
  `≥ Δfl` at one late index.
- **Refutation side.** RULE-LEVEL `sq1_noSub_early_index_countermodel`: an all-f run with
  `χ ≡ 1`, `pred > 0`, a radius-dependent trial, `h → 0`, every other row, and `hNoSub` at
  major 0. `hNoSub` nevertheless fails at every later major and the radii vanish, so an early
  (pre-`K⋆`) compatible commit does not propagate. Its "radii vanish" conjunct cannot happen
  in shipped code: the floor intervenes (at major 18 at the default `trust_region_min`). It
  also fits an ungated first-acceptable-rung ladder
  (`sq1_noSub_early_index_countermodel_ungated_ladder`).
- **Consistency side (R6).** RULE-LEVEL `sq1_noSub_propagates_consistent`: one all-f run with
  `χ ≡ 1`, `h_k > 0`, `φ` unbounded below, one Armijo backtrack per major and strict
  carry-forward satisfies every hypothesis of `sq1_noSub_propagates`, `hsmall` included. Its
  not-exercised list is in statements doc §10.
- **FINDING for the lead (code @ f651ed1f8).** The shipped radius never drops below
  `trust_region_min` (validated `> 0`). Every shrink is `shrink_hits_floor`-guarded. Lead's
  ruling: hL5 holds with Δfl = trust_region_min on every major the run model represents. A
  radius collapse is not prevented; it becomes a restoration request or one of the finite
  stops below, all outside the infinite-run model. (The stops — `kTrustRegionFloor`,
  `kFinishQpFailure` at a feasible point, a non-resumed restoration, and the non-finite
  `kNumericalError` exits — are listed by site in statements doc §10.) §5 items 1–2 ("L5 NOT
  satisfied") and §8 are marked [SUPERSEDED by §10, 2026-12-14], with a restatement. Scale
  (rule 7): `Δ` is in engine units, and at the default `trust_region_min = 1e-10` the regime
  where the floor makes `hNoSub` automatic lies far below the default feasibility tolerance.
- **v0.2.1 reading.** The f-branch conclusion needs neither a new reset nor a new re-entry
  guard, for the `hL5` ROW only: T3 stays a conditional schema on L3, L6, L7 and the run-model
  exclusions. A re-entry guard alone would not substitute for a floor. A Δ° reset changes the
  scale at which `hNoSub` becomes automatic, not validity; it still raises the propagated
  committed-radius floor from `min(Δ_{K₁}, γ·Δacc)` to `min(Δ°, γ·Δacc)`. Statements doc §10
  lists what a KLV26 reset provides that the floor does not.

**2026-12-14 (append, UNREVIEWED — P-2: consistency witnesses that FIRE the certificate):** new
module `CriticalityFiringModels.lean` (statements docs §11, both). RULE-LEVEL.
- **SQ-1.** `sq1_trichotomy_fires_consistent` and `sq1_fTail_liminf_fires_consistent` run on
  `sq3Run`. That run has f-steps only, with `h_k > 0`, `pred = ½·χ·min(χ, Δ) > 0` and one
  genuine Armijo backtrack per major. The hL3/hL7f/hL7h packages are non-vacuous: the gates
  open at major 0, so the rows are genuinely true inequalities there (T3 consumes rows only
  inside a contradiction branch no consistent model realizes). hL7h's gate is load-bearing.
- **IF-2.** `wb_theorem2_cert_fires` runs on the reviewed `if2Run` with the IL2 package
  `ε₁ = 1`, `ε₂ = ε²`. The gate is open at major 0 for every `ε ≤ 1`, so the certificate is
  used, and `αmin > 0`.
- Each witness lists the regimes it does NOT exercise.

**2026-12-14 (append, UNREVIEWED — P-3: tangential bridge + ν ceiling):** statements doc §12.
- **(a) The bridge.** New module `SqpCauchyBridge.lean`. `normal_model_cost` (Cauchy–Schwarz)
  and `tangential_total_bridge` (one step) lead to `sq1_tangential_bridge_package`: a tangential
  safeguard at `c₁`, `‖n_k‖ ≤ κn·h_k`, `‖∇f‖ ≤ G` and `h → 0` deliver the per-ε gated
  TOTAL-pred hL3 package at `c₁/2`, with `μc ≥ 2C/(c₁ε)` and `C = κn·(G + ½·κH·κn·hb)`.
  `sq1_trichotomy_tangential` is T3 with hL3 discharged this way.
- **(b) The STATEMENT CHANGE.**
  - The hL3/hL7f/hL7h packages carry KLV26 Lemma 4's ceiling `ν` (FLT02 (3.7)).
  - T2 gains `{ν} (hν : 0 < ν)`, rows gated by `Δ ≤ ν`, and the conclusion `Δacc ≤ ν`.
  - hL3 gains a separate above-`ν` clause: the contract value frozen at `ν`, gated by
    `μc·h ≤ ν`. This is a common consequence of both monotone `Δq` and the safeguard's
    contract, so assuming it is weaker than assuming either. No radius cap is used.
  - T3/T4/T5 and all SQ models are re-proved; T6/T6c/T2b are unchanged.
  - Reviewed text touched by the change is marked `[CHANGED 2026-12-14, P-3]`.

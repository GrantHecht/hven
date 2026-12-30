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
The output is recorded in `globalization-axioms.txt`. All 267 audited theorems depend only on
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
| `RefStep` (`f`, `h`, `restore`) | W&B05 Algorithm I; KLV24 Algs. 2+4 | **over-approximation**: any accepted α > 0 counts, and neither backtracking order nor α_min is enforced, so theorems about all `RefStep` runs hold for the published algorithms; restoration is an oracle with the h-type postcondition, required only when θ > 0 (W&B05 Remark 1), and its state update is the strategy's ordinary `hUpdate`. hven's IPM funnel exits restoration with the Eq. (13) re-base of the stashed width (`ipm_solver_globalization.cpp:2007-2028` @ f651ed1f8; [ANCHOR-DRIFT 2026-12-14] re-anchored from a1bcf9a30 `:2011-2032`, cited lines unchanged) while its ordinary update is the max form, so with the max-form strategy `restore` does not transcribe the IPM exit (both keep membership and contract under the coded exit gate: `ipmExit`/`klvExit`, `max_contract`) |
| `CapStep N r Fb` | hven `generic_line_search` | rungs `r^j` for `j < N`, first acceptance taken; on exhaustion the fallback relation `Fb` decides |
| `commitFb` | hven default (audit entry 29) | moves to the untested `r^N` trial and leaves the state unchanged |
| `FilterParams.strategy openRegion` | W&B05 (8), (9), (12), (13), F_0 | the region added by (13) is the **open** quadrant (see T0). hven stores an empty filter plus a separate θ_max ceiling; acceptance is the same |
| `FunnelParams.strategy klvUpdate / maxUpdate` | KLV24 (8)–(13); (14) | two width updates: KLV24's published (13) and the max form (14) that hven's IPM ships. `member` is `h ≤ τ` only: hven's IPM checks a shared θ_max ceiling BEFORE funnel membership (`ipm_solver_globalization.cpp:1829-1850` @ f651ed1f8; [ANCHOR-DRIFT 2026-12-14] re-anchored from a1bcf9a30 `:1833-1854`, cited lines unchanged), which is redundant while the funnel invariant holds but not after an untested commit and a max-form re-widening (`F2_run`); the model omits it |
| `FunnelParams.strategyS sw upd` | KLV24 (8), (12) with switching `sw` | `sw = P.switching` is KLV24 (10); `sw = Q.switching` (a `FilterParams`) is the W&B05 (9) form hven's IPM funnel uses |
| `FunnelSeqStep`, `SeqStay` | KLV24 Theorem 1, (16)/(17) | the theorem's content on three real sequences `(h, τ, f)`. `SeqStay` says only that these three measures do not change; it does not say the point, the direction, the multipliers or the solver state stop changing |
| wipe step (`wipe_theorem1`) | hven IPM `FunnelAcceptance::reset_bounds` | any new width `≤ ω_k` with the point inside it; `f` may change. No μ-event trigger, θ–μ coupling or μ schedule |
| `SqpResume.HvenResume` (+ `ResumeEligible`, `ResumeObs`, `SeedStart`) | hven SQP `sqp_solver.cpp:7361-7424, 8434-8502` (@ f651ed1f8; [ANCHOR-DRIFT 2026-12-14] re-anchored from a1bcf9a30 `7263-7326, 8339-8407`, cited lines unchanged); `funnel.cpp:129` | **hven's resume, clause by clause** (each constructor and field cites its line): the reduction arm compares `h_r` with `κ_r·h(REQUESTING iterate)`; a candidate only seeds the phase's start (the code takes a finite candidate iff its violation is below the requesting iterate's; `SeedStart` is an over-approximation: every code seed is a `SeedStart`, not conversely); the width appears in neither arm; the re-base is unconditional Eq. (13) |
| `FunnelVariants.CandidateRelativeResume` | — | a HYPOTHETICAL gate relative to a rejected trial; not hven's (see Review history) |
| `FilterParams.Shrink` | hven `Filter::clear`, `restore_acceptance_state` | `F ← G` with `F_0 ⊆ G ⊆ F`, `G` up-closed; no trigger (any shrink at any step) |
| `LsSlack.slackAccept`, `carryAccept`, `debtNext` | WB06 §3.10 | the Armijo test with the round-off slack at every step (the default interior-point search), and with the slack carried as a debt (a rule that is not in the code @ 22b0d355d) |
| `LsSlack.DebtStep`, `LsSlack.ChargedStep` | — | f-type steps with the debt, h-type steps and restorations. In `ChargedStep` the filter entry and (18b) read `φ − debt`, and (18b) has the slack; (18a) has none, unlike the code. Rules, not the code @ 22b0d355d |
| hypotheses at the iterate `K` of `LsSlack.charged_tail` (`LsMixedMore`) | hven `Filter::clear`, `reset_barrier_history`, `prepare_restoration_start`, `notify_switch_to_optimality` (@ 95d966134) | a run that follows `ChargedStep` only from `K` on. The filter at `K` is up-closed and contains `F_0`; the point `K` may lie in it. The code's corner list with the separate ceiling `θ_max` is always such a set, also after a clear and after an addition outside an accept |
| `FullStep.fullSwitching` (with `strategyS`) | KLV24 (10) at the full step; hven `SwitchingAcceptance::compute_switching_holds` for the funnel with `ipm.line_search_alpha_min` on (@ d6ed36021) | `δθ² ≤ −m/α`, the model value at `d` for a linear model. The code also asks for `m < 0`, which makes a difference only at `θ = 0`, `m = 0`. In `full_step_run` the switching test includes `α ≥ α_min`; the code does not ask this of the first trial |
| `LsBudget.BudgetStep`, `RunStep` | WB06 §3.10 | one accepted, tested step of a filter line search in which at most `B` accepts may use the round-off slack, and only in (20); `RunStep` adds runs of steps without a test. A rule, not the code @ 22b0d355d, which gives the slack to every step, in (18) and (20) |
| `LsRenewal.Renew`, `Event`, `RenewalStep` | — | the same with a count that is set back to zero. A renewal needs a value `v` with `tol ≤ v ≤ q r`, where `r` is the value of the last renewal; which rule decides is left open. A rule, not the code |
| `LsRenewal.account` | — | one such rule: `v` is the largest error of the last `w + 1` counted points |
| `LsStored.Grid`, `stored` | hven `Filter::augment` (@ 22b0d355d) | the stored value of `φ` for a filter entry, with the next smaller double where the margin rounds away. The code has the rounded value only |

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
  **(i) is not guaranteed for the interior-point code as shipped.** By default the code relaxes
  (18a) by `10 ε θ(x_k)` and (18b) by `10 ε |φ(x_k)|` (WB06 §3.10), but not the filter entry. The
  region that a step adds is the set of the pairs that fail both exact tests. So a step that
  augments the filter and passes (18) only through one of the two slacks ends inside the region that
  it adds, for every size of `θ_k`. For `0 < θ_k ≤ 2.2e-7 |φ(x_k)|` even a step that changes
  neither measure does this (`LsSlack.relaxed_h_test_lands_in_filter`, RULE-LEVEL). The same holds
  for part (i) of every T1 statement about the interior-point filter line search in this library.
- `filter_step_cases` and `filter_no_cycle`: no reference run is eventually periodic in `(θ, φ)`.
  This is W&B05 §2.2's argument around (15), assuming `η > 0` and Lemma 4's conclusion (28) at the
  iterates, stated on the model value (`m(α) < 0` at feasible iterates), so no linearity is used.
  It needs the exact Armijo test. With the round-off slack of WB06 §3.10, which the default
  interior-point search uses, it is false: `LsSlack.no_cycle_needs_exact_test` (RULE-LEVEL).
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

**Round-off slack (`LsSlack`, `LsMixed`, `LsMixedMore`)** (B: rules in the abstract; see the entries
of 2026-12-21)
- With the slack `10 ε |φ|` at every step the filter and the funnel line search can repeat full
  steps for ever without decrease (`filter_slack_cycles`, `funnel_slack_cycles`, RULE-LEVEL).
- With the slack carried as a debt and charged to the filter, every accepted step is a step of the
  exact method for `φ − debt` (`charged_isRun`). For the slack `10 ε |φ|`, `θ → 0` follows if the
  slopes are bounded and `φ` is bounded below on the run (`charged_theta_tendsto_rel`), also if
  finitely many steps are of another kind (`charged_tail_rel`). Without the charge it fails
  (`uncharged_theta_not_tendsto`, RULE-LEVEL).
- The debt excludes an endless repetition; it does not end one soon. With `η = 1e-8`, `κ = 5`
  and no debt at the start, the f-type test accepts steps that leave `φ` unchanged and promise at
  most `κ` slacks at least `2e7` times in a row (arithmetic from `carry_null_steps`, not a
  measurement).

**Switching condition at the full step (`FullStep`)** (B; see the entry of 2026-12-21)
- `full_step_cert`, `full_step_run`: with KLV24 (10) read at the full step, a linear model and
  `α ≥ α_min` on every f-type step, each such step decreases `φ` by at least `η δ α_min θ²`, and
  `θ → 0` along the run. hven's interior-point funnel does not meet the hypothesis on
  `α`, and its Armijo test has a round-off slack.
- `full_step_needs_floor` (RULE-LEVEL): without that hypothesis `θ = 1` for ever is possible.
- `soft_entries_repeat` (RULE-LEVEL): when a step without a filter test leads to the point where
  restoration is entered, entries at the same `θ` can repeat for ever.

**A budget of slack accepts (`LsBudget`, `LsRenewal`)** (B: rules in the abstract. The rule is a
CANDIDATE in a comparison by measurement; the solver does not contain it; see the entry of
2026-12-22)
- The slack is allowed in (20) only, for at most `B` steps per barrier problem, and every other step
  that leaves the filter unchanged passes the exact (19) and (20). Then `θ → 0`, if the slopes are
  bounded and `φ` is bounded below (`budget_theta_tendsto`), and the measures `(θ, φ)` do not become
  periodic, if at `θ = 0` the direction is one of descent and the step is a tested one
  (`budget_no_cycle`). Both allow runs of steps without a test that begin at a point entered in the
  filter. Without that entry the statement on `θ` fails (`detour_without_entry`, RULE-LEVEL).
- The budget may be renewed when an error measure has fallen by the factor `q`. If `R` bounds the
  first reference and `q ^ N * R < tol`, there are at most `N` renewals and `B (N + 1)` slack
  accepts (`renewals_le`, `units_le`), for any error measure and any rule that decides. The
  statements on `θ` and on periods stay true (`renewal_theta_tendsto`, `renewal_no_cycle`).
- What ends a loop that does not lower the error is the budget itself: at most `B` slack accepts
  without a renewal (`units_between`). The bound for a whole phase is large: for `B = 50`,
  `q = 9/10`, a window of 5 errors and first errors of at most `10 ^ 10` times the tolerance it is
  10954, if every iteration counts and uses at most one unit (`candidate_bound`), and 11000 else
  (`units_le`).

**The stored filter entry (`LsStored`)** (B: a correction that is not in the code)
- If the margin `γ_φ θ` rounds away, an entry does not block its own point
  (`own_point_not_blocked`, RULE-LEVEL). With the next smaller double in its place it does
  (`own_point_blocked`), and the only new refusals are trials with exactly the same `φ`
  (`new_refusals`). It does not give back the margin that the proof of `θ → 0` needs.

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
  (`ipm_solver_globalization.cpp:2141-2146`); `reset_bounds` zeroes the count (`:2050-2055`) and
  is reached through `reset()` on two channels, a μ change and a feasibility-phase entry
  (`notify_switch_to_feasibility`, `:2221-2253`; the exit restores the stashed optimality-phase
  count, `:2282-2285`). [ANCHOR-DRIFT 2026-12-14: all four @ f651ed1f8, re-anchored from
  a1bcf9a30 `:2145-2150`, `:2054-2059`, `:2225-2257`, `:2286-2289`; cited lines unchanged.] So unbounded clears need unboundedly many reset epochs (μ changes or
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
  (paper finding 2). That reading is covered by `FullStep.full_step_run`, for a linear model and
  `α ≥ α_min > 0` on every f-type step. **Neither theorem applies to hven's interior-point funnel
  @ d6ed36021**: with `ipm.line_search_alpha_min` on it reads (10) at the full step, and it does
  not meet the hypothesis `α ≥ α_min` on f-type steps, because the first trial of a line search is
  not compared with `α_min`. Its Armijo test also has a round-off slack, which neither theorem has.
- Generic forms for reuse: `funnel_run_feasible`, `funnel_run_feasible_or_stays`,
  `refStep_class` (the per-step (16)/(17) dichotomy), `klv_cert` (the f-type certificate
  `σδh²` from (10)+(11)).

**`SqpResume`: hven SQP's restoration resume as the code does it** (A where marked, else B).
[ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30; cited lines unchanged at f651ed1f8; see the model–code gap intro].
- The relations (A): `SeedStart` (the start point: the requesting iterate, or a candidate with
  strictly lower violation; `sqp_solver.cpp:7366-7424`; an over-approximation: every code seed is a
  `SeedStart`, not conversely, since the code must take a finite, strictly less violated candidate
  while `SeedStart` also allows the requesting iterate), `ResumeObs`/`ResumeEligible` (the
  reduction arm's non-feasible, box-held, certified-nothing, not-stopped conditions;
  `:8434-8451`), `HvenResume` (feasibility arm `kkt_r.feasibility ≤ ε`; reduction arm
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
    `include/hven/sqp/sqp_options.h:182`), the watchdog restore (`sqp_solver.cpp:9651-9708`), and
    unjudged zero-step commits (`sqp_solver.cpp:11439-11441`, `:11465-11467`, `:11513-11517`). The
    second theorem's hypothesis needs these to be finitely many: the watchdog restore happens at
    most once per solve, but full-step mode and zero-step commits have no per-solve bound
    independent of the iteration budget. Failed-QP, elastic, SOC and ordinary trust-region accepts
    are judged by the funnel and fit `RefStep`. [ANCHOR-DRIFT 2026-12-14: re-anchored from
    a1bcf9a30; the old zero-step numbers `:11224-11226`, `:11250-11252`, `:11298-11302` read at
    f651ed1f8 land on the QP-failure-step gate, its judge accept branch and its routing counter (a
    judged path); the unjudged zero-step code is unchanged at the new anchors, so the verdict still
    describes the code.]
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
| (d) SQP resume, as shipped | B (conditional) | **not established** as shipped; preserved under the hypothesis that every other accepted transition is a reference step (or, for the second theorem, that the others are finitely many) | `sqp_capped_resume_outcome_of_reference_steps`, `sqp_capped_resume_outcome_of_eventual_reference_steps` (resumes capped at `max_restoration_entries`, default 10 per solve; then `resume_finite_theorem1`, no membership needed); a refused later request ends the solve (finite run). The hypothesis fails for warm full-step accepts (`funnel.cpp:58-60`; no per-solve bound independent of the budget), the watchdog restore (`sqp_solver.cpp:9651-9708`; at most once per solve) and unjudged zero-step commits (`sqp_solver.cpp:11439-11441`, `:11465-11467`, `:11513-11517`; no per-solve bound found) — item 16. [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30; the old zero-step numbers now land on the judged QP-failure-step path; the cited zero-step code is unchanged at the new anchors] | establish (or enforce) that full-step mode and zero-step commits occur finitely often, or extend the run relation to cover them (stated, not proved) |
| (d) reduction arm as a rule, uncapped | B | preserved, contraction `κ + (1−κ)κ_r` | `reduction_theorem1`, `gate_contract` | nothing |
| (d) reduction arm from a requesting iterate outside the funnel | B | widens iff `τ < κ_r h_e` (default: `h_e > 10τ`), by at most `(1−κ)(κ_r h_e − τ)` | `gate_widen_iff`, `gate_rebase_bound`, `gate_uniform_iff` | nothing for convergence under the cap, given the transition hypothesis (`sqp_capped_resume_outcome_of_reference_steps`); KLV's exit test (`h_r ≤ β·min(τ, h_e)`) would also bound this case |
| (d) feasibility arm | B | can widen iff `h_r > τ`, by at most `(1−κ)E` | `rebase_le_iff`, `rebase_feasibility_arm`, `klv_width_below` | nothing under the cap; run-level effect of an uncapped feasibility arm not proved (stated, not proved) |
| (d) repairs under the actual gate (clamp, FL02 cut, KLV exit) | B | each contracts from inside the funnel; clamp inactive, cut `= τ/10` at `κ_r ≤ 1/10`, KLV test implied for `κ_r ≤ β` | `clamp_gate`, `flCut_gate`, `flCut_gate_eq`, `gate_implies_klvExit` | none needed for the reduction arm |
| (d) a hypothetical candidate-relative uncapped gate | B | not preserved | `candResume_counterexample` and the `candResume_*` instances | not an hven rule (Review history) |
| watchdog exit (clamp, `sqp_solver.cpp:9651-9708`; [ANCHOR-DRIFT 2026-12-14] re-anchored from a1bcf9a30 `:9456-9513`, `:9373`, `:9412-9416`, cited lines unchanged) | B | never widens; membership iff `h_best ≤ τ`; no contraction | `clamp_le`, `clamp_member_iff`, `clamp_no_contraction` | nothing (one exit per solve at most: armed only at funnel start on a warm-state ingest, `:9568`, `:9607-9611`); this does not bound how long full-step mode lasts before it |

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
  (`ipm_solver.cpp:4454-4456`, events set at `ipm_solver_globalization.cpp:2385-2391` and
  `:2403-2409`), the gate `sub_err ≤ 10μ` at monotone advances (`:2385`) and its absence at
  free→monotone handoffs, the μ schedule and its floor, and the change of φ_μ across segments.
  [ANCHOR-DRIFT 2026-12-14: all @ f651ed1f8, re-anchored from a1bcf9a30 `ipm_solver.cpp:4416-4418`,
  `:2389-2395`, `:2407-2413`, `:2389`; cited lines unchanged.]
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
   f-type step, so the constant gains a factor `α_min`. The first reading is covered by `klv_cert`
   (any model, including the quadratic one, and any `α > 0`), the second by
   `FullStep.full_step_cert` (linear model, `α ≥ α_min`). Without `α ≥ α_min` on the f-type steps
   the second reading does not give `h → 0` (`FullStep.full_step_needs_floor`, RULE-LEVEL).
   [Corrected 2026-12-21: this finding named `wb_cert_alphaMin` with `s_f = 1` for the second
   reading. At `s_f = 1` that theorem reads (10) at the trial step
   (`FullStep.filter_switching_one`), and `α_min` drops out of its conclusion.]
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
    (10) (finding 2) this is not needed for F6. It is needed under the full-step reading
    (`FullStep.full_step_run`; without it `FullStep.full_step_needs_floor`) and for the W&B05-form
    switching without a slope bound (`wb_unbounded_slope_counterexample`).

## The model–code gap (each item is a candidate test or assert)

The proofs assume the following facts about hven's code. None is checked by the proofs. Citations
are to the hven tree at a1bcf9a30 (items 1–8 were taken at origin/m8). The
`sqp_solver.cpp` citations were re-read from the commit itself (`git show a1bcf9a30:<path>`), not
from a working tree. [ANCHOR-DRIFT 2026-12-14: every numbered citation in this section is now
re-anchored to f651ed1f8 — the SQP items by the first paragraph below, the IPM items by the
second; this pin sentence is kept as the record of where the items were first read.]

**[ANCHOR-DRIFT 2026-12-14] The SQP items (10, 11, 12, 16), the `SqpResume` rows above (the
"What is proved" table row, the `SqpResume` block, the G3 (d)-resume and watchdog rows) and the
`SqpResume*` modules are RE-ANCHORED to f651ed1f8** (prose only; no statement
changed). Each citation was located by content (`git show a1bcf9a30:<path>` against
`git show f651ed1f8:<path>`), and the cited lines are byte-identical at their new anchors, so
every re-anchored statement still describes the code. The IPM items (1–9, 13–15) were NOT
re-anchored in this pass; they are re-anchored by the next paragraph. Read at f651ed1f8, the OLD SQP numbers
land on different code (`sqp_solver.cpp` shifted +95 to +215 lines; `sqp_options.h:166` → `:182`,
`:541-555` → `:530-544`; `sqp_options_fields.h:388-398` → `:362-372`; `qp_problem.h:212-214` →
`:283-285`; `restoration.h`, `funnel.cpp`, `funnel.h` and `sqp_solver_types.h` did not move).
The hazardous landings: the old zero-step commit lines `:11224-11226`, `:11250-11252`,
`:11298-11302` now land on the QP-FAILURE-STEP gate, the accept branch of its `judge` call and
its `qp_failures_routed` counter — a JUDGED path, the opposite of the unjudged commit item 16
describes (the zero-step code is unchanged at `:11439-11441`, `:11465-11467`, `:11513-11517`);
the old entry rule `:7116-7122` is now the `RestorationOutcome` contract comment, and the old
count `:7166` an exception-scope comment, while the old comparison value `:7263-7266` is now the
entry count itself; the old resume arms `:8339-8352` are now the `return_entry_point` stash
restore; the old re-base `:8384` is now the `h_r` measurement; the old watchdog `:9456-9513` is now
the non-finite-step rollback and exit; the old `x + p` installs `:11193`, `:11966` are now a
`kFinishQpFailure` return and a struct member. Items and rows carrying re-anchored numbers are
tagged `[ANCHOR-DRIFT 2026-12-14]`.

**[ANCHOR-DRIFT 2026-12-14] The IPM items (1–9, 13–15), the IPM rows above that carry the same
anchors (the "What is proved" `RefStep` and `FunnelParams.strategy` rows, the
`clear_cycle_counterexample` note, the C.9b entry of "Stated, not proved") and the same
citations in `Core`, `FilterEvents` and `FunnelVariants` are RE-ANCHORED to f651ed1f8** (prose only; no statement changed). Each citation was located by content as above,
and every cited range is byte-identical at its new anchor, so every re-anchored statement still
describes the code. `IpmWipe`'s handoff citation `:2407-2413` (an a1bcf9a30 number in an
f651ed1f8-pinned header) is re-anchored to `:2403-2409`. Items 2, 5, 6, 7, 9 and 15 cite no line
numbers and move to the new pin with the section; between the two pins the IPM globalization code
(`src/ipm/ipm_solver_globalization.cpp`, `include/hven/detail/ipm/globalization/`) changed only in
comments and in the removal of the two non-default `step_length_rule` arms of
`max_primal_dual_step`, and `max_line_search_backtracks` still defaults to 2. Shifts:
`ipm_solver_globalization.cpp` −4 lines at every cited range (`:1029` → `:1025`, `:2145-2150` →
`:2141-2146`, `:2059` → `:2055`, `:2054-2059` → `:2050-2055`, `:2011-2032` → `:2007-2028`,
`:1939-1953` → `:1935-1949`, `:1904-1921` → `:1900-1917`, `:2389-2395` → `:2385-2391`, `:2389` →
`:2385`, `:2407-2413` → `:2403-2409`, `:1833-1854` → `:1829-1850`, `:1297` → `:1293`,
`:2225-2257` → `:2221-2253`, `:2286-2289` → `:2282-2285`); `ipm_solver.cpp` +38 at the μ-event
reset (`:4416-4418` → `:4454-4456`) and +77 at the commit (`:5122-5123` → `:5199-5200`, the
commit line itself `:5200`); `funnel_acceptance.h:14-17` did not move. The hazardous landings
(the OLD numbers read at f651ed1f8): `ipm_solver.cpp:5122-5123` is the iteration-limit stop test,
not the commit; `ipm_solver.cpp:4416-4418` is the `kkt_no_numerics` governor-tail branch, not the
μ-event reset; `:1904-1921` loses `initialize_bounds` (the `τ = max(τ̄, κ̄θ)` formula) and picks
up the head of `is_trial_acceptable_to_strategy`; the old gate numbers `:2389` and `:1297` land on
the advance assignment `monotone_mu_ = new_mu` and the `new_mu < mu_in` test, not on
`sub_err ≤ 10μ`, and `:2389-2395` misses the gate; `:2407-2413` is the handoff's tail and the
free-mode comment; `:1029` is a line inside `generic_line_search`'s body; `:2059` is a
reset-invariant comment, not the count zeroing; `:2286-2289` is the exit's filter augmentation,
not the stashed-count restore. The other old ranges overlap their code shifted by four lines.

1. Acceptance in `BacktrackingLineSearch::generic_line_search`
   (`src/ipm/ipm_solver_globalization.cpp:1025`; [ANCHOR-DRIFT 2026-12-14: re-anchored from
   a1bcf9a30 `:1029`; cited line unchanged at f651ed1f8]) is exactly `FStep ∨ HStep` with:
   - `member` = `Filter::acceptable` plus the θ_max ceiling (for the funnel the ceiling is NOT in
     the model, see item 14);
   - `switching` = `compute_switching_holds` (W&B05 (9) with s_f = 2.3, s_θ = 1.1, δ = 1, gated by
     θ ≤ θ_min, Remark 4);
   - Armijo = `armijo_holds`;
   - `hProgress` = `is_acceptable_to_current`. The code's extra objective-max-increase rule only
     makes acceptance stricter.

   Since 0.2.1 the default search relaxes the Armijo test and (18b) by `10 ε |φ(x_k)|` and (18a) by
   `10 ε θ(x_k)` (WB06 §3.10). `FStep` and `HStep` do not contain this slack. An accepted step of
   the default search is an `FStep` or an `HStep` only when it also passes the test without the
   slack. The slack exceeds the Armijo term for every step whose predicted decrease is below about
   `2.2e-7 |φ(x_k)|`.
2. The filter entry added on an h-type accept is the open corner `((1−γ_θ)θ_k, φ_k − γ_φθ_k)` of
   the **current** iterate (`Filter::augment`), and nothing else ever adds entries.
3. The filter only grows within a fixed-μ phase. The code departs from this, outside the reference
   relation: `kFilterResetTrigger` / `kFilterMaxResets` (≤ 5 clears per phase, `:2141-2146`),
   `restore_acceptance_state` (retraction) and `reset_bounds` on μ changes (count zeroed at
   `:2055`). `FilterEvents` states what each event's EFFECT preserves and breaks; the triggers are
   not modelled (`Shrink` may fire at any step). [ANCHOR-DRIFT 2026-12-14: re-anchored from
   a1bcf9a30 `:2145-2150`, `:2059`; cited lines unchanged at f651ed1f8.]
4. Trials are `α_j = 2^{-j}` for `j < max_line_search_backtracks` (default 2), and the first
   acceptance is taken. On exhaustion the loop returns `α = 2^{-N}`, `NoopRecovery` answers
   `kAcceptAsIs`, and `XSL += alpha * DXSL` commits (`src/ipm/ipm_solver.cpp:5199-5200`) with no
   filter update. This is `commitFb`. The ladder's smallest rung `2^{-(N−1)}` is a positive floor on
   accepted step sizes (relevant to (b)). [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30
   `:5122-5123`; cited lines unchanged at f651ed1f8, the commit itself at `:5200`.]
5. The same scalar `dirderiv` feeds switching, Armijo and (after a repair) α_min: the IPM model is
   linear, `LSData.Linear D dirderiv`.
6. θ = ‖c‖₁ (after the slack reset) and φ = `prim_obj + barr_obj`. The current measures used for
   augmentation are those of the committed iterate.
7. Funnel (`funnel_acceptance.h`): `member` is θ ≤ τ, `hProgress` is θ ≤ βτ, and the update is the
   max form. Switching is the W&B05-form test shared with the filter, not KLV24 (10).
8. IPM restoration, when enabled, exits only when `is_infeasibility_sufficiently_reduced` holds and
   the strategy admits the point (the oracle postcondition), but the funnel's exit update is the
   Eq. (13) re-base of the stashed width (`ipm_solver_globalization.cpp:2007-2028`), not the max
   form `RefStep.restore` applies with the max-form strategy (ordinary updates `:1935-1949`).
   [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30 `:2011-2032`, `:1939-1953`; cited lines
   unchanged at f651ed1f8.]
9. Convergence-layer assumptions. `KLV_theorem1` and its variants read `f` as the merit function
   φ of one fixed problem. For the IPM that is φ_μ, so these results hold per μ-segment unless
   stated (`wipe_theorem1` allows φ to change at wipes). `hbdd` (φ bounded below along the run)
   follows from KLV24 Assumption 1 / W&B05 G1 and is not checked by the code. The slope bound
   `|g_kᵀd_k| ≤ M` (`wb_theorem1`, `ipm_cap_theorem1`, `WB_theorem1`) holds for hven's Lagrangian
   model only with a bound on the TRUE objective slope AND bounded multipliers (`T4_lemma1`). Audit
   entries 11/20 permit unbounded multipliers.
10. hven SQP (`funnel.cpp:62-114`): `member` is h ≤ τ, `hProgress` is h ≤ βτ, the update is (13),
    and the switching is KLV24 (10) on `pred_df`, the QUADRATIC predicted decrease of the step it
    judges (`sqp_solver.cpp:1218-1226`, fed at `:11411-11416`): `LSData.model` with
    `LSData.Quadratic`. hven SQP judges the full step of a radius-limited QP (no backtracking α), so
    its `α` is the trial-family index; second-order-correction trials are not modelled separately.
    The resume is `SqpResume.HvenResume`. Full-step mode (audit
    F5) and its watchdog exit (`sqp_solver.cpp:9651-9708`, clamp) are outside the run model: no
    inequality constrains committed iterates while the mode is armed (item 16). [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30; cited lines unchanged at f651ed1f8; see the model–code gap intro].
11. **SQP restoration entries are capped per solve**: `max_restoration_entries`, default 10, `0`
    refuses (`include/hven/sqp/sqp_options.h:530-544`; `restoration.h:129-132`; applied
    `sqp_solver.cpp:7214-7220`, counted `:7264`); a refused request ends the solve
    `kNumericalError`/`kRestorationRefused` (`:7220-7244`). Hence finitely many resumes in one
    solve, independent of the iteration budget. [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30; cited lines unchanged at f651ed1f8; see the model–code gap intro].
12. **SQP reduction baseline and seed.** The gate compares `h_r` with the REQUESTING iterate's
    violation (`sqp_solver.cpp:7361-7364`, `:8444`); a candidate only seeds the phase's start, iff
    finite and strictly less violated (`:7366-7424`; `SeedStart` over-approximates this). The seed guard compares caller-unit
    violations, the gate engine-unit ones (equal without row scaling). [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30; cited lines unchanged at f651ed1f8; see the model–code gap intro].
13. **IPM μ-event wipe.** `FunnelAcceptance::reset_bounds` restores the `∞` sentinel and the next
    capture sets `τ = max(τ̄, κ̄θ)` with compile-time `τ̄ = 1.0`, `κ̄ = 1.5`
    (`ipm_solver_globalization.cpp:1900-1917`, `funnel_acceptance.h:14-17`) — the formula of
    `wipe_floor_counterexample` with `ω = τ̄`. It is not tied to μ. It fires when
    `acceptance_->reset()` runs on a μ-event (`ipm_solver.cpp:4454-4456`): a monotone advance, gated
    on `sub_err ≤ 10μ` (`ipm_solver_globalization.cpp:2385-2391`, so κ̄θ vanishes with μ on that
    channel), or a free→monotone handoff, which re-derives μ with no θ gate (`:2403-2409`). The
    number of μ-events per solve is bounded only by `max_iterations`. φ_μ changes at each event.
    None of the trigger, the coupling, the schedule or the changing objective is in the model.
    [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30 `:1904-1921`, `ipm_solver.cpp:4416-4418`,
    `:2389-2395`, `:2407-2413` (`funnel_acceptance.h:14-17` did not move); cited lines unchanged at
    f651ed1f8.]
14. **IPM funnel θ_max ceiling** (`ipm_solver_globalization.cpp:1829-1850`) is checked before
    funnel membership and is absent from `FunnelParams.strategy`. [ANCHOR-DRIFT 2026-12-14:
    re-anchored from a1bcf9a30 `:1833-1854`; cited lines unchanged at f651ed1f8.]
15. **Exact arithmetic.** Lean does not model floating-point finiteness checks, overflow or
    comparison tolerances (see "The model").
16. **hven SQP accepted transitions outside `RefStep` and `HvenResume`** (all at
    f651ed1f8 [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30 by content;
    cited lines unchanged; see the section intro]). These are why the SQP resume theorems are conditional (kind B):
    - *Warm full-step accepts.* While full-step mode is armed, `FunnelStrategy::judge` returns
      `kAcceptObjectiveStep` after the non-finite guard and before every Algorithm 2 test
      (`src/sqp/globalization/funnel.cpp:58-60`); the width is not touched. Armed once, at funnel
      start (`sqp_solver.cpp:9568`), on a warm-state ingest with `warm_full_step` on
      (`:9607-9611`; default true, `include/hven/sqp/sqp_options.h:182`). It ends only at the
      watchdog exit (`:9651-9708`) or a restoration resume (`:8483`, and `funnel.cpp:132`). **No
      per-solve bound independent of the iteration budget**: the watchdog fires after
      `kWarmResidualGrowthMax = 2` majors of growth in a row or `kWarmFullStepWindow = 5` majors
      without a new best (`include/hven/sqp/sqp_solver_types.h:49`, `:54`), and every new best
      resets the window (`sqp_solver.cpp:9633-9639`).
    - *The watchdog restore* (`sqp_solver.cpp:9651-9708`): moves the iterate to the best one seen
      and re-bases with `min(h_best, τ)`. **At most once per solve** (armed only at funnel start,
      cleared at `:9708`, never re-armed).
    - *Unjudged zero-step commits* (`sqp_solver.cpp:11439-11441`, `:11465-11467`,
      `:11513-11517`): a step that passes the QP no-motion test with the radius inactive is
      accepted without calling `judge`, unless it is the elastic-exhaustion case (routed to
      restoration, `:11463-11465`) or the equality-basis hand-off (`:11451-11457`, no commit). The
      funnel width is unchanged (`note_unjudged_commit` only clears the retraction flag,
      `include/hven/detail/sqp/globalization/funnel.h:451`), but the commit is NOT an exact stay:
      it installs `x + p` (`:11408`, `:12184`) with `‖p‖∞` at most the no-motion tolerance
      (`include/hven/detail/qp/qp_problem.h:283-285`), so `h` and `f` may change. Hence no stay
      constructor is modelled for it. **No per-solve bound found** independent of the iteration
      budget. [ANCHOR-DRIFT 2026-12-14: re-anchored from a1bcf9a30 `:11224-11226`,
      `:11250-11252`, `:11298-11302`, which at f651ed1f8 are the QP-failure-step gate, its judge
      accept branch and its routing counter (a judged path); the unjudged zero-step code is
      unchanged at the new anchors, so this item still describes the code.]
    Failed-QP steps (`sqp_solver.cpp:11195-11258`, judged by the unchanged funnel), elastic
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

The authors and readers named in these records are automated; no human review is claimed.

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
  whose lines were shifted. [ANCHOR-DRIFT 2026-12-14: the `SqpResume` citations have since been
  re-anchored to f651ed1f8; see the model–code gap intro.]
- **N-R2-2, filter-clear reachability.** The clear count is renewed by `reset()` on two channels,
  μ changes and feasibility-phase entries; the note now names both. The conclusion (not reachable
  in one shipped solve) is unchanged.
- **N-R2-3, "fallback must be restoration or a stop".** Reworded everywhere to the exact
  condition `FallbackSound`: a reference step (restoration is one) or an unchanged modelled state.

A third, independent review (@ `b1a40ae22`) covered the 2026-12-14 additions below: thirty groups,
of which seven were WRONG, fifteen OVERCLAIM, six FAITHFUL-WITH-WORDING and two FAITHFUL. The fix
round (`d16b312c9`, `0778f879a`, `3a6f7d536`) withdrew or relabelled every WRONG item, applied the
review's smallest fixes to the OVERCLAIM and WITH-WORDING items, and classified every refutation
as SHIPPED-BEHAVIOUR, RULE-LEVEL or LOGICAL COUNTERMODEL. A scoped re-review (at
`3a6f7d536`) resolved twenty-five groups and asked for three wording fixes (SR-6 hand-back exits,
IU-3 contract scope and open exposures, SE-1 routing hypothesis), applied at `2293add6e` and
checked. Signed off 2026-12-14.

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

## Additions after the 2026-12-12 faithfulness review

Each entry or work block below carries its own review status (blocks integrated on
`mac/lean-glob-integrated`, 2026-12-14).

Nothing above this section is modified by the entries below; every wording covered by the
2026-12-12 review and the scoped re-review stands as written. Each tranche-1 entry here (SF-1
through IC-1, up to the build-time note) is dated and REVIEWED: independent review @
`b1a40ae22`, scoped re-review at `3a6f7d536`, final wording checked at
`2293add6e`; signed off 2026-12-14. "Reviewed" means the statements and
prose are faithful as scoped, nothing more: it is not a solver-run convergence claim, and a
conditional schema stays conditional. Code citations in this section are pinned at
f651ed1f8 (the v0.2.1 globalization-menu pin), not a1bcf9a30.

**2026-12-14 — SF-1 (`SqpQuadratic`), menu entry SF-1: KLV Theorem 1 at hven SQP's quadratic
`pred_df`.** Status: proved (statement reviewed 2026-12-14). The module makes the SQP instantiation of
the model-generalized convergence layer a named artifact: `PredData` is the predicted-reduction
oracle (`ctx.pred_df` as `src/sqp/sqp_solver.cpp:11415-11416` computes it, quadratic form
`predicted_decrease` `sqp_solver.cpp:1218-1226` = KLV24 (6b)); `fStep_iff_code` /
`hStep_iff_code` show the model's acceptance tests are exactly the code's tests
(`funnel.cpp:63`, `:86`, `:90`, `:98` at f651ed1f8), making the shared-model axiom definitional.
`sqp_funnel_invariant`, `sqp_width_monotone`, **`sqp_KLV_theorem1`** (THE SQP result: membership
invariant, width monotonicity and h → 0 at the pred_df oracle; update (13), `funnel.cpp:109`)
and `sqp_klv_cert`. `klv_cert_needs_shared_model` shows SOME coupling of the two model values is
necessary — arbitrary decoupling is insufficient (with unrelated values in (10) and (11) the
(17) certificate fails); it does NOT show literal equality logically necessary, and it is a
LOGICAL COUNTERMODEL, impossible in shipped code (one `pred_df` is read by both tests,
`funnel.cpp:86`, `:90`). `PredData.Quadratic`/`toLS_quadratic`/`sqp_KLV_theorem1_scalar_ray`
(review rename, was `..._quadratic`) carry the SCALAR-RAY quadratic form `−(αg + α²q/2)` for
fixed `g(x), q(x)` — KLV24 (5b)/(6b) along one ray `αd`, NOT the radius-indexed trial family the
code produces: the kernels re-solve the QP per radius and the solutions `p(Δ)` are generally
non-collinear, so the code family has not been shown to satisfy (and generally will not satisfy)
the scalar-ray relation; the hypothesis is recorded, not consumed. Code hypotheses H1–H7 in the
module docstring; the finiteness axiom is the non-finite guard `funnel.cpp:47-52`. Kind: (A) for
the acceptance-core relation at the abstract oracle (judged commits + restoration oracle only;
unjudged commits are SF-3/SF-6/SR-1's entries, covered conditionally in `SqpResume`).

**2026-12-14 — SQ-1 layers 1+2 (`SqpCauchy`), menu entry SQ-1 / strat F12.** Status: proved
(statement reviewed 2026-12-14). Kind: (B) throughout — statements about the v0.2.1 REPAIR (Cauchy
safeguard + Δ° reset, disposition LABEL+SAFEGUARD), not about shipped behaviour; the shipped
code is the gap the module header cites (`funnel.cpp:47-114` no decrease condition;
`qp_inexact_acceptance.h:39-64`; `sqp_solver.cpp:11236-11238` failed-QP gate;
`trust_region.h:28`, `:37-55`, `sqp_solver.cpp:12449` exit floor, no Δ°). **Layer 1 is a 1-D
proof plus an UNPROVED multidimensional code contract**: `CauchyContract` is GT10 (2.24)'s
modified Cauchy condition (display re-verified in the held PDF by this pass:
`δ_k^{f,t} ≥ κ_tC·π_k·min(π_k/(1+‖G_k‖), Δ_k)`); `cauchy_ray_value` (the classical Cauchy-step
computation, c₁ = 1/2), `dominating_pred_contract`, `qp1d_global_contract` (the global QP
solution satisfies it, ONE-dimensional model only), `contract_threshold_pos`. The
multidimensional and all-step-class content — feasibility of the projected Cauchy point and
dominance by the returned kernel step — lives in code hypotheses C1–C2, which are the MAIN
solver obligations, not plumbing. The F12 witness `q(d) = −d − d²/2`, `1 < Δ < 2`, `d = −Δ`:
`f12_witness_pred_neg`, `f12_witness_local_min`, `f12_witness_excluded` (every `c₁ > 0`),
`f12_global_min` + `f12_global_contract` (the same QP's global answer passes). Classification:
a GENUINE CONDITIONAL CODE-PATH VULNERABILITY — the shipped judge would accept the witness
(switching fails at `pred_df < 0`, `funnel.cpp:86`; a sufficiently feasible trial passes
`:98-110`), but reachability of that boundary local minimizer from a shipped kernel seed is NOT
proved: a conditional code-path witness, not an exhibited solver run. **Layer 2 is CONDITIONAL
on a uniform positive acceptance radius** — essentially KLV26 Lemma 5's "for Δ sufficiently
small" (p.340) / FLT02 Lemma 5, the hard analytic obligation, named as a hypothesis and NOT
established here: `inner_loop_finite`, `accepted_radius_lb` (`min(Δ°, γ·Δacc)`,
history-independent under the reset), `reset_radii_not_vanishing`, `reset_radii_not_summable`,
`carry_forward_vanishing_run` (without the reset a legal run's accepted radii tend to 0 and are
summable — the repair's justification, not an hven reachability claim). **The Δ° reset is
therefore NOT a proved solver repair** until C1–C2 and the uniform acceptance radius are
established; the layer-2 theorems give a conditional lower bound and do not yet license the
proposed stationarity repair. Code hypotheses C1-C4 in the module docstring.

**2026-12-14 — SR-1 (`SqpResumeClamped`), menu entry SR-1: the clamped resume re-base (conform
candidate) and the shipped form's missing invariant.** Status: proved (statement reviewed 2026-12-14).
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
enumeration, a code fact). **The clamp is a WIDTH-MONOTONICITY repair ONLY: it does NOT restore
funnel membership at the resume** — `clamp_member_iff` (`FunnelRate`) is exactly
`h_r ≤ τ⁺ ↔ h_r ≤ τ`, so at `h_r = 2τ` the clamped update keeps `τ⁺ = τ` with the resumed
point still outside. `clamped_capped_theorem1` holds because resumes are finitely many and the
first later reference step repairs membership (the tail theorem absorbs any finite-prefix
disturbance — the clamp is not distinguished from one); it does NOT establish that every
resumed state satisfies the KLV invariant. A KLV-CONFORMING restoration exit needs `h_r ≤ τ` or
the KLV gate `h_r ≤ β·min(τ, h_entry)` (`klvExit`; see IU-3's `shipped_exit_contract` for the
IPM side). Code hypotheses K1–K3 in the module docstring. **SR-2 is CONDITIONALLY closed**:
`clamped_capped_theorem1` and the existing capped theorems cover both arms UNDER K2's
transition hypothesis (every accepted transition a reference step or a capped resume) — a
driver-level transition enumeration, warm/full-step and zero-step commits included, is still
needed, and the clamp does not restore membership at the resume itself.

**2026-12-14 — IC-3 (`IpmSlackReset`), menu entry IC-3 / ipm C.4: the two-sided slack reset,
prove-or-refute.** Status: proved (statement reviewed 2026-12-14). Against the shipped
`apply_reset_slacks` (`barrier_math.h:35-55`, transcribed per component as `resetSlack`).
**(ii) REFUTED, as the menu expected — SHIPPED-BEHAVIOUR** (concrete inputs take the shipped
branch: at the shipped floor `r = 1e−12`, `ipm_options.h:345-346`, choose `μ > 0`, `g = −1`,
stored `s = 2`; the path runs on every trial, e.g. `ipm_solver_globalization.cpp:316-318`):
`reset_raises_barrier` — a downward reset (`g < 0`, `r ≤ −g < s`) strictly raises `φ_μ` by
exactly `μ·ln(s/(−g)) > 0` while zeroing the same component's measured residual (merit up,
infeasibility down, one trial — the cross-contamination WMNO06's upward-only rule avoids);
`upward_reset_barrier_monotone` proves WMNO06 (3.13)'s justification and licenses ONLY the
barrier-monotonicity GUARD of an upward-only implementation — it does not define the concrete
replacement rule nor prove the resulting measured residual is the residual of the stored state;
a concrete `upwardReset` definition plus a residual/state theorem is still needed before the
CONFORM candidate counts as proved.
**(i) SPLIT with the boundary exact**: above the floor the reset is measure-exact and
non-increasing (`reset_exact_normal`, `reset_exact_zero` — the zeroing branch lands ON the
slacked manifold, `g + s' = 0` — and `reset_measured_le`: θ_R ≤ θ componentwise, so a
(27a)-type bound transfers); AT the floor the measured θ_R is the violation of NO stored state
(`reset_zero_misreport`: measured 0, true `g + r > 0`, for `−r < g < 0`;
`reset_clamp_misreport`: measured `g + r`, true `g + s < g + r`, for `s < r`), so (27a) — a
statement relating states — cannot transfer there. Code hypotheses J1–J4 in the module
docstring.

**2026-12-14 — IU-1 (`IpmWipe`), menu entry IU-1 / ipm C.9b: the fixed wipe floor at shipped
constants, and the μ-tied repair.** Status: proved (statement reviewed 2026-12-14).
`ipmWipeParams` fixes the shipped constant set (`τ̄ = 1`, `κ̄ = 3/2`, `β = 9999/10000`,
`κ = 1/2`; `funnel_acceptance.h:14-23`; the KLV δ field is inhabited by 1/2 and never consulted
by the instance). `wipe_floor_counterexample_shipped` instantiates the proved abstract
counterexample at those constants: a run of reference steps and wipes with the shipped FORMULA
(`τ⁺ = max(1, 1.5·θ)`, `ipm_solver_globalization.cpp:1900-1921`) with `φ ≡ 0` whose h sits at
`β·τ̄ = 0.9999` forever (`shipped_floor_level`). **Classification (review relabel): an ABSTRACT
wipe-relation example only — not a run shown possible in a shipped solve.** The relation wipes
at every step; the shipped event SCHEDULE is unmodelled: monotone advances are gated
(`:2384-2391`), handoffs are separate ungated events (`:2402-2412`), the monotone μ update has
a positive tolerance-derived floor (`fiacco_mccormick_mu`, `:2324-2333`), and φ_μ changes with
μ (omitted by W3). Only the formula and constants are the code's. `mu_tied_wipe_theorem1` is
the repair CANDIDATE, CONDITIONAL: IF the floor is tied to μ (`τ⁺ = max(c·μ⁺, κ̄·θ)`), every
wipe is an ADVANCE wipe (gated `θ ≤ G·μ`, shipped `G = kBarrierTolFactor = 10`,
`monitored_governor.h:31`) and the event-μ sequence tends to 0, THEN cross-segment `h → 0`
(`ω_k = max(c·μ⁺_k, κ̄·G·μ_k) → 0`, then `wipe_theorem1`). Neither hypothesis is established
for shipped code: handoff wipes are ungated and the shipped μ schedule's floor means a
fixed-tolerance solve need not drive the event-μ to 0 — the repair licenses the variant only
once its floor is tied to a quantity proved to tend to zero under the actual event model. The
menu's CONFORM disposition (drop the wipe) closes the handoff hole entirely. Code hypotheses
W1–W4 in the module docstring.

**2026-12-14 — IM-1 (`IpmClassicMerit`), menu entry IM-1 / strat Q11: the classic-merit
2-cycle.** Status: proved (statement reviewed 2026-12-14). Against `ClassicMeritAcceptance`'s shipped
l1 variant (`ipm_solver_globalization.cpp:350-410`, acceptance `:391` `merit-decrease OR
secondary_accept`; `secondary_accept` `:261-265`; `compute_penalties` `:255-259` with `l2` the
SQUARED norm; scale `sc ≥ 0.1` always, `:361-363`). `classic_merit_two_cycle`: smooth (affine)
`f(t) = t/100`, `c(t) = (3 + 3t/2, 4 − 4t)` on ℝ, `x = 0 ≠ x′ = 1`, give
`ACC(x,x′) ∧ ACC(x′,x)` — forward through the merit arm for EVERY `sc ≥ 0.1` (`‖c‖²` falls
25 → 20.25 against a 0.01 objective rise), back through the scale-free secondary arm (`f` and
`‖c‖_∞` fall while `‖c‖²` rises: the secondary OR's two norms move oppositely).
**Classification: RULE-LEVEL — a two-cycle in the ACCEPTANCE RELATION (non-well-foundedness
witness), not an exhibited shipped solver run.** The theorem supplies the offers `0 → 1` and
`1 → 0` as arbitrary trials with `λ = 0` at both ends; Newton/KKT direction generation,
multiplier evolution and the line-search ray are not modelled, so nothing shows the shipped
KKT solve generates these alternating directions — each transition WOULD be accepted by the
shipped predicate, which is the rule-level retire rationale. `secondary_not_cyclic`: the
secondary arm alone is antisymmetric in `f`, so every 2-cycle mixes the arms — the defect is
the disjunction, not either test. Instance slice: two equality rows, no slacks, `λ = 0` (code
hypotheses M1–M3 in the module docstring). A solver-reachability claim would additionally need
the direction and multiplier dynamics.

**2026-12-14 — SF-2 (`SqpSignature`), menu entry SF-2 / sqp-rep F4: the restoration
signature.** Status: proved (statement reviewed 2026-12-14). The judge's rejection branch
(`funnel.cpp:63-77`) transcribed as a verdict function (positive-condition form of the (8)
test); `judge_eq_restore_iff` characterizes `kRestore` as (8)-failure plus the full signature.
F4(a) `no_restore_without_rejections` (no request below the count gate); F4(b)
`restore_only_outside_funnel` (a request only from a trial that failed (8) — no accepted step is
converted) and `restore_needs_signature`; F4(c) `restore_monotone_in_rejections` +
`verdict_count_independent` (the verdict is monotone in the count and the count is read nowhere
else; on data carrying the full signature, crossing the threshold DOES change the verdict from
reject to restore — the gate delays such requests and never manufactures one from data lacking
(b)–(d)); F4(d) `shrink_four_iff` (`(1/2)^r ≤ 1/10 ⟺ r ≥ 4`, the `kRestoreMinRejections = 4` /
`kTrShrinkFactor = 0.5` coupling, `funnel.h:152`, `trust_region.h:28`). **The 4/½ coupling pins
a heuristic 16× shrink; it does NOT discharge KLV26 Lemma 5** (p.340): the paper's
"sufficiently small" threshold is problem- and iterate-dependent, not one decimal order, and
the C++ commentary itself records the threshold as unknown (`funnel.h:123-152`); the rejection
count can also include routed failures never judged (`funnel.h:139-147`). Fail-safety only: the
lever's value stays with the register. Code hypotheses S1–S4 in the module docstring.

**2026-12-14 — SF-4 (`SqpRetraction`), SF-5 (`SqpBoxInvariance`), SF-6 (`SqpZeroStep`),
SF-7 (`FunnelConstantsTwo`).** Status: proved (statements reviewed 2026-12-14).
*SF-4* (sqp-rep #22): the retraction state machine (`funnel.h:441-451`, `funnel.cpp:38-39`)
transcribed; `retract_judge_width_id` (retraction restores the pre-judge width for every
verdict), `retract_noop_unjudged` + `retract_idempotent` (no standing judgement → no-op; a
double rollback cannot undo the previous major), `unjudged_commit_shields`
(`note_unjudged_commit` protects the older judgement), `judge_after_retract` (from the next
judge call on, the rolled-back judgement is invisible — the strategy-state half of "equals a
driver that never committed the non-finite point"; the iterate half is the driver's, pinned by
`SqpSolverNonfiniteRollback.*`). The `dynamic_cast` interface gap stays a CONFORM finding for a
second strategy, not Lean work.
*SF-5* (sqp-rep F6): `box_run_invariant` is a GENERIC invariant-propagation SCHEMA, conditional
on an unproved C++ audit — it takes one blanket preservation hypothesis per abstract site and
does not define the actual commit sites or prove B1–B5, which remain code hypotheses: B1 QP box
hard (shifted box built into the subproblem, `sqp_solver.cpp:1201-1206`), B2 failed-QP offer
route in-box (`:11227-11258`; the earlier `:1291` anchor was stale), B3 elastic folds TR into
the original box (`elastic.h:182-190`), B4 restoration carries the box + resume box conjunct
(`:8434-8447`), B5 start projected. `boxViol1_eq_zero_iff`, `h_eq_full_on_box`,
`boxViol1_pos_of_outside` (the bound-free h IS the KLV h exactly on the invariant set, and
genuinely differs off it) are the measure identities — proved. A concrete commit-site/driver
transition type with per-constructor proofs is the open follow-up.
*SF-6* (sqp-rep #20): `zero_step_inactive_kkt` (d = 0 solving the QP with the radius INACTIVE
forces `g = 0` — 1-D UNCONSTRAINED model only; constrained KKT with rows/bounds/multipliers is
not modelled), `zero_step_active_not_kkt` (**model artifact / logical countermodel**: its
`Δ = 0` witness is EXCLUDED by shipped options — `trust_region_min > 0` validated,
`sqp_options.cpp:202-215`, default 1e-10, `sqp_options.h:708`, floor exit first,
`sqp_solver.cpp:11826-11864`; the "strictly necessary" claim is WITHDRAWN — the theorem shows
the conjunct non-vacuous in the model only), `unjudged_zero_commit_preserves` (the EXACT-ZERO
idealization is a modelled stay; the code commits to the no-motion TOLERANCE,
`sqp_solver.cpp:11431-11467`, and that unquantified perturbation remains model–code item 16's).
*SF-7* (strat F10): `hvenSqpFunnelParams` (KLV Table 1 verbatim, `funnel.h:90-113`) and the IPM
set (`IpmWipe.ipmWipeParams`); named corollaries `sqp_rho_eq` (ρ = 0.995), `ipm_rho_eq`
(ρ = 0.99995), `sqp_klv_contract`, `ipm_klv_contract` (IPM constants under the KLV update —
the shared-citation comparison point, NOT the shipped update), **`ipm_max_contract`** (NEW this
review round: the SHIPPED max-form update, `ipm_solver_globalization.cpp:1935-1950`, contracts
to the same `0.99995·τ` bound under membership — the actual-code corollary), `rho_gap` (the IPM
bound is strictly weaker) — the "which funnel" claim as a checked artifact; the constants
decision stays the register's A/B.

**2026-12-14 — SR-2, SR-3, SR-4, SR-6 (`SqpRestorationGuards`).** Status: proved (statements
reviewed 2026-12-14). *SR-2* adds no new module: the run-level composition the menu asked for is
`SqpResume.clamped_capped_theorem1` / `reduction_run_never_widens` (the SR-1 row above) —
**CONDITIONALLY closed** there, under the SR-1 row's K2 transition hypothesis (see that row;
the driver-level enumeration is still open). *SR-3* (`restoration_entry_admissible`,
`restoration.h:129-132`, applied `sqp_solver.cpp:7214-7222`, cap `sqp_options.h:544`): the
modelled event is the SUCCESSFUL RESTORATION EPISODE — in C++ `entries` increments at each
ADMITTED entry (`sqp_solver.cpp:7262-7270`) while `accepted_at_resume` is written only on a
successful resume (`:8479-8483`), and a failed terminal entry increments without resuming, so
the counter bounds rather than counts resumes: `resumes ≤ entries ≤ max_entries`, which is what
the convergence use consumes. `entries_le_max` (at most `max_entries` = 10 episodes per solve),
`resume_count_le_max` (the `Finset`-count form the capped-run theorems consume),
`accept_between_resumes` (the mark stored at an episode survives to the next, so admissibility
forces a strictly larger accepted count — an accepted step between consecutive episodes; the
phase-switch graph is well-founded, review blocker 2's formal content); refusal-terminal stays
code hypothesis G1. *SR-4* (`RestorationStallWindow::observe`, `restoration.h:65-78`): BOTH
verdict forms are now transcribed — `LatestStalled` (the deque's latest-reference selection)
and `Stalled` (existential) — and their equivalence is PROVED under the running best's
monotonicity (`latestStalled_iff_stalled`, G3, which `observe`'s running-min supplies);
`stall_needs_passes` + `no_stall_early` (a verdict rests on ≥ 6 passes and a reference ≥ window
back; one expensive pass cannot fire it), `stall_monotone_window` (larger windows strictly more
patient), `no_stall_of_decreasing` (≥ 10% per-window decrease never stalls). The 73 open
slow/stall cells stay empirical. *SR-6* (the failure exit, `sqp_solver.cpp:8734-8756`):
**corrected this review round — the no-worse gate compares ∞-NORM components, not the funnel's
row-l1 h.** `FeasibilityGates::no_worse_than` (`sqp_solver_impl.h:623-646`) compares the
engine-unit inf-norm `kkt.feasibility` and, on a scaled solve, the caller-unit inf-norm;
`handback_no_worse` now concludes nonincrease of exactly those gate components. Two exits
bypass the gate and are outside it: a certified kInfeasible keeps the restored point ungated
(`sqp_solver.cpp:8745`); a stopped-in-recovery exit does NOT keep it — it is excluded from the
gate (`:8746`) and then `return_entry_point()` (`:8762-8763`, defined `:8337-8350`) reinstalls
the entry iterate and multipliers. `no_worse_gate_not_l1` is the registered CODE FINDING's
witness — entry rows `(1, 0)`, restored `(0.6, 0.6)`: the gate passes (∞-norm 1 → 0.6) while
the l1 funnel measure rises (1 → 1.2), so the exit does NOT guarantee `h_r ≤ h_entry` (v0.2.1:
the gate gains the l1 measure, or the claim stays dropped) — and `episodes_never_increase` is a
GENERIC composition lemma per gate component, NOT a run property (failure exits are terminal
and accepted steps lie between successful episodes, so the back-to-back chain is a model
idealization) and NOT at the funnel h. Code hypotheses G1–G4 in the module header.

**2026-12-14 — SS-1, ST-1, ST-2 (`SqpTrustRegion`).** Status: proved (statements reviewed 2026-12-14).
*SS-1* (sqp-rep #19; gate `sqp_solver.cpp:11529-11531`): `soc_step_sound` — SOC acceptance
soundness inherited from `refStep_preserves` because the SOC trial is judged by the UNCHANGED
strategy; the oracle quantification covers the reused original `pred_df` (the invariant
conclusions never read the model value); `HvenSocTrigger`/`FL02SocTrigger`/`soc_trigger_subset`
— both triggers defined, and with `h_old ≥ 0` hven's five-conjunct trigger implies FL02 §3.1's
rejected-with-positive-violation trigger (pp.245-246); hven is one-shot where FL02 may run a
SEQUENCE of corrections, which is not modelled. The SLIQUE-practice note stays unverified
(paper not held). *ST-1* (sqp-rep #16/F11; `trust_region.h:37-55`): **the KLV-compliance claim
is WITHDRAWN and the relation renamed** — KLV26 Alg. 3 (p.336) INCREASES the radius on an
accepted TR-active step, while the relation here permits keeping it (hven's `kRatio` does
exactly that when the 0.75 ratio fails), so what is proved is a conservative "no growth unless
active" SIMULATION (`NoGrowthUnlessActiveStep`, was `KlvCompliantStep`), with no claim that
conservative non-growth preserves KLV26's convergence results. Coverage is now ALL THREE
shipped growth rules (`kRatio`, `kRatioOrFeasibilityStep`, `kAnyAccepted`,
`trust_region.h:45-52`): the common guard (`:38-42`) requires an active TR for every rule, so
`hven_grows_tr_active` (was `hven_grows_klv_grows`), `hven_step_no_growth_unless_active` and
`hven_run_no_growth_unless_active` (were `hven_step/run_klv_compliant`) are rule-parametric.
*ST-2* (floor `sqp_solver.cpp:12449`): `shrink_count_bound` (`2ⁿ ≤ Δ₀/Δ_min` while above the
floor), `shrink_run_finite` + `rejection_run_ends` (the floor forces a FINITE TERMINAL ACTION —
no unbounded α-ladder; the structural answer to IC-1's capped ladder). **The terminal action is
NOT necessarily restoration**: a rejected regular trial at the floor may finish directly
(`trust_region_floor_exit`, `sqp_solver.cpp:11830-11838`), a failed-QP floor likewise
(`:11328-11340`); restoration is one later branch (`:11346-11363`, `:11846-11861`).
`judge_verdict_total` is enum exhaustiveness only — it proves neither driver exit routing nor
that rejected trials cannot commit (the commit-site sweep stays hypothesis T3/sqp-rep A.6).
Code hypotheses T1–T3 in the module header.

**2026-12-14 — SE-1, SE-2, SE-3 (`SqpElastic`).** Status: proved (statements reviewed 2026-12-14).
*SE-2* (sqp-rep #25/F7, strat Q4; `elastic.h:146-234`, ONE RELAXED ROW modelled): `no_loss`
(relaxed row ⊇ original), `witness_feasible` (`(p_ref, |residual|)` satisfies the relaxed row
at any radius — PER RELAXED ROW; the complete elastic QP is feasible only TO THE CONFIGURED ROW
TOLERANCE: the builder relaxes only rows violated beyond `tol` at `p_ref` (`elastic.h:146-170`),
so an equality row with residual within `tol` gets no slack and is not exactly satisfied by the
witness — tolerance-feasible, not exact-feasible in the Lean sense), `relaxed_iff_no_overshoot`
(the slack is forced to `σ(b − row p)`; the exclusion is exactly paid overshoot),
`penalty_in_violation_units` (`ρ·s = ρ·|b − row p|`), `exact_penalty_zero_slack` (`ρ > |λ|` ⇒
`s = 0` at every elastic optimum, GIVEN an original-feasible comparison point and the Lagrangian
lower bound E1 — convex duality not re-proved, and neither fact established for every shipped
nonconvex QP). A full theorem would cover all rows, inequalities, the original box and the
solver's feasibility convention. The pair-variant A/B stays empirical. *SE-3* (sqp-rep F8,
strat Q5; `elastic.h:256-271`, `:85-100`): `open_slack_price` (an open slack's stationarity
forces `|λ| = ρ·c` — the price contamination is DERIVED for OPEN rows only; the code zeros the
WHOLE multiplier vector whenever the relaxation stays open, relying on empirically observed
contamination of other, possibly closed, rows (`elastic.h:256-269`) — that broader action stays
an empirical safeguard, not derived-correct, pending a coupled KKT theorem),
`exhaustion_gain_symmetric`, `exhaustion_eps_mono`, `real_worsening_not_exhausted`,
`real_gain_not_exhausted`. *SE-1* (sqp-rep #28; `funnel.h:487-495`):
`trigger_implies_admissible`, `trigger_strict_at_boundary`, `infeasible_persists_under_shrink`
(the radius-feasible set only shrinks — the floor route can never again commit a
(feasible-)QP step), `elastic_trigger_floor_equivalent` — a CONDITIONAL REFINEMENT lemma, not
an equivalence of shipped routes: it ASSUMES the QP stays infeasible, the bookkeeping frozen
and the floor request admissible, under TWO unproved routing hypotheses — N1 (no intervening
failed-QP commit or resume along the floor route; the failed-QP offer route is
`sqp_solver.cpp:11223-11258`) and N2 = `hforce` (below the floor the driver issues a
restoration request AT ALL: the shipped failed-QP branch can instead finish directly at the
floor, `sqp_solver.cpp:11327-11340`, before the restoration offer at `:11346` — ST-2's
corrected reading); prove both from a concrete driver model or the equivalence claim stays
withdrawn. Code hypotheses N1–N2, E1–E4 in the module header.

**2026-12-14 — IC-5 (`IpmStepRules`), IF-1 remaining (`IpmFilterBudget`), IM-2
(`IpmOptionLattice`).** Status: proved (statements reviewed 2026-12-14).
*IC-5 Q2* (`barrier_math.h:62-73`, `ipm_solver_globalization.cpp:933-961`): `ftbAlpha_pos`,
`ftbAlpha_le_one`, `ftb_keeps_margin` + `ftb_keeps_positive` (EVERY α in (0, cap] keeps
`(1−bfrac)·s > 0` — the whole backtracking ladder), `block_min_safe` (both shipped rules
preserve interiority of every capped block; the shipped enum has exactly two rules — the
removed variants' hole is guarded by `refuse_removed_enumerator`), `eqmult_sign_unprotected`
(no cap is derived from λ_e; a full admissible step can flip its sign — the formal retire
rationale). *IC-5 Q3* (`feasibility_stall.h`): `kNone_dispatch_never` (accept-everything stage
⇒ rejected-trial dispatch identically false), `observe_fires_iff` (exact per-step
characterization), `plateau_or_decrease_never_fires`, `zero_best_never_fires` (the finishing
guard), `elevated_window_fires` (50 consecutive elevated observations DO fire). The detector is
the exact ELEVATED-WORSENING detector — by its own theorems plateaus and slow improvement never
fire; only 50 consecutive observations ≥ 1.25× the best do — NOT a complete replacement for
rejected-trial dispatch. *IF-1 remaining* (`filter_acceptance.h:17-30`): the counting unit is
the RESET EPOCH — a working filter/reset-counter instance as ARMED, opened at μ-events
(`ipm_solver.cpp:4454-4456`), at every feasibility-phase entry
(`ipm_solver_globalization.cpp:2221-2254`), and at every acceptance-state RETRACTION, which
rolls the clear counter back and re-arms the cap (`restore_acceptance_state`, `:2176-2181`;
the exit restores the stashed instance, `:2282-2285`; the counter is zeroed at both
`initialize_bounds`, `:2039-2048`, and `reset_bounds`, `:2050-2056`). `budgeted_clears_bound`
(clears ≤ 5·(epochs) in every prefix — CORRECTING this entry's earlier `5·(μ-events+1)` bound,
which was false: two feasibility entries at one fixed μ admit 10 clears at zero μ-events),
`clears_eventually_stop` (the period-4 clear cycle of `clear_cycle_counterexample` is
unreachable in any run whose μ-events, feasibility entries and retractions are
budget-bounded). *IM-2* (`ipm_options.cpp:294-316`,
`ipm_solver_presets.h:61-131`): `allTriples_complete`, `valid_card` (the valid set is exactly
10 of 16), `presets_valid` (all five shipped presets valid), `refusals` (both guard families
checked). Code hypotheses Y1–Y3, V1–V2, L1 in the module headers.

**2026-12-14 — IR-4 (`IpmWatchdog`), strat Q8 / ipm-rep #35.** Status: proved (statements under
review). `WatchdogState` (`watchdog.h:95-174`, trigger 10 / trial cap 3 at `:25-26`)
transcribed; `revert_characterized` (a revert EXACTLY from an armed, same-μ, exhausted,
no-progress window), `relax_characterized` + `window_closes` (at most `M − 2` relaxed outcomes
after an arming; each activation commits ≤ `M − 1` relaxed iterates — 2 at the shipped cap —
before progress or revert), `snapshot_invariant_along_relax` (the revert target is the
**ARMING-TIME CURRENT ITERATE** — review correction: NOT a "last strategy-accepted iterate".
With only the watchdog enabled (`NoopRecovery`, `ipm_solver.cpp:1238-1272`) the first `T − 1` fully rejected
iterations are COMMITTED UNACCEPTED (`kAcceptAsIs` commits `XSL += α·DXSL` at `:4777-4790`,
`:5195-5205`, with `notify_step_accepted` only on judged accepts, `:4950-4965`), so the arming
snapshot (`ipm_solver_globalization.cpp:1590-1618`, "XSL as it stands right now") can be an
unaccepted drift point; "revert = known-accepted state" additionally needs IC-1's never-commit
repair; the driver-side installer exactness is hypothesis W1),
`arming_consec_lb` + `consec_le_calls` + `accept_breaks_run` (≥ 10 consecutive shortened
iterations, unbroken by an accept or μ-change, precede every arming),
`mu_change_resets_not_reverts` (a μ-change mid-window resets, never reverts). The "shortened"
narrowing stays hypothesis W2 (hven-original, ON/OFF empirical). Code hypotheses W1–W3 in the
module header.

**2026-12-14 — IR-5 (`IpmL1Condensation`), ipm-rep #37 / C.8.** Status: proved (statements
reviewed 2026-12-14). The condensed l1 restoration's per-row block elimination
(`l1_restoration.h:60-125`; `update_pivots`, `condensed_residuals`, `recover_elastic_steps` at
`ipm_solver_globalization.cpp:2628-2784`) against WB06 §3.3's explicit elastic system, one row
(elastic groups of different rows never couple, so the scalar identity is the block identity):
`pivot_pos`; `recovered_satisfy_eliminated` (the shipped recovery honors (E2)–(E5) for every
Δy); `eliminated_forces_recovery` (the elimination is invertible — the recovered steps are the
unique consistent completion); `condensed_iff_row` (the shipped pivot and r̃ are algebraically
exact — this one needs no interiority: it is a ring identity in the quotient atoms);
`step_identity` (C.8, PER ROW: the LOCAL row Schur-complement formulas are algebraically exact
at the same state and μ — the full x/y vector system's projected-step identity is one lifting
step beyond this lemma and not proved; a full-RUN divergence is NOT diagnosed from it —
trajectories also differ through initialization, barrier schedules, regularization, line search
and the documented restoration deviations, on top of floating-point; STEENBRD's 116.7× miss
stays empirical and gates the 0.2.0 decision, per deviation (a)'s disclosed 1/μ pivot conditioning
asymmetry). Code hypotheses C1–C3 in the module header.

**2026-12-14 — IC-1(a), IC-2 restored (27b), IC-4, IU-3 (`IpmConformed`).** Status: proved
(statements reviewed 2026-12-14). *IC-1(a)* (strat Q1; `watchdog.h:33-49`): `ladder_exponents_cover`
(the extended ladder's seeding arithmetic is exact — tested exponents are
`{0, …, m(1+N) − 1}`, no re-test, no gap), `committed_below_every_tested` +
`committed_not_tested` (the exhaustion commit `d^{−m(1+N)}` was never examined, at every
budget — qualified: C++ validation permits `m = max_line_search_backtracks = 0`
(`ipm_options.h:257`, "Must be >= 0"; default 2), where there is no internal ladder and the
statements are vacuous; "at every budget" means every budget with `m ≥ 1`, hypothesis X1).
[CHANGED 2026-12-14, F-1: "never examined, at every budget" is WRONG as a reading of the code;
the two lemmas' arithmetic and names are unchanged. Code at f651ed1f8: the commit is always the
ORIGINAL ladder's `d^{−m}` — the extended chain's exhaustion returns `kAcceptAsIs` without
writing `alpha` (`ipm_solver_globalization.cpp:1557-1577`), and `XSL += alpha * DXSL` commits
(`ipm_solver.cpp:5200`). (i) Extended backtracks OFF, the shipped default
(`max_extended_backtracks = 0`, `ipm_options.h:244`): the committed rung `d^{−m}` is UNTESTED.
(ii) Extended backtracks ON: the committed point `XSL + d^{−m}·DXSL` was examined at extended
call 0, rung 0, and REJECTED [CHANGED 2026-12-14, F-1b: was "rejected or un-evaluable"; an eval
error diverts to the un-evaluable fallback, `ipm_solver.cpp:4811ff`
`else if (eval_error_log_.count_ > eval_errs_before)`, α → 0], and is committed anyway —
committed DESPITE REJECTION, not "never examined"; `d^{−m(1+N)}` there is the chain's discarded local
scale. New companion `committed_rung_tested_iff`: `d^{−m}` is a tested rung iff `N ≥ 1`
(`m ≥ 1`). Audit +1.]
*IC-2* (the CONFORM's restored half): `corrected_27b` — a ONE-DIMENSIONAL Taylor bound along
the ray: for an abstract `φ` with an `L·t`-Lipschitz-at-0 derivative, W&B05 (27b)'s shape holds
with `C_f = L`, and the `λᵀc` misfit of `T4_27b_fails` is gone identically for a φ-faithful
slope. NOT proved: that `φ` is the IPM barrier objective, that any concrete C++ expression
computes `φ′(0)` (the shipped dirderiv at `ipm_solver_globalization.cpp:1040-1043` carries the
Lagrangian contribution), or that the per-ray `L` is W&B05's uniform `C_f` — the lemma licenses
the conform's DIRECTION; it supersedes the 500-line bounded-multiplier salvage in direction,
not with a completed patch proof. *IC-4* (ipm-rep #20/C.5; `ipm_solver.cpp:616-709`, WB06
(16)–(17)): `unclamped_ratio_unbounded` (the expected counterexample half — nothing bounds the
unclamped λ_i ratio; positivity of all three witnesses now in the statement), `clamp_sandwich`
(`μ/κ_Σ ≤ v·x ≤ κ_Σ·μ` by construction under the clamp FORMULA, per component — the algebraic
ingredient of the λ_i-extension CONFORM. Caveats: the shipped clamp runs on the free-mode
surrogate `mu_clip` (`ipm_solver.cpp:628-685`), not the live μ; equality multipliers stay
unclamped; no uniform multiplier bound as a slack → 0 follows; and it does NOT remove IC-2's
exposure — independent conforms). *IU-3* (ipm-rep C.11;
`ipm_solver_globalization.cpp:1964-1979`; frozen entry reference `ipm_solver.cpp:3591-3600`,
`:3687-3693`): REWRITTEN this review round. `shipped_exit_implies_klv_gate` /
`shipped_exit_contract` / `ipm_shipped_exit_contract` — with entry membership
`θ_ref ≤ τ_stash`, the shipped two-comparison exit (`θ_r ≤ τ_stash ∧ θ_r ≤ β·θ_ref`) already
implies the KLV gate `θ_r ≤ β·min(τ_stash, θ_ref)`, so `klvExit`'s membership, contraction
(ρ = 0.99995 at the IPM constants) and margin all hold — SCOPED to a GATED kIterationLimit
exit, PROXIMAL mode (one ℓ1 measure on both sides), from a membership-respecting entry. OPEN
EXPOSURES (non-exhaustive): (a) the nested and proximal near-feasible resumes SKIP
`is_infeasibility_sufficiently_reduced` and still re-base
(`exit_feasibility_restoration_nested`, `ipm_solver.cpp:3557-3566`;
`leave_restoration(…, "resumed")`, `:3639-3658`); (b) nested mode MIXES NORMS — ℓ1 entry
reference and width (`:1528`; `ipm_solver_globalization.cpp:1036`) against the ∞-norm
`θ_orig = original_infeasibility_inf()` fed to gate and re-base (`:3541-3544`, `:1816-1825`,
`:1795-1796`; the SR-6 shape `(1,0)→(0.6,0.6)` passes, τ⁺ = 0.8, resumed ℓ1 = 1.2); (c) entry
membership can be broken non-exhaustively by the untested exhaustion commit (IC-1's path;
[CHANGED 2026-12-14, F-1] untested at the shipped default, examined-and-not-accepted with
extended backtracks ON), the
watchdog kArmed/kTrialRelax commits (`ipm_solver_globalization.cpp:1605-1620`), kTrialRevert
reinstalling the snapshot without restoring the width (`:1633-1656`), the ungated exits in
(a)/(b), and the unchecked `try_soft_feasibility_step` (`ipm_solver.cpp:4930-4936`). WITHDRAWN:
`shipped_resume_run_counterexample` and the claim that the menu's option (a) is false — the
withdrawn model omitted the shipped `β·θ_ref` comparison and the frozen entry reference; its
boundary run `h ≡ 1` contradicts entry membership. No run-level `h → 0` claim is made for the
shipped IPM (`resume_contractive_theorem1` hardcodes KLV switching + `klvUpdate`; the shipped
IPM uses W&B switching + the max update — a run theorem over that relation is future work).
`ipm_klv_resume_contract` stays as the CONFORMED-exit contract. Code hypotheses X1–X4 in the
module header.

Build time (informational): a clean build of the seventeen `GlobalizationProofs` modules took 41 s
wall time (mathlib from the cache, `nice -n 19`, 3 threads).

**2026-12-14 — SR-5 foundation: the nonsmooth-composite module
(`Nonsmooth/OneSided`, `Nonsmooth/MaxRule`, `Nonsmooth/L1Rule`). Reviewed 2026-12-14.**
Review provenance: independent review at 6ec655de9; re-review plus first review of SocArmijo
at 1cc23f4a2; signed off 2026-12-14. Reviewed means the statements and prose are
faithful as scoped, nothing more: it is not a solver-run convergence claim, and a conditional
schema stays conditional. The review @ 6ec655de9 found files 1–3 mathematics faithful, with
one wrong header sentence in file 1 (OneSided, since fixed). (Per PROCESS rule 2, README
wording changes only after sign-off: this entry's earlier label "Files 1–3 FAITHFUL
(faithfulness review @ 6ec655de9)" had been written before the re-review.) Status: files 1–3 proved; file 4 (the shipped-constant
statements) is committed as `Nonsmooth/CompositeArmijo` — see the next entry. One-sided second-order
expansions `ψ(t) = ψ(0) + p·t + (q/2)·t² + o(t²)` at `0⁺`, defined along PARABOLIC ARCS
`t ↦ x + t·d + (t²/2)·w` from the start (ray = `w = 0`); the arc-vs-ray decision and its SOC
code evidence (`sqp_solver.cpp:11652`, `soc.h:41-48`) are `notes/nonsmooth-arc-decision.md`.
*OneSided*: `coeff_zero_of_isLittleO`/`unique` (coefficient uniqueness), the expansion
algebra (`add`/`const_mul`/`neg`/`sub`/`const`/`poly`), the value limit and sign lemmas
(`tendsto`, `eventually_pos_of_pos`, `eventually_pos_of_slope_pos`),
`hasRightExpansionAt_of_hasDerivAt` (Peano-form Taylor by the `corrected_27b`
mean-value route), agreement with `deriv`/`iteratedDeriv` for C² functions
(`ContDiffAt.hasRightExpansionAt`, `_iteratedDeriv`, `eq_deriv`), and the arc layer
(`arcPath`, `HasArcExpansionAt`, `hasArcExpansionAt_ray_iff`). *MaxRule* (active sets
explicit, tie cases enumerated): `eventually_lt_of_value_lt` / `eventually_lt_of_slope_lt`
(inactive pieces eventually strictly below — never silently ignored), `max_of_value_lt`,
`max_of_slope_lt`, `max_of_tie` (`q = max q₁ q₂`, via the half-sum identity and
`abs_of_degenerate`), and the n-ary rule by induction on the two-function lemmas
(`sup'_expansion_spec`, `sup'_hasRightExpansionAt` with `A = {i | gᵢ(0) = M}` and
`B = {i ∈ A | pᵢ = P}` explicit, `eventually_lt_sup'_of_inactive`). *L1Rule*: all three
`|u|` cases as theorems — `abs_of_pos`/`abs_of_neg`/`abs_of_ne_zero`,
`abs_of_root_slope_pos`/`_neg`/`abs_of_root` (`(|p|, sign(p)·q)`), and the DEGENERATE kink
`abs_of_root_degenerate` (`u(0) = 0`, `p = 0` ⇒ `(0, |q|)`, including the `u″(0) = 0`
subcase `abs_of_root_degenerate_flat`) — plus the plus-part cases
(`posPart_of_pos`/`_neg`/`_root_slope_pos`/`_root_slope_neg`/`_root_degenerate`,
`(0, max(q,0))` at the degenerate kink), matching `second_order_certificate.h:21-23`'s row
classification. PER-ARC throughout: no uniformity in the direction or arc is claimed
anywhere; file-4 statements that would need one introduce it as a named hypothesis. Audit:
+50 theorems (262 → 312), axioms propext/Classical.choice/Quot.sound only, no sorry.

**2026-12-14 — SR-5 file 4 (`Nonsmooth/CompositeArmijo`): the shipped-constant statements,
PROVED after statement review. Reviewed 2026-12-14.** Review provenance: independent review at
6ec655de9; re-review plus first review of SocArmijo at 1cc23f4a2; signed off
2026-12-14. Reviewed means the statements and prose are faithful as scoped, nothing more: it
is not a solver-run convergence claim, and a conditional schema stays conditional. The
same-day statement review approved
S0/S1/S2/S3/S5/S7 as written and required R1–R4, applied exactly; the approved proof push is
this module. Shipped constants as defs with checked artifact equalities (`sigmaArmijo` 1e-4
funnel.h:98, `betaFunnel` 0.99 :110, `remainderFactor` 16 second_order_certificate.h:107,
`sigmaEscape` 1e-4 second_order_certificate.cpp:45, `maxEscapes` 3 sqp_options.h:565).
*S0/S1*: `hasRightExpansionAt_sum`, `composite_h_arc_expansion` — the certificate's h″
classification formula (second_order_certificate.h:19-24), assembled row-by-row from files
2–3. *S2*: `refute_sound` (+ `eventually_pos_of_curv_pos`). *S3*: `probe_step_dominates`
(the t₁ formula, C = 16). *S4 (R1)*: `probe_sound` — the direction the exact-mode REFUTE
relies on, under the named H-NOISE budget hypothesis (the R1 finding on the shipped budget's
three-role compound is in `notes/nonsmooth-file4-statements.md` §S4; H-NOISE has TWO
named-empirical cores: per-row evaluation error ≲ 4ε(|c| + |∇c|·|x|), a conditioning
assumption on user code, and x-only magnitudes) — and `probe_complete` (completeness half,
now about the READINGS under the same H-NOISE); the vacuous eventual form dropped (R2).
*S5*: `escape_armijo_eventually` at `sigmaEscape` — a CONSISTENCY fact only (the shipped
search doubles outward from 4t₁ on box-clamped points). *S6 (R3)*:
`multiplier_signs_determined` — the kink multipliers' signs PROVED from
stationarity-along-d + criticality + the ℓ1 boxes — and `pass_quadratic_le_composite` with
H-MULT reduced accordingly. The `kMultiplierInconsistent` refusal checks a stationarity
PREMISE to 1e-3 relative (second_order_certificate.cpp:519), not this conclusion; the code
imposes the conclusion by orienting the cone by price. *S7*: `escape_budget_le`,
`escape_h_strict_chain` (over the alternating restored/escape sequence; the restarted
sub-solve's no-increase is the named H-RESTART, not shown by the code). *S8 (R4)*:
finite-scale `soc_arc_armijo` / `soc_full_step_armijo` / `soc_arc_funnel` with named H-REM2
— BOOKKEEPING as stated (`q`, `R` free; H-MODEL's `−Δ` slope is not the code's
`pred_df = −(g·p + ½pᵀHp)`; Armijo / Eq. (12) conjuncts only; Eq. (11) is on f alone),
kept for history and SUPERSEDED by `Nonsmooth/SocArmijo` (below). The former `maratos_*`
example is renamed `arc_coefficient_example_ray` / `_arc` / `_bound_gap`, an unconstrained
arc-vs-ray coefficient illustration (RULE-LEVEL), not the Maratos effect. The eventual
forms survive only as `*_first_order` lemmas, labelled no-second-order-content, `hq` removed.
**Non-claims (tolerance gaps, carried from S1 through S2–S6):** the Lean model classifies rows
exactly (code: `feas_tol`), reads faces exactly (code: 1e-9), takes criticality and
multiplier stationarity exactly (code: slope to `eps1`, stationarity to 1e-3·zscale +
stationarity_tol per free coordinate, prices snapped at a 1e-6 margin), and carries no bound
multipliers. So the shipped REFUTE does NOT establish `refute_sound`'s hypotheses — the
exact-mode code verifies a lower h at three probe points within the probe radius — and
`pass_quadratic_le_composite` is a per-direction, single-multiplier inequality, not the
max-over-multipliers SONC. Faithfulness review @ 6ec655de9: fix round applied (items 1, 2, 4,
smaller items); item 3 replaced by `Nonsmooth/SocArmijo`. Audit: +27 theorems (312 → 339),
axioms propext/Classical.choice/Quot.sound only, no sorry; the fix round adds none (three
renames).

**2026-12-14 — SR-5 S8 replacement (`Nonsmooth/SocArmijo`), statements approved 2026-12-14
(note §S8-R), PROVED. Reviewed 2026-12-14.** Review provenance: independent review at
6ec655de9; re-review plus first review of SocArmijo at 1cc23f4a2; signed off
2026-12-14. Reviewed means the statements and prose are faithful as scoped, nothing more: it
is not a solver-run convergence claim, and a conditional schema stays conditional. *(i)* `arc_expansion_of_lipschitz_hessian`: along
the arc `(x, d, w)`, `q = φ''(x)(d,d) + φ'(x)(w)` (Euclidean `dᵀ∇²φ d + ∇φ·w`) is DERIVED and
the finite-scale remainder is bounded by `arcRemainderCoeff ‖φ''(x)‖ L ‖d‖ ‖w‖ t · t²` from a
NAMED center-Lipschitz Hessian constant `L` (H-LIPHESS) — `R` derived, not assumed — with the
little-o `HasArcExpansionAt` conjunct. *(ii)+(iii)* `soc_full_step_armijo_conjunct`: the KLV
Eq. (11) Armijo CONJUNCT on `f` alone (funnel.cpp:90) at the judged SOC point `x + (p + s)`
(sqp_solver.cpp:11652) against the code's `pred_df = modelDecrease = −(g·p + ½H(p,p))`
(sqp_solver.cpp:1217-1225), under the HYPOTHESIS H-SOCGAP, checkable given `L` (`B(1)`
contains the named-empirical Lipschitz constant `L`),
`½(φ''−H)(p,p) + φ'(x)s + B(1) ≤ (1−σ)Δ` (model gap and arc term explicit; the shipped SOC is
not shown to achieve it in general); `soc_armijo_identity` shows it is sharp up to the
remainder. Conjunct only: acceptance also needs `h_new ≤ width` (:63) and the switching
branch (:86); nothing applies in full-step mode (:58). *(iv)* Powell's classical Maratos
problem (Chamberlain, Powell, Lemaréchal & Pedersen 1982, §3, Eqs. (3.1)–(3.4)), RULE-LEVEL
under named idealizations (H = I, exact QP solves, TR inactive, obj_scale = 1,
second_order_correction on (the default) and elastic not applied (the SOC trigger,
sqp_solver.cpp:11529-11530), no equality-basis reduction so the NON-reduced
`build_soc_subproblem` branch is the one taken (:11540-11544), not full-step, iterate on the
circle): `powell_qp_step` / `powell_soc_qp_step` (p
and p + s minimize the unshifted / soc.h:41-48-shifted QP), `powell_full_step_fails` (f-type,
raises h — the SOC trigger — and fails Armijo), `powell_soc_passes` (the corrected point
passes, with closed forms), and the consistency instance `powell_socgap` /
`powell_soc_armijo_via_conjunct` (H-SOCGAP holds at Powell's data for |sin θ| ≤ 1/50, so (ii)
applies non-vacuously; the 1/50 is an artifact of the loose remainder bound, not of the
problem — with the exact remainder the gap condition holds at every θ tested, and
`powell_soc_passes` gives the Armijo conjunct for all θ with sin θ ≠ 0). Non-claims: the ceiling at the corrected point (it reduces to
`width ≥ sin⁴θ/4`, `powell_soc_width_iff`) and the full funnel verdict are not stated. Audit:
+35 theorems (339 → 374), axioms propext/Classical.choice/Quot.sound only, no sorry.

**Criticality sign-off (2026-12-14).** Every entry from here to the end of this section (SQ-1
layer 3, SQ1-T6, IF-2, the N4 consistency models, the F2/F5 labels, the F3 cap-cost pair and
the fix rounds; NOT the P-1/P-2/P-3 appends, which carry their own provenance below) is
REVIEWED: independent review at `61935b2de`, scoped re-review at `748e45a17`, final
wording checked at `26d49fdcd`; signed off 2026-12-14.
"Reviewed" means the statements and prose are faithful as scoped, nothing more: it is not a
solver-run convergence claim, and a conditional schema stays conditional. The per-entry
"UNREVIEWED" tags below are replaced by "reviewed 2026-12-14". The entries are dated appends:
where an earlier entry's wording was corrected, the correction is in the later fix-round
append (and in the module docstrings), and the later text governs.

**2026-12-14 — SQ-1 layer 3 part 1 (`SqpCriticality`), the criticality/trichotomy skeleton
(APPROVED-WITH-CONDITIONS implementation, statements-first).** Status: proved (statement reviewed
2026-12-14) for the green core; SIGNATURES ONLY for the trichotomy itself — the long-proof
statements live in `proofs/lean/notes/criticality-statements.md` and are the object of the statement review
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
a working copy outside the repository after that condition was set, consulted for branch structure only,
label retained pending a decision on that copy's standing) are all in `criticality-statements.md`. Kind: (A)
for the green core over the classified run model; (B) for everything touching L3/L5 (the
v0.2.1 safeguard + Δ° reset contracts, not shipped behaviour).

**2026-12-14 (later the same day) — SQ-1 layer 3 part 2: review changes and the approved proof
push.** The statement review (2026-12-14) returned APPROVED TO PROVE with required change R1 (the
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
decision — not proved. FLT02 standing (decided 2026-12-14): the working copy outside the repository may be consulted
for structure; UNVERIFIED-AGAINST-SOURCE stays until the faithfulness review lifts it. Kind:
(A) over the classified run model for the theorems as stated; (B) in force for L3/L5's contract
reading (safeguard + Δ° reset, not shipped at f651ed1f8 — §5 findings unchanged).

**2026-12-14 (third entry, same day) — SQ1-T6 decided PROVE AS STATED; proved, with corollary.
Reviewed 2026-12-14.** The decision on the proof-push hand-back: T6 signatures accepted, T6 to be
proved as stated. `sq1_carry_forward_floor` is green: induction with invariant
`min(Δ_{K₀}, γ·Δacc) ≤ Δ_k`; at major k+1 the ladder's `hstart` comes from `hNoSub` at k+1 plus
the rung bound `Δ_{k+1} = Δstart(k+1)·γ^j ≤ Δstart(k+1)` (γ < 1) — the route flagged at review,
not from `hcf`, and no monotonicity of `h` is used; `hcf` only carries the invariant into the
next start radius. Docstring states plainly that `hNoSub` is NOT assertable in code (`μ` is an
analysis constant); its role is to identify what the v0.2.1 Δ° reset buys
(`SqpCauchy.carry_forward_vanishing_run` is the matching negative). Corollary
`sq1_carry_forward_fTail_false` (SQ1-T6c): T6's floor discharges `sq1_fTail_false`'s
committed-radius floor hypothesis, so the f-branch conclusion holds under carry-forward +
`hNoSub` with NO L5. Audit: 280 declarations, three standard axioms, zero sorry. Kind: (A)
over the classified run model; `hNoSub` itself is explicitly non-assertable — analysis-only.

**2026-12-14 (fourth entry, same day) — IF-2 released statements-first: the filter/WB05
instantiation's statements document and green structural core. Reviewed 2026-12-14.** IF-2 was
released IF-2 (held since SQ-1's condition 1) as statements-first, judged against WB05 only
(Wächter & Biegler, SIAM J. Optim. 16(1):1–31 (2005); source held and read — no
UNVERIFIED-AGAINST-SOURCE label needed for it). New module `FilterCriticality.lean` holds
only the cheap green core: `Wb05Cert` (the certificate slot at WB05 Lemma 2's slope form —
instantiating SQ-1's skeleton, nothing duplicated), `wb_crit_run_theta_tendsto` ((51a) for
classified runs, a one-line wrapper over `WB_theorem1`), `mem_of_pair_le` (the
(19)/(42)/(43) membership mechanism). Everything substantive is a type-checked SIGNATURE in
`notes/filter-criticality-statements.md`, awaiting statement review: IF2-PM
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
headline hypothesis sets CONSISTENT (the N4 standing requirement): `sq1_trichotomy` and
`sq1_trichotomy_with_hb` hold on the stationary feasible-critical `Unit` run `sqRun`
(funnel switching is non-strict, so a zero-progress f-step is acceptable); `wb_theorem2`
holds on the halving run `ifRun` on ℝ (WB05's strict (9) + the gated hL4 exclude stationary
models — the structural observation the file records). Classification per the
standing rule: RULE-LEVEL, both — toy oracle data, no solver-run claim.

**2026-12-14 (append, reviewed 2026-12-14 — labels, F3 signature, flag closures):** F2/F5 decided LABEL,
keep — recorded in `notes/globalization-menu.md` (dated append): F2 conforms to the published
θ_min variant (WB05 Remark 4; WB06 §2.3, gated (19)); F5 is WB06 §3.2 Case I's filter
re-initialization heuristic (hven bounds it by a per-phase cap instead of the θ_max decrease;
tail fact: `IpmFilterBudget.clears_eventually_stop`). The F3 "what the cap costs" NEGATIVE
signature is type-checked and recorded in `notes/filter-criticality-statements.md` §9 —
SIGNATURE AWAITING DECISION, DO NOT PROVE; classified RULE-LEVEL (shipped facts: the N = 2
cap, divisor 2, commit-untested fallback; everything else oracle abstraction). Flag closures
(dated appends in the module headers, reviewed wording untouched): SS-1's SLIQUE note now
cites BGNW 2004 §7 (7.1)/(7.2) pp. 36–37 with the residual pred-denominator ambiguity named
(BGNW 2005 has no SOC treatment); IR-4's watchdog note now cites CPLP82 §2 Steps 3–5,
pp. 4–5. Review-lens pass (the tranche-1 review addendum): T5's docstring and the statements doc
§8 now state the conditional-schema reading explicitly.

**2026-12-14 (append, reviewed 2026-12-14 — F3 proved with paired positive):** PROVE was decided on
the F3 negative signature. `wb_cap_cost_theta_stall_exists` (FilterCriticality.lean): under
the shipped ladder structure (N = 2 cap, divisor 2, commit-untested fallback — the shipped
defaults) an oracle run satisfying IL1–IL5, IL7 and the IL2 package stalls at θ ≡ 1 forever —
Theorem 1's θ → 0 fails. Paired positive `wb_uncapped_first_accept_on_cap_witness`: on the
SAME data the uncapped factor-1/2 ladder accepts at α = 1/8 (shipped (8a) margin:
15/16 ≤ 1 − 1e-5; rung 1/4 fails both (8a) and (8b)) and θ strictly decreases — the cap is
the sole cause. Witness runs the SHIPPED filter constants. Classified RULE-LEVEL; the
ε₁ < θlo disclosure and the feasibility-half scoping are in the docstring. Statements doc §9
addendum records the decision and the margin arithmetic.

**2026-12-14 (append, reviewed 2026-12-14 — faithfulness-review fix round on the criticality entries):** the
tranche review of these entries came back SIGNOFF NO on three SQ-1 items (IF-2 judged well
calibrated); one fix round landed, and its scoped re-review is recorded at `748e45a17`
(the Criticality sign-off above).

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
  review verified Thm 7's branch structure against the SIAM PDF (case 1 pp. 55–56, case 2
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

**P-1/P-2/P-3 sign-off (2026-12-14).** The three appends below and their R1–R9 fix round are
REVIEWED 2026-12-14: independent review at `50bb2c149`; fix round verified by a diff check at
`418fcb6e7`; the R6 witness `sq1_noSub_propagates_consistent` and the ungated-ladder lemma were
checked at statement level only. Reviewed means the statements and prose are faithful
as scoped, nothing more: not a solver-run convergence claim; a conditional schema stays
conditional.

**2026-12-14 (append, reviewed 2026-12-14 — P-1: does `hNoSub` propagate?):** new module
`SqpNoSubPropagation.lean` (statements doc §10). PROVED, with one quantifier correction to the
review's sketch.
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
- **FINDING (code @ f651ed1f8).** The shipped radius never drops below
  `trust_region_min` (validated `> 0`). Every shrink is `shrink_hits_floor`-guarded. Decision
  (2026-12-14): hL5 holds with Δfl = trust_region_min on every major the run model represents.
  [CHANGED 2026-12-14, flag 3; replaces: "A radius collapse is not prevented; it becomes a
  restoration request or one of the finite stops below, all outside the infinite-run model."] A
  radius collapse is not prevented. A floor-triggered restoration that RESUMES at h > 0 is a
  `restore` major inside the run model (r_coh); a restoration that does not resume, and every
  finite stop listed below, is outside the infinite-run model. Either way it ends the all-f tail
  the f-branch theorem reasons about. (The stops — `kTrustRegionFloor`,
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

**2026-12-14 (append, reviewed 2026-12-14 — P-2: consistency witnesses that FIRE the certificate):** new
module `CriticalityFiringModels.lean` (statements docs §11, both). RULE-LEVEL.
- **SQ-1.** `sq1_trichotomy_fires_consistent` and `sq1_fTail_liminf_fires_consistent` run on
  `sq3Run`. That run has f-steps only, with `h_k > 0`, `pred = ½·χ·min(χ, Δ) > 0` and one
  genuine Armijo backtrack per major. The hL3/hL7f/hL7h packages are non-vacuous: the gates
  open at major 0, so the rows are genuinely true inequalities there (T3 consumes rows only
  inside a contradiction branch no consistent model realizes). hL7h's gate is load-bearing.
- **IF-2.** `wb_theorem2_cert_fires` runs on the reviewed `if2Run` with the IL2 package
  `ε₁ = 1`, `ε₂ = ε²`. The gate is open at major 0 for every `ε ≤ 1`, so the certificate is
  [CHANGED 2026-12-14, flag 4; was "used"] non-vacuous: the gate opens at major 0, so the row is
  a genuinely true inequality there (on this all-f run `wb_theorem2` consumes the IL2 rows only
  inside `wb_fTail_crit_tendsto`'s contradiction branch, which the run does not realize), and
  `αmin > 0`.
- Each witness lists the regimes it does NOT exercise.

**2026-12-14 (append, reviewed 2026-12-14 — P-3: tangential bridge + ν ceiling):** statements doc §12.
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

**v0.2.1 IPM sign-off (2026-12-16).** The entry below ((a), the consistency model, (b)) is
REVIEWED 2026-12-16 (checked @ `4a72eea70`): review
@ `eaedfd930`, signed off subject to riders 1–4, applied and recorded in the statements note
("Review riders"); the scoped check accepted the rider-3 generalization at `eecce0761`; rows
marked "first-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (checked @ `4a72eea70`)" changed
after it. Reviewed means the statements and
prose are faithful as scoped, nothing more: not a solver-run convergence claim; a conditional
schema stays conditional. The per-entry "UNREVIEWED" tags below are replaced by "reviewed
2026-12-16".

**2026-12-16 (append, reviewed 2026-12-16 — v0.2.1 IPM targets (a) and (b), statements approved
2026-12-16, proved).** Statements, decisions and resolutions: `notes/ipm-v021-statements.md`. Contract
sheet: `contracts/ipm-v021-targets.md`. Kind (B) throughout: theorems about an ABSTRACT rule and
about linear algebra. **No claim about v0.2.1 code** (that branch is not merged); v0.2.0 anchors
are at `ef0cc6796`. Exact reals (rule 7). Papers: CZ16 = Chiang & Zavala 2016 (preprint), WB06 =
Wächter & Biegler 2006, cited by section and equation number only.
- **(a) `IpmV021Commit`: never-commit soundness for an abstract commit rule.** Reviewed
  2026-12-16 (checked @ `4a72eea70`). The relation
  `Commit` admits ladder accepts at the first acceptable rung `αtop x · r^j` that is the first
  rung or `≥ α_min` (absolute step `α`; `αtop x` is the ladder's top rung, the
  fraction-to-boundary step), a restoration exit after the first rung and every rung `≥ α_min`
  are rejected (**first-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (checked @ `4a72eea70`)** — the first rung is exempt from `α_min` in `Commit.ladderF`/`ladderH` `hmin`,
  `Commit.restore` `hrej`, `commit_none_cases`, and `v021_criticality_run`'s IL6R conjunct, which
  now includes `j = 0`; the proofs of `v021_T1`, `v021_no_cycle`, `v021_theta_tendsto` and
  `v021_criticality_run` are unchanged), and four LABELLED exceptions (`tiny`,
  watchdog `relax`/`revert`, `soft`); there is no untested commit. `commit_none_ref` makes every
  unlabelled commit a `FilterRef` step, so the reference-run theorems apply verbatim to
  all-unlabelled runs or tails. `filterRef_lands_admissible` (from any source),
  `namedExc_shape` (the tiny step takes the full step `αtop x`), `v021_T1` (T1 (iii) and
  `F_0 ⊆` always; (i), (iv) one step after every unlabelled commit), `v021_T1_mono` (T1 (ii) when no exception shrinks), `WB_theorem1_from`
  (W&B05 Theorem 1 from an admissible, `F_0`-containing start, by projecting the run; rider 2
  dropped the unused up-closure hypothesis `hup`, a stronger statement),
  `v021_criticality_run` (IL6 and IL6R of `wb_theorem2` by construction, for ladders from 1:
  stated at `αtop ≡ 1`; one conjunct added: restorations reject finitely many rungs, accepted by
  rider 1), `alphaMin_le_IL2`.
  **Conditional schemas** `v021_no_cycle` and `v021_theta_tendsto`: conditional on `hfin`
  (finitely many exceptions per μ-phase = H-TINY, H-WD-FIN, H-SOFT-FIN), which is established for
  no code. **H-WD-FIN: no bound on watchdog activations per phase is known for hven; this is an
  open item on the code side**, and H-WD-FIN stays an unproved hypothesis. Soft restoration is
  cited as WB06 §3.3.2 (confirmed 2026-12-16, rider 4). **Rung units (rider 3, generalized at
  `eecce0761`, accepted by a scoped check, 2026-12-16):** `Commit`'s rungs are `αtop x · r^j` in absolute `α`, `αmin` is compared in
  absolute `α`, and the pre-generalization form is the instance `αtop = fun _ => 1`. Changed
  statements: `Commit`, `LRun`, `NamedExc`, `namedExc_shape`, `commit_none_ref`,
  `commit_none_cases`, `commit_shape_step`, `commit_mono_step`, `v021_T1`, `v021_T1_mono`,
  `v021_no_cycle`, `v021_theta_tendsto` (each needs only `0 < αtop`), and
  `v021_criticality_run`, whose `hrun` is pinned to `αtop ≡ 1` (NOT carried over: `wb_theorem2`'s
  IL6 is on rungs `r^j` from 1, and its `j = 0` case needs `Δ = 1`). Absolute units are used
  because the `α/α_max` reading is not neutral: (9) carries `δ·α_max^{1−s_φ}`, and (18) keeps only
  its second term (the first picks up `α_max`, the third `α_max^{1−s_φ}`). A
  code defect found by this units note: under the new line search hven evaluates WB06 (19) and (23)
  (W&B05 (9) and (18)) in
  `α/α_max` units, making the left side of (19) too small by `α_max^{s_φ−1}`; it was stated (2026-12-16) to be
  being fixed to absolute `α`, so the absolute-units model is the target and the code will not
  match it until that fix lands. The WB06 §3.9 rule row `TinyRowWB06` (two consecutive tiny labels end the
  μ-phase; a rule row, not a code fact) gives `tiny_isolated_in_phase`,
  `tiny_isolated_final_phase`, `tiny_count_le`, and the RULE-LEVEL `tinyRow_not_hTiny`: the row
  does not discharge H-TINY.
- **Consistency model (rule 5) `IpmV021Consistency`.** Reviewed 2026-12-16 (checked @ `4a72eea70`; **first-rung change @ `4a72eea70`: REVIEWED 2026-12-16 (checked @ `4a72eea70`)**), RULE-LEVEL. `v021_consistent`: a concrete run
  (`θ = |x|`, `φ ≡ 0`, trial `x/2`, slope 0, top rung `αtop = 1/8` at `x = 1/2` and `1/2`
  elsewhere; `1 →tiny 1/2 →relax 1/4 →soft 1/8 →revert 1/2 →restore 1/16 →` ladder h-steps at
  rung `αtop·r^0 = 1/2`) satisfies every hypothesis at once, with `hfin` at `K = 4` and
  `0 < αtop < 1`; commit 4 rejects every rung, with `α_min = 1/4 > αtop = 1/8` there (so its
  `hrej` ranges over the first rung only), and the revert target is inadmissible.
  `v021_consistent_fires` applies both conditional schemas. Degenerate in the f-branch, and the
  trial does not depend on `α`. Not exercised: a first-rung accept with `α_min > αtop`, f-type
  commits, backtracking below `αtop·r^0`, a
  shrinking revert, an augmenting tiny step, several μ-phases, `v021_criticality_run`, and what
  the v0.2.1 exception criteria are.
- **(b) `IpmInertiaFree`: the inertia-free curvature test.** Reviewed 2026-12-16. Pure linear algebra; no
  symmetry, definiteness or inertia of `H` is used. `slope_identity` and the bounds
  `inertiaFree_descent` (CZ16 (4) and (28)), `_feasible`, `_strict`, `_of_nonpos`,
  `inertiaFree_bound_sigma`, `inertiaFree_bound_general` (with `δ_c` and solve residuals);
  `inertiaFree_descent_Jd`: the test read on `J d`, hven's DOCUMENTED DEPARTURE from CZ16 (no
  `−δ_c` block there, and (28) reads `c_k`), forced by `δ_c`; `deltaC_test_admits_ascent`
  (RULE-LEVEL): read on `c` with `δ_c > 0`, the test admits ascent even at `c = 0`. The CZ16
  (32) form: `inertiaFree_descent_cz32` gives `∇φ_μᵀd ≤ −κ·dᵀd + Λ·‖c‖₁` from `‖λ⁺‖∞ ≤ Λ`
  (Hölder, one norm pair; `‖c‖₁` is the shipped line search's θ, `ipm_solver_globalization.cpp:1036`
  @ ef0cc6796), and `inertiaFree_descent_Jd_cz32`/`_feas` give the `J d` reading's form. Two
  consistency witnesses. Not covered: condensed rows, SOC, far-slack rows, how often the test
  passes, any inertia statement, floating point beyond `e₁`, `e₂`.
- Audit: 475 → 530 entries in `globalization-axioms.txt`, the 475 earlier entries byte-identical;
  `axioms.txt` and `qp-kernel-axioms.txt` unchanged; standard axioms only, no `sorryAx`.

**2026-12-16 — SQP driver model, P1 long push (`SqpDriverRun`, `SqpDriverCases`).** Status:
**REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @ 0c1ffb925)** (PROCESS rule 2; statements approved at `12ca39b20`). Code pin `ef0cc6796` (tag `v0.2.0`). Every row is a statement about the MODEL of
`SqpDriver.lean`; model↔code completeness, for normal returns, is not a Lean theorem (push-site
census plus the Linux replay, `contracts/LINUX-WORKLIST.md` LBL-0). Tolerance gaps in every row: ℝ width (FP-11),
ℝ `h` (FP-9), NaN fails every comparison (FP-15), `FunnelStrategy` only, production build only.
Scope: normal returns only. Exception unwinding (callback and evaluation throws,
`record_interrupted_solve`) is out of scope and has no arm or constructor (P1 review fix round
2026-12-16, finding 3).
- **`runMajor`** (`SqpDriverRun`): the body of `RunMajorSig`, `finish ∘ branch`. `branch` is the
  routing if-cascade of S:8965-11909 in code order; `finish` makes each leaf's writes verbatim
  from its `Major` constructor, reusing `restoStep` at the four requesters. Definition, no
  theorem. `Ans` gains `rbBest` (the rollback's best, S:9461-9464) so that `runMajor` is a
  function of its answers.
- **`accept_has_step`** (`SqpDriverCases`): on admitted answers an accepted verdict on the
  optimal branch has a trial point. Consumes QP-14 [R] (new at the re-pin; size half on QP-2, [I] at `ef0cc6796`, [R] at `907091f84`:
  enforced by the answer guard, QP-15).
  The model's `p = none` reading of an optimal answer rests on QP-15, enforced by code since
  `69dd2182c` ([R]; `demote_unusable_optimal_answer` at S:10893 demotes a mis-sized or
  non-finite optimal answer to `numError`), so the reading is never exercised. History, at
  `ef0cc6796`: QP-15 was ASSUMED, an open code defect, and the code's zero-step test could take
  such a step to the unjudged ZERO accept (reviewed 2026-12-16: review fix 3, correction 30).
- **`runMajor_sound` / `runMajor_complete` / `runMajor_cases`**: `Major` is the graph of
  `runMajor` on answers admitted by `AnsOk` and restoration answers admitted at the path's
  request (`RestoAnsOk`). Soundness assumes QP-14 only; completeness assumes nothing (the 26
  guards are pairwise exclusive). Model match-completeness, not code completeness (which, for
  normal returns, is the census plus the replay).
- **Transcription lemmas** (`SqpDriverTranscription`): `major_<leaf>_iff` for each of the 26
  constructors states exactly when a major ends at that leaf (the label table's guard over
  admitted answers, the sub-labels) and what it writes; each docstring repeats its
  constructor's anchor and "INVALIDATED BY" line. They record the permissive half of the
  corrected ST-2 set as guard facts: F1's guard has no floor conjunct, and the rung guards
  exclude only a shrink rung at the floor. The restoration shell: `restoStep_refuse` (RS-1/RS-2
  refusals are frames), `restoStep_admitted` (RS-4/RS-13 the outcomes past the refusals: a resume or an exit, from
  the first phase or the continuation; the continuation's budget refusal does not occur, since the
  P1 model correction, correction 33, and the statement has no refusal disjunct),
  `restoStep_entries` (entries count admissions, finding 5), `restoStep_frame` (the shell never
  commits or arms the rollback), `restoStep_resumed` (RS-8 writes), `restoStep_exited`
  (RS-10/11/15: only `x`, `λ`, `atStart`, the latch and the book move; `exitState` writes
  `atStart := false` on a kept restored point since the P1 review fix round 2026-12-16, finding 2).
  Model statements.
  `qpIn_pending` / `ansOk_qp_pending` (P1 review fix round 2026-12-16, finding 1): the QP
  dispatch's input is the post-build, PRE-dispatch state `preDispS`, so it carries the pending
  rung the code reads at S:10292-10295 and S:6942 before the S:10405 clear; the ladder takes the
  same input, the SOC the post-dispatch one.
- **Exhaustiveness** (`SqpDriverInvariants`): `Label.mem_all`, `Label.all_nodup`,
  `Label.all_length` (22 labels); `Label.pushSite_sorted`, `Label.pushSite_injective` (22
  distinct push lines of S at the pin, in push-site order); `Leaf.label_surjective`; the
  outcome-arm table `Leaf.ArmOk`/`Leaf.ContOk` with `major_term_arm`, `major_cont_leaf`,
  `arm_coverage`. With `runMajor_cases` and `accept_has_step` this is model match-completeness.
- **Mirror invariant** (`SqpDriverInvariants`): `mirror_step` (every continuing major preserves
  `fs.isSome ↔ funnel.full`, with the companion `fs.isSome → started`) and `mirror_reach` (on
  reachable states from `Init`; `Init` states `funnel.full = false` since the decision on
  notes §7 correction 8, option (A), 2026-12-16: [R] by construction, S:4380-4384 and FH:469;
  `reset()` FC:20-31 does not clear the flag).
- **At most one mutating verdict commits** (FH:227-235; `SqpDriverInvariants`): `judge_tau`
  (only `acceptH` moves the width), `vOut_width` (the verdict pipeline's up to three `judge`
  calls and the slack-reset retraction leave the major-start width or ONE h-type update of it by
  the committed context, with an `acceptH` verdict), `f1J_width`, `commit_width` (the major
  form: on the admitted answers the `Major` witness used, with the leaf's guard and its label
  computed from them, the width is unchanged or ONE `upd` at THAT leaf's context, `f1Ctx …` for
  a failure step and `(vOut …).ctx` for an accept, with verdict `acceptH`; restated in the P1
  review fix round 2026-12-16, finding 5). The FH:227-235 contract is a lemma of the model, not
  an assumption.
- **Rule-5 consistency model** (`SqpDriverModel`, approval condition 4; rebuilt in the P1 review
  fix round 2026-12-16, finding 4): a CONTRACT-LEVEL consistency witness. One variable, ONE
  equality row (`me = 1`, `mi = 0`, no bounds), `f(x) = (1 - 2x)²`, `c(x) = 1 - x`, every opaque
  carrier `Unit` (the equality basis is `Bool` since the P2 review fix round,
  `contracts/README.md` correction 27; every basis of this run is `false`), shipped funnel
  constants; `Ev` is the evaluation itself and `Sub` returns a
  read-back evaluated at its own point, `Qp`/`Lad`/`Soc` are the weakest relations satisfying
  their contract rows (QP-14 included). The QP and restoration answers satisfy the contract and
  are NOT claimed to be what the real engines return (`pred = 1` is a recorded reading, not a
  model's predicted decrease). A three-major run at `h > 0` (`x = 0, 0, ½, ¾`;
  `h = 1, 1, ½, ¼`), each QP step inside its radius (`p = 1` at `Δ = 1`, `p = ½` at `Δ = ½`):
  `REJECT_SHRINK/ARMIJO` (X1; trial `x = 1`, `f = 1`, `h = 0`), `ACCEPT/F·COMMIT` (A1; trial
  and commit at `x = ½`), `LADDER_RESTORATION/RESUMED` (E2; RS-7's reduction resume at
  `x_r = ¾`). Every witnessed hypothesis is proved by construction: `cm_valid`, `cm_Δmax`,
  `cm_contract`, `cm_init`, `cm_full`, `cm_major0/1/2` (with `AnsOk` and `Resto` admitted),
  `cm_admissible`, `cm_reach`, `cm_h_pos`, `cm_at_points` (every evaluation at its own point,
  `h = |c(x)|`), `cm_step_fit`; non-vacuity of the P1 theorems by application: `cm_graph`
  (`runMajor_complete`), `cm_mirror` (`mirror_reach`). The docstring lists what it does NOT
  exercise: 19 of 22 labels (23 of 26 constructors), `acceptH`, the other reject causes,
  `·STOPPED`, the floor, `Δ = +∞`, a step strictly inside the radius, a pending rung, the
  failed-QP branch, the SOC, the slack reset, the override, the zero step, the full-step mode,
  warm starts, R3, the feasible resume, refusals and exits, inequality rows and bounds, the
  sub-driver role, any non-finite BRANCH (NaN appears only as an inert recorded value: the
  watchdog residual and the infeasible QP's prediction), the limits. It does not witness the P2 statements; the
  conditional P2 theorem `se1_request_or_floorExit` takes `hroute`, which is EMPIRICAL and
  ORACLE-DEPENDENT, as a hypothesis, and this model neither witnesses nor uses it.
- **P1 review fix round (2026-12-16).** The decisions on the review of `d1741ec25`, findings
  1-6, are applied (`contracts/README.md` corrections 18-23): the QP oracle sees the pending rung
  (`preDispS`, `qpIn_pending`, `ansOk_qp_pending`); `exitState` writes `atStart` and keeps `λ`
  on a stopped non-finite exit; exceptions are out of scope (normal returns only); the
  consistency model above; `commit_width` tied to the leaf; the `/START` sub-label reads the
  state's `atStart`. P1 stayed UNREVIEWED until the scoped re-review; it is now REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @ 0c1ffb925).
- **P1 model correction (2026-12-16; reviewed 2026-12-16; `contracts/README.md` corrections 31-34).** By
  decision, after the P1 sign-off at `0c1ffb925`: `resumeState` writes the sub's latch
  (`latch := o.latch`, as both exits do; the code resumes with the stop set and stops at the next
  C0 poll); the all-rows continuation gets no candidate (`Resto`, `RestoOk`: `none`, S:8414); the
  continuation's budget refusal is removed from `restoStep` (unreachable in the code: R3's guard
  at S:8411 is its negation on the same values, recorded in `r3`); `Ans.eqbB` / `Ans.dropB` are
  read as the build's net equality-basis effect, B2's reduce refusal included (B2 fires only on
  a stale major). `restoStep_admitted`'s statement was then strengthened (cleanup after review): its first
  disjunct, the refusal that is never produced, is removed, and its uses adapted; no other theorem
  statement changes. The statements that quantify over `Major`, `Resto`,
  `RestoOk` or `restoStep` now range over the corrected definitions.

**SQP driver P2 sign-off (2026-12-16).** The P2 entry below and the P1 model correction above
(`contracts/README.md` corrections 24-34) are REVIEWED 2026-12-16: independent review
@ `90726562e`, scoped re-review @ `3d9b14d79`, signed off. The clean-up after it (`3f5d4cdeb`: the
impossible disjunct of `restoStep_admitted` removed; `2c0eab01f`: two docstrings) was checked
at sign-off. Reviewed means the statements and prose are faithful as scoped, nothing more. The
per-entry and per-file "UNREVIEWED" tags for P2 and for corrections 24-34 are replaced by
"reviewed 2026-12-16". QP-15 was, at the P1/P2 pin `ef0cc6796`, an ASSUMED row and an open code
defect. It is enforced by code since `69dd2182c`, by the answer guard
`demote_unusable_optimal_answer` (S:10893 at `907091f84`; the SOC answer at S:11738), which turns
a mis-sized or non-finite optimal answer into a failed subproblem; QP-15 is [R] at `907091f84`
(`SqpDriverBox.QP_15`; the P3-P5 entry below; wording of this record updated 2026-12-18).

**2026-12-16 — SQP driver model, P2 (`SqpDriverFrames`, `SqpDriverRadiusBook`, `SqpDriverStay`,
`SqpDriverRollback`, `SqpDriverBookPrefix`, `SqpDriverP2Model`).** Status: **reviewed 2026-12-16** (sign-off above;
PROCESS rule 2; statements approved at `12ca39b20`, with the decisions of 2026-12-16).
Code pin `ef0cc6796` (tag `v0.2.0`). Every row is a statement about the MODEL of `SqpDriver.lean`
(P1, reviewed). Tolerance gaps in every row: ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every
comparison (FP-15), `FunnelStrategy` only, production build only; the radius rows add exact ℝ
halving (FP-1). Map of the notes' §4 items to theorems: `notes/sqp-driver-p1p2-statements.md` §8.
- **Frames** (`SqpDriverFrames`, reviewed 2026-12-16): the micro-steps and per-branch states leave `Δ`,
  the book, the rungs, the rollback, `rej`/`counted` and `started` as the QP-9/EQ-7 [R] write
  census says.
- **P2-R** (`SqpDriverRadiusBook`, reviewed 2026-12-16): `radius_ge_min_reach` (`Δ ≥ trust_region_min` on
  every reachable state), with `shrunk_ge_of_not_floor`, `radius_ge_min_init/step/term`,
  `subCfg_valid`, the census `major_radius`. Unconditional given `Cfg.Valid`.
- **P2-B** (`SqpDriverRadiusBook`, `SqpDriverBookPrefix`, reviewed 2026-12-16): `book_step`,
  `entries_le_max_reach`, `entries_counts_admissions` (finding 5: `entries` counts admissions),
  and the run statements `book_isSolveRun_prefix`, `resume_count_le_max_prefix`,
  `accept_between_resumes_prefix` over a run of `n` continuing majors (APPROVED by the
  decision of 2026-12-16, `contracts/README.md` correction 26). The `IsLeafRun` forms `book_isSolveRun`,
  `resume_count_le_max_model`, `accept_between_resumes_model` were true but vacuous and are
  RETIRED (deleted): `isLeafRun_impossible` (correction 24) shows no solve has infinitely many
  continuing majors, and `cont_run_length_le` bounds a run of continuing majors by
  `maxIter - iter₀ + 1` (the budget clock rises at every continuing major; a `ROLLBACK/MEASURE`
  skips the exit test once).
- **P2-ST2** (`SqpDriverStay`, reviewed 2026-12-16): `rung_fresh` (QP-13), `rung_at_floor` (the
  restrictive half of the corrected ST-2 set). The stay set is X1 / F2 / E1 / Z0 (Z0 added in the
  P2 review fix round, `contracts/README.md` correction 27; Z0 keeps `x` and `Δ` and CLEARS the
  rung set, `eqbHandoffZero_frame`). `stay_run_bounded_count` (`N ≤ 4·(A + Z) + 3`, `A` the
  halving budget `⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]`, `Z` the number of Z0s; no conformance needed);
  `z0_at_most_once` (`Z ≤ 1` along any run of majors whose answers conform to the new contract
  row EQ-9: the equality basis's `on` bit is never turned back on inside the loop and the
  hand-off turns it off; `EqbConform`, `MajorEqb`, `eqb_on_step`); and, RESTATED over such runs
  with QP-14, `stay_run_bounded_sharp` (`N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 7`) and
  `stay_run_bounded` (`N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 3)`), with `Δeff = effRadius` the effective
  start radius (`Δmax` at `+∞`) and `Δmax < ⊤` a hypothesis. EQ-9 is a CODE-FACING hypothesis,
  [R] at the pin by its write census (`equality-basis.md`), asserted by the replay. Restates
  `SqpTrustRegion.rejection_run_ends`, whose premise is false (finding 2).
- **P2-SE1** (`SqpDriverStay`, reviewed 2026-12-16): `rejectShrink_frame` (discharges `hfrozen`),
  `rejectShrink_rungs`, `reject_floor_split`, and `se1_request_or_floorExit`, a CONDITIONAL
  SCHEMA: its `hroute` (the route stays an elastic reject) is EMPIRICAL and ORACLE-DEPENDENT and
  is the hypothesis; given it, the route ends in a request (X2) or a floor exit (T13) with the
  book frozen. Its hypotheses are satisfiable: one witness per conclusion (`p2_se1`, on a
  non-degenerate route since correction 29; `p2_se1_floorExit`, degenerate QP readings). Its
  route has no Z0, so its termination needs no conformance (`stay_run_bounded_count`).
- **P2-R2** (`SqpDriverRollback`, reviewed 2026-12-16): `rollback_armed_only_by_commit`,
  `rollback_some_started`, `rollback_retracts_first` (the funnel a rollback writes is `retract`
  of the major-start funnel, `SqpRetraction.retract` on the projection: R2 discharged on the
  model).
- **P2-S3** (`SqpDriverRollback`, reviewed 2026-12-16): `rej_reset_commit_resume`; `rollback_rej`
  (`rej := r.rej + 1`, not 0).
- **P2-hs** (`SqpDriverRollback`, reviewed 2026-12-16): `zero_commit_width_untouched` (a zero-step commit
  keeps the width and clears the judgement; `hx`, Z2, stays a hypothesis of `SqpZeroStep`).
- **Rule-5 witnesses** (`SqpDriverP2Model`, reviewed 2026-12-16; headline corrected in the P2 review fix
  round, `contracts/README.md` correction 28): every theorem named in these P2 rows is applied to
  a contract-level witness on the `SqpDriverModel` problem, except `isLeafRun_impossible` (a
  refutation; its hypothesis is unsatisfiable by design); helper lemmas are exercised only
  through the named theorems. The witnesses: the P1 run (P2-R, P2-B and its prefix forms, P2-S3,
  the commit's snapshot), extended by an h-type commit and a second resume (`p2_accept_between`:
  `accept_between_resumes_prefix`); a `ROLLBACK/MEASURE` from it (degenerate recorded
  `kf = false`); a standalone zero-step commit at `x = 1`; a Z0 at `x = 1` with the equality basis
  on, then the zero-step commit it leaves (`p2_z0_once`, `p2_stay_z0`: EQ-9, `z0_at_most_once`,
  the three stay bounds; the `eqb.suspect` reading is recorded); a second configuration with
  `Δinit = +∞`, `Δmax = 1/64`: X1 at `+∞`, a cold rung at the floor (the count form of the stay
  bound, the rung lemmas), an X2 refused at the floor (`p2_reject`; DEGENERATE in its QP answer:
  `p = -1/64` where the linearised row needs `p = 1`, correction 29), and from `x = 1` an X1 at
  `+∞` then a `FLOOR_EXIT_REJECT` (the SE-1 route to the floor exit; DEGENERATE in its QP
  readings: the linearised row forces `p = 0` at `x = 1`, `pred = 0` is recorded); a third
  configuration with `Δinit = +∞`, `Δmax = 1`, `Δmin = ¾`: X1 at `+∞`, then an X2 at the floor
  with the linearised step `p = 1` whose restoration EXITS (the sub-solve stops at `iterLimit`)
  (`p2_se1`, the non-degenerate SE-1 request; `p2_entries_exited`: `entries_counts_admissions`;
  `p2_reject_nondeg`; `p2_radius_parts`); `cont_run_length_le` on two runs. The header lists
  what is not exercised: a shrink rung, `LADDER_RUNG`, longer stay runs (the first halving
  already lands at the floor), a stay run mixing Z0 with X1 / F2 / E1, a Z0 reached from `Init`,
  the sharp cases of `cont_run_length_le` and `stay_run_bounded_sharp`, a non-degenerate
  `FLOOR_EXIT_REJECT`, the `/SUBPROBLEM` rollback.
- **P2 review fix round (2026-12-16; reviewed 2026-12-16; corrections 27-29).** Finding 1: Z0 in the stay
  set, EQ-9 and `z0_at_most_once`, the two stay bounds restated (`cmSig`'s equality basis is now
  `Bool`, a witness-only change in `SqpDriverModel`). Finding 2: the witness headline corrected
  and the two unexercised theorems witnessed. Finding 6: the SE-1 request witness made
  non-degenerate. Audit: `globalization-axioms.txt` grows 646 → 697 entries (51 appended, none
  retired), axioms `propext`/`Classical.choice`/`Quot.sound` only, no `sorry`.
**2026-12-16 (append, reviewed 2026-12-17 — filter line-search termination, absolute units, first-trial
SOC; statements approved 2026-12-16 with decisions (a)–(g) and the SOC-vocabulary decision,
proved).** Statements, decisions, the WB05 check and the corrections:
`notes/ipm-ls-termination-statements.md`. Contract sheet: `contracts/ipm-ls-termination-targets.md`.
Kind (B): theorems about an ABSTRACT line-search rule (WB06 A-5.1–A-5.10, A-9; rungs `αtop x·r^j`
in absolute `α`); **no hven code is cited or claimed** [corrected in repair round 2,
2026-12-17: since the repair rounds single code facts are cited, pinned to `a0a8f9b14` /
`f17626a06`]. Exact reals (rule 7).
- **`IpmLineSearchTermination`.** Reviewed 2026-12-17. `LSOut` (the terminating traces: `first`, `soc p`,
  `rung j`, `restore j`; the restore rung is strictly below `α_min` and not evaluated), `AccPt`,
  `SocRule`, `SocReached` (the MAIN SOC rule: no A-5.7 filter clause — as stated on 2026-12-16, the
  loop continues after any rejection of a corrected point while `p < p_max` and the `κ_soc`
  decrease holds) and the stricter `SocReachedA57`. `lsOut_unique` (at most one trace);
  `ls_terminates_alphaMin` (**UNCONDITIONAL**: `α_min > 0` ⟹ termination within
  `1 + p_max + ⌊log_r(α_min/αtop)⌋₊` trials, attained); **conditional schemas**
  `ls_terminates_window` (on the window `hwin`), `ls_terminates_min`, `window_at_feasible` (on
  IL7-type rows and a filter margin); the floored corollary `ls_terminates_floored`,
  `ls_terminates_flooredRule` (a positive `α_min` floor: no window needed, bound
  `1 + p_max + Jmin(floor)`), the hard cap on LADDER RUNGS `LSOutCap` (the first trial included,
  SOC points uncounted, the `α_min` test before the cap test; corrected 2026-12-16,
  replacing the earlier cap on all trials), `ls_capped_terminates`, `ls_capped_floored` (rungs
  `≤ min(1 + Jmin(floor), N)`, points `≤ p_max + min(1 + Jmin(floor), N)`), `ls_cap_dead`
  (`1 + Jmin(floor) ≤ N` ⟹ the cap never fires), `ls_cap_dead_default` (`r = 1/2`, `αtop ≤ 1`,
  floor `10⁻¹²`: `Jmin ≤ 39`, cap `100` dead); bridges to the reviewed `Commit`:
  `lsOut_restore_hrej`, `lsOut_ladder_commit` (non-SOC, non-restore outcomes only; SOC accepts
  are `CommitS` commits, `SocCommit.lsOut_commitS` in `IpmV021Soc`), `lsOut_restore_theta_pos` / `_theta_pos23` (UN-FLOORED W&B05 (18)
  / WB06 (23) only); `soc_one_trial_htype_A57` (A-5.7 rule only). RULE-LEVEL countermodels:
  `ls_no_outcome_without_window` (`hwin` cannot be dropped), `soc_two_trials_htype_main` (the
  main SOC rule admits a second h-type correction), and **`floored_restore_at_feasible`: on smooth
  data at a feasible point, at the WB06 default constants, the FLOORED rule requests restoration —
  a floored restoration request does not imply infeasibility** (so `lsOut_restore_theta_pos` is
  false for the floored rule).
- **Consistency models (rule 5) `IpmLineSearchConsistency`.** Reviewed 2026-12-17, RULE-LEVEL.
  `ls_bound_attained` (the draft's witness, `7 = 1 + 2 + 4`), `ls_window_attained`
  (`8 = 1 + 4 + Jwin`), `ls_floored_attained` (`7 = 1 + 4 + Jmin(floor) = 1 + 4 + min(Jmin, Jwin)`;
  `3 = 1 + Jmin(floor)` rungs; the rung cap `2` fires after `min(3, 2)` rungs, the cap `3` is
  dead), `ls_consistent_fires`. Not exercised: first-trial, SOC and
  h-type accepts; filter rejections (all filters `∅`); SOC aborts; `p_max = 0`; the A-5.7 rule;
  window with restore; `θ > 0` with a window; (23); a cap on an empty `LSOut`; `r ≠ 1/2`.
- Audit: 530 → 592 entries in `globalization-axioms.txt`, the 530 earlier entries byte-identical
  (rung-cap correction: 592 → 599, the 592 byte-identical);
  `axioms.txt` and `qp-kernel-axioms.txt` unchanged; standard axioms only, no `sorryAx`.

**2026-12-16 (append, reviewed 2026-12-17 — SOC accepts in the v0.2.1 commit rule; statements approved by
2026-12-16, R1–R8 with changes and conditions, proved).** Statements, decisions, proofs, the filter-reset
verdict: `notes/ipm-v021-soc-statements.md`. Contract rows: `contracts/ipm-v021-targets.md` (c).
Kind (B): theorems about an ABSTRACT commit rule; **no hven code is cited or claimed** [corrected in
repair round 2: single code facts are now cited, pinned to commits]. Exact reals
(rule 7): the A-5.5 gate, the `κ_soc` test, the filter test on the corrected point and (19)/(20) at
`α_{k,0}` are exact here and toleranced in the code.
- **`IpmV021Soc`.** Reviewed 2026-12-17. `CommitS` beside the reviewed `Commit` (its four constructors
  verbatim, plus `socF`/`socH`: SOC accepts at the first trial, gated by the MAIN `SocReached`,
  classified once at `α_{k,0}` — A-7 read there, hven's behaviour as stated on 2026-12-16), `LRunS`.
  `commit_toS`, `commitS_pmax_zero` (`p_max = 0` ⟹ the reviewed rule), `commitS_none_cases`,
  `commitS_none_ref_or_socF` (replaces `commit_none_ref`; `socH` is `RefStep.restore` under IL4),
  `lsOut_commitS` (bridge from the line-search module), the proof device `tagD`/`tagSeq` with
  `commitS_none_tag` (the only public statement about tagged data; tag lemmas `private`);
  `v021S_T1`, `v021S_T1_mono`, **conditional schemas** `v021S_no_cycle`, `v021S_theta_tendsto`
  (`hfin` unchanged: SOC accepts are `none`), and `v021S_theorem2` (WB05 Theorem 2 end to end at
  `αtop ≡ 1`, stated on the original run, IL6/IL6R by construction, no new hypothesis; a
  conditional schema as `wb_theorem2`). RULE-LEVEL: `commit_none_ref_fails_soc` (an f-type SOC
  accept is no reference step of the same data), `a7_literal_breaks_T1` (the literal A-7 reading
  breaks T1 (i)).
- **Consistency witness (rule 5), in `IpmV021Soc`.** Reviewed 2026-12-17, RULE-LEVEL. `soc_consistent`,
  `soc_consistent_active`, `soc_consistent_fires`: an h-type SOC accept, then an f-type SOC accept
  with (19) and Armijo active, then first-rung h-type ladder commits; both schemas fire. Not
  exercised: `p_max ≥ 2` and the `κ_soc` test, `αtop < 1`, backtracking, exceptions with SOC,
  `θ = 0`, α-dependent trials, `v021S_theorem2`.
- **Filter reset:** does NOT fit the existing exception mechanism (no `Exc` label; the clear
  precedes the h-type augmentation, so the fused transition is not `ShapeOK`); not extended
  (statements note). `hfin` stays a hypothesis because the clear is not a `CommitS` transition at
  all — not because of the cap: the outer clear count is stashed at a feasibility entry and
  restored at the return (`ipm_solver_globalization.cpp:2780`, `:2831` @ `a0a8f9b14`), so nested
  restoration does not re-arm the outer budget (corrected in the repair round 2026-12-17, review
  finding F6).
- Audit: 599 → 628 entries in `globalization-axioms.txt`, the 599 earlier entries byte-identical;
  `axioms.txt` and `qp-kernel-axioms.txt` unchanged; standard axioms only, no `sorryAx`.

**2026-12-17 (append, reviewed 2026-12-17 — repair round for the line-search termination and SOC-accept
batches, review of `09e676d70`).** Statements first: `notes/ipm-ls-termination-statements.md` and
`notes/ipm-v021-soc-statements.md`, sections "Repair round 2026-12-17"; code pin `a0a8f9b14`.
- **F1/F2 (θ_min gate), `IpmV021Gate`.** `gateOpen`, `FilterParams.gswitching` (WB06 A-5.4
  Case I: `θ(x_k) ≤ θ_min` and (19)), `FilterParams.gstrategy`; the ungated W&B05 rule is the
  special case (`gstrategy_none`, `gated_none`). Gated relations = the existing relations on the
  proof-device data `LSData.gated (some θmin)`; reading lemmas `gated_switching_iff`,
  `acceptable_gated_iff`, `accPt_gated_iff`, `commitSG_none_cases` [removed in repair round 2] show every test is WB06's gated
  test on the original data. **[Corrected in repair round 2 (review finding B1): true of the
  ACCEPTANCE tests only. The commit relations on gated data augment the filter on every Case-II
  accept; WB06 A-7 and Ipopt augment only when (19) without the gate or (20) fails at the accepted
  step. So the gated `Commit`/`CommitS` were NOT WB06's rule, nor any hven code path [Updated 2026-12-17, stricter-update option: the stricter update, augment on every Case-II accept, is again a code path, as an option: `ipm.filter_augment_above_theta_min` (experimental key 27, off by default; the stricter update), with `ipm.line_search_alpha_min` on (anchors at `b9d121bbd` in the entry "The stricter filter update as an option" below). Its relation is `IpmV021Gated.CommitGated` (`CommitA7`'s acceptance with N1/N3, `α_min` rule, second-order correction and restoration), not these removed relations; A-7 stays the default.]; the
  statements about them (`commitSG_none_cases`, `v021SG_*`, `v021G_theorem2`) were removed. See
  the repair-round-2 entry.]** Proved for the gated rule (hypotheses on the original data):
  `ls_terminates_alphaMin_gated`, `ls_capped_floored_gated`, `lsOut_restore_theta_pos23_gated`,
  `window_at_feasible_gated`, and (all[removed in repair round 2]) `v021SG_T1`, `v021SG_no_cycle` (`0 ≤ θ_min`),
  `v021SG_theta_tendsto`, `v021SG_theorem2` and `v021G_theorem2` (`0 < θ_min`; otherwise exactly
  the hypotheses of `v021S_theorem2`). No theorem failed with the gate. Reviewed ungated
  statements unchanged. **[Corrected in repair round 2: F3 below changed `SocRule` (`ev`),
  `SocReached`/`SocReachedA57` (evaluability clauses), `LSOut.soc`/`rung`/`restore` (an
  evaluable accepted corrected point) and `CommitS.socF`/`socH` (`hev`), all unreviewed
  statements; the reviewed `Commit` and `v021_*` were unchanged.]**
- **F3 (evaluation errors).** `SocRule.ev`; `SocReached`/`SocReachedA57` need the first trial and
  every earlier corrected point evaluable; `LSOut.soc` and `CommitS.socF/socH` need the accepted
  corrected point evaluable; `lsOut_soc_evaluable`, `no_soc_after_eval_error`,
  `commitS_eval_error`. Code: an un-evaluable corrected point is rejected and ends the loop.
- **F5:** `Jmin_eq_zero_of_le`, `capIdx_zero`; the consistency inventory lists `α_min ≥ αtop`,
  `N = 0/1` and the generic declarations not applied. **F6:** the filter-reset line above.
  **F4:** report only (corrected comment sentence in the statements note).
- **Witnesses (rule 5), `IpmV021GateConsistency` [deleted in repair round 2; successor
  `IpmV021A7Consistency`], RULE-LEVEL:** `ga` (a run above θ_min that the
  ungated rule rejects), `gc` (a run crossing θ_min), both firing the gated schemas; the review's
  F1/F2 trace formalized (`review_soc_counterexample`). Not exercised: backtracking, a gated SOC
  accept, `θ = 0`, exceptions, `v021SG_theorem2` [removed in repair round 2] (no formal `CritData` witness).
- Audit: 850 → 882 entries in `globalization-axioms.txt` (32 appended), the 850 earlier entries
  byte-identical; `axioms.txt` and `qp-kernel-axioms.txt` unchanged; standard axioms only, no
  `sorry`, no `native_decide`.

**2026-12-17 (append, reviewed 2026-12-17 — repair round 2: WB06 A-7 conformed, N1, N3; review of the
repair round).** Statements: `notes/ipm-ls-termination-statements.md`, section "Repair round 2";
contract rows: `contracts/ipm-v021-targets.md` (d), `contracts/ipm-ls-termination-targets.md`
(repair round 2). Code pin `f17626a06`.
- **B1, `IpmV021A7`.** The conformed rule `CommitA7`: acceptance as WB06 A-5.4/A-5.8 with the gate
  and evaluability (`AccG`, `AccPtG`, `SocReachedG`); the filter update by A-7's own test
  `A7Keep` (ungated (19) and (20) at the accepted step; for an SOC accept at `α_{k,0}` with the
  original slope and the corrected point's measures). Reading lemmas for every constructor
  (`accPtG_keep_cases`, `accPtG_aug_cases`, `ladderKeep_closed_gate` — the new case —,
  `accG_of_open_ftype`, `accG_of_htype`, `accG_closed_iff`). Proved: `lsOut_commitA7`,
  `v021A_ls_terminates`; `v021A_T1`, `v021A_T1_mono` (no new hypothesis); `v021A_no_cycle`,
  `v021A_theta_tendsto` (`0 ≤ θ_min`); `v021A_theorem2` (`0 < θ_min` and one NEW hypothesis,
  `hcoh`: at an open gate every ungated-acceptable trial in `(0, 1]` is evaluable; reason in its
  docstring). Supporting: `SocCommit.PtStep`, `ptRun_no_cycle`, `ptRun_theta_tendsto`,
  `v021S_liminf_of`; `FilterCriticality.*_of` (the reviewed `wb_fTail_false`,
  `wb_fTail_crit_tendsto`, `wb_nonopt_eventually_fstep`, `wb_theorem2` keep their statements; their
  proofs now go through the `_of` forms, which take the run facts instead of `FilterInit`).
- **Removed** [Updated 2026-12-17, stricter-update option: the stricter update, augment on every Case-II accept, is again a code path, as an option: `ipm.filter_augment_above_theta_min` (experimental key 27, off by default; the stricter update), with `ipm.line_search_alpha_min` on (anchors at `b9d121bbd` in the entry "The stricter filter update as an option" below). Its relation is `IpmV021Gated.CommitGated` (`CommitA7`'s acceptance with N1/N3, `α_min` rule, second-order correction and restoration), not these removed relations; A-7 stays the default.] (they matched neither WB06 A-7 nor the on-key code; with `ipm.line_search_alpha_min`
  off the untested rung is committed only with restoration off, `switching_acceptance.h:104-108`
  @ `f17626a06`, otherwise recovery takes the exhausted ladder; the off-key filter update IS "every
  h-type accept augments", so what differs off the key is the second-order correction, run after
  the whole ladder with its own backtrack on the corrected direction, and the exhausted-ladder
  outcomes):
  `commitSG_none_cases`, `v021SG_T1`, `v021SG_no_cycle`, `v021SG_theta_tendsto`,
  `v021SG_theorem2`, `v021G_theorem2`, `gated_linear`, `gated_slope_abs`, `gated_L4`,
  `critGated_toLS`, and `IpmV021GateConsistency` (all its declarations). `IpmV021Gate` keeps the
  gate, the reading lemmas and the gated line-search termination results.
- **N1.** `LSTerm.AccE` (evaluable AND acceptable); every acceptance in `LSOut` reads it. Changed
  statements: `ls_exists_of_event`, `ls_terminates_window`, `ls_terminates_min`,
  `lsOut_restore_hrej`; `lsOut_ladder_commit` and `SocCommit.lsOut_commitS` gain `hcoh`.
- **N3.** `socθold` at `p = 1` is the first trial's θ (the code's and Ipopt's reference; WB06 A-5.5
  prints `θ(x_k)`); `soc_one_trial_htype_A57`'s `κ_soc` hypothesis restated accordingly.
- **Docs.** The sentences calling the gated `Commit`/`CommitS` WB06's rule, the "reviewed ungated
  statements unchanged" claim and the "no hven code is cited" claims are corrected in place
  (marked); stale UNREVIEWED tags of the P2 sign-off scope replaced; the statements note's lemma
  names corrected.
- **Witnesses (rule 5), `IpmV021A7Consistency`, RULE-LEVEL:** `gc` (gate closed with the filter
  unchanged, then gate-open f-type; T1, no cycle, `θ → 0` fire), `ga` (gate closed, augmented;
  T1, no cycle fire), `ho` (gate open, h-type), `so` (an accepted SOC, kept; the gated
  `LSOut.soc`), `review_soc_counterexample` for `CommitA7`. Not exercised: backtracking,
  restoration, exceptions, `θ = 0`, an SOC accept at a closed gate, `socAug` (an augmenting
  second-order-correction accept), `v021A_theorem2` (no formal `CritData` witness).
- Audit: 882 → 935 entries in `globalization-axioms.txt`: 17 removed (the declarations above),
  70 appended, the 865 kept entries byte-identical; `axioms.txt` and `qp-kernel-axioms.txt`
  unchanged; axioms `propext`/`Classical.choice`/`Quot.sound` only (12 entries use none), no
  `sorry`, no `native_decide`, no `axiom`; full `lake build` rc 0.

**2026-12-17 (review record — line-search termination, SOC accepts, the θ_min gate, the conformed
A-7 rule).** The modules `IpmLineSearchTermination`, `IpmLineSearchConsistency`, `IpmV021Gate`,
`IpmV021Soc` (with its consistency witnesses), `IpmV021A7`, `IpmV021A7Consistency`, and the new
`FilterCriticality` `_of` lemmas, together with their statements notes and contract sheets, are
REVIEWED 2026-12-17: independent review of the interior-point line-search work as it stands after
repair round 2, signed off, no blocking finding. Six wording points were fixed in the same commit
as this record, and no statement, definition or proof changed: (N1) `CommitA7.restore` needs every
rung at or above `α_min` rejected, while the code's ladder can also stop at its trial bound
`kLineSearchMaxTrials = 100` before `α_min` and go to restoration (a backtrack divisor near 1);
no constructor covers that commit, and the termination theorem, which excludes restoration, is
unaffected; (N2) the stated reason for removing the former gated commit relations is made exact
(with the key off, the untested rung is committed only with restoration off, otherwise recovery
takes the exhausted ladder; the off-key filter update is "every h-type accept augments"; the
mismatch is the off-key second-order correction and the exhausted-ladder outcomes); (N3) `hcoh`
in the line-search contract sheet is marked not assertable, as the A-7 sheet says; (N4) the
`socAug` case is listed as unexercised by the A-7 witnesses; (N5) citations of removed theorems in
the statements notes and this README are marked "[removed in repair round 2]"; (N6) the header of
`IpmV021A7` lists `0 < θ_min` beside `hcoh` as the hypotheses of `v021A_theorem2` beyond
`v021S_theorem2`. Reviewed means the statements and prose are faithful as scoped, nothing more;
the per-entry and per-file "UNREVIEWED" tags of these modules and entries are replaced by
"reviewed 2026-12-17". Audit unchanged by this record (935 entries).

**2026-12-17 (append, REVIEWED 2026-12-17 — the stricter filter update as an option; see the review record below).** Statements:
`notes/ipm-ls-termination-statements.md`, section "The stricter filter update as an option";
contract rows: `contracts/ipm-v021-targets.md` (e). The option is
`ipm.filter_augment_above_theta_min` (experimental key 27, off by default; the stricter update),
on the code path with `ipm.line_search_alpha_min` on; A-7 stays the default.
Code anchors at `b9d121bbd` (each read against the Lean definition; none disagrees):
`src/ipm/ipm_solver.cpp:1269-1278` (only under `ipm.line_search_alpha_min`, `set_published_filter_augmentation(!filter_augment_above_theta_min)`: key off is `A7Keep`, key on is `CaseIKeep`);
`src/ipm/ipm_options.cpp:373-380` (the key is refused when `ipm.line_search_alpha_min` is off, so `CommitGated` is always on the `CommitA7` acceptance path);
`src/ipm/ipm_solver_globalization.cpp:2304-2312` (an accept by the gated switching condition and Armijo keeps the filter, whatever the key: `CaseIKeep`);
`:2321-2341` (every other accept is H-type; its verdict is flag AND ungated (19) AND (20), so with the key on it is false and the filter is augmented: `commitGated_closed_aug`; with the key off it is the published test);
`:2707-2711` (augment iff `h_type` and not the verdict: the keep/augment split);
`:1795-1803` (an accepted second-order correction is judged by the same acceptance with the original step and slope: `socKeep`/`socAug`);
`switching_acceptance.h:162-163` and `:242-247`, `filter_acceptance.h:116-122`, `experimental_registry.h:385` (setter, verdict, rule statement, key 27).
- **`IpmV021Gated`.** `CaseIKeep` (keep iff the accepted step is a Case-I step: `θ(x_k) ≤ θ_min`,
  (19), (20)); `KeepBetween` (`CaseIKeep ⊆ K ⊆ A7Keep`); `CommitK K`, the commit relation of
  `CommitA7` with the keep-predicate as a parameter; `CommitGated := CommitK CaseIKeep`,
  `LRunGated`; `commitA7_iff_commitK` (`CommitA7` is `CommitK A7Keep`). Every result is proved
  once for every `K` between the rules (`v021K_*`) and instantiated for the stricter rule
  (`v021G_*`): the bridge (`lsOut_commitGated`, `v021G_ls_terminates`), T1 (`v021G_T1`,
  `v021G_T1_mono`), no cycling (`v021G_no_cycle`, `0 ≤ θ_min`), `θ → 0`
  (`v021G_theta_tendsto`, `0 ≤ θ_min`), WB05 Theorem 2 (`v021G_theorem2`, `0 < θ_min`, `hcoh`).
  Exactly the hypotheses of the `v021A_*` counterparts; each hypothesis is used by the proof, and no claim is made that a weaker set would not suffice. Instances of the published rule's four theorems, `v021K_T1_A7`, `v021K_no_cycle_A7`, `v021K_theta_tendsto_A7`, `v021K_theorem2_A7`, carry exactly the `v021A_*` statements and are obtained from the generic theorems at `A7Keep` through `commitA7_iff_commitK` (instance, added after the review). Where the rules differ
  (`commitGated_closed_aug`) and agree (`commitK_open_commitA7`, `commitA7_open_commitK`).
  `CommitA7` and its reviewed theorems are unchanged (statements and proofs).
- **Witnesses (rule 5), `IpmV021GatedConsistency`, RULE-LEVEL:** `gc_rules_differ`,
  `gc_rules_agree`, `so_commitGated`, `so_lsOut_commitGated`, `gcG_run`, `gcG_fires`. Not
  exercised: backtracking, `θ = 0`, exceptions, restoration, an SOC accept at a closed gate,
  `socAug`, `v021G_theorem2` (no `CritData` witness).
- **Docs.** The sentences saying the stricter update matches no code path (`IpmV021A7`,
  `IpmV021Gate` module docstrings; this README's two repair-round entries; the statements note;
  the line-search contract sheet's struck row) carry a bracketed update.
- Audit: 935 → 980 entries in `globalization-axioms.txt` (45 appended), the 935 earlier entries
  byte-identical; `axioms.txt` and `qp-kernel-axioms.txt` unchanged; axioms
  `propext`/`Classical.choice`/`Quot.sound` only, no `sorry`, no `native_decide`, no `axiom`;
  full `lake build` rc 0.

**2026-12-17 (review record — the stricter filter update as an option).** The modules
`IpmV021Gated` and `IpmV021GatedConsistency`, with their statements-note section and contract
rows (`contracts/ipm-v021-targets.md` (e)), are REVIEWED 2026-12-17: independent review, signed
off, no blocking finding. Four wording points were fixed in the commit carrying this record, and
no existing statement, definition or proof changed: (W1) the module docstring's claim that the
generic theorems re-derive the published rule's theorems is now backed by instances,
`v021K_T1_A7`, `v021K_no_cycle_A7`, `v021K_theta_tendsto_A7`, `v021K_theorem2_A7` (with the helper
`lrunA7_lrunK`), whose statements are exactly those of `v021A_T1`, `v021A_no_cycle`,
`v021A_theta_tendsto`, `v021A_theorem2` and whose proofs are the generic `v021K_*` at `A7Keep`
through `commitA7_iff_commitK`; they are instances of reviewed statements, added after the
review; (W2) "none needs fewer" is replaced by "each hypothesis is used by the proof; no claim is
made that a weaker set would not suffice"; (W3) the statements note's heading "Places waiting for
the option's name" is renamed "Places that name the option"; (W4) the per-entry and per-file
"UNREVIEWED" tags are replaced by the reviewed form. Reviewed means the statements and prose are
faithful as scoped, nothing more. Audit: `globalization-axioms.txt` 980 → 985 entries (the five
new theorems appended, the 980 earlier entries byte-identical); `axioms.txt` and
`qp-kernel-axioms.txt` unchanged.

**2026-12-17/18 — SQP driver model, P3-P5 (`SqpDriverBox`, `SqpDriverBoxModel`,
`SqpDriverDepth1`, `SqpDriverDepth1Model`, `SqpDriverSr2`, `SqpDriverSr2Model`, `SqpDriverP5`,
`SqpDriverP5Count`, `SqpDriverP5Zero`, `SqpDriverP5Inf`, `SqpDriverZeroTolWitness`,
`SqpDriverP5Witness2D`, `SqpDriverP5Witness2DApply`).** README entry REVIEWED 2026-12-18 (the
final review of the P3-P5 package, riders applied: `notes/sqp-driver-p3p5-statements.md` §3.13,
"Final review"); the status of each module, from its header, is given in its item below. Statements:
`notes/sqp-driver-p3p5-statements.md` (§1 P3, §2 P4, §3 P5). Contract rows: `contracts/box.md`
(BX-1..BX-5), RS-19..RS-22 (`restoration-subsolve.md`), EV-4 and EV-8 opened
(`model-evaluation.md`), QP-3, EL-5, SOC-6 and SO-3 re-pinned, and the items P3-SUB, BOX-COMMIT,
P4-* and P5-* of `contracts/LINUX-WORKLIST.md`. Code pin `907091f84` (the v0.2.1 release
candidate; its SQP and QP code is byte-identical to `69dd2182c`). **Re-pin note (2026-12-18): the
bounds re-pin to `af040ad00`** (`notes/sqp-bounds-repin-statements.md`): Part A (the funnel floor at
the restoration resume) and Part B (the exact box: every trial formed on the box) are PROVED in
these modules at that pin; Part C is held. Where an item below names a theorem the re-pin retired,
renamed or restated, the note's §A, §B and Appendix E.B give its current form: in particular
`resumeStep_reductionArm` is deleted (its floored form is `resumeStep_reductionArmF`), `hmem` is
derived along the run for `a ≥ 1` (`member_of_commit_or_resume`), and `hq : QP_14 O` is dropped
from every statement that threaded it. The P1/P2 model these modules
extend is pinned at `ef0cc6796`; at shipped defaults its transitions are the v0.2.1 driver's
(notes §0). Every item is a statement about the MODEL, and every run-level theorem is a
CONDITIONAL SCHEMA on its named hypotheses (PROCESS rule 3): none is "proved for the solver".
Scope, for all thirteen modules:
- both experimental radius keys off (`sqp.trust_region_shrink_to_step`,
  `sqp.trust_region_reset`); the model transcribes them off;
- `advanced.elastic_rung_engine = kWalk`, the default (scoped 2026-12-18): EL-5's engine reading
  is the walk's certificate; under the experimental `kTier` a rung is `kOptimal` on
  `ipqp_exit_is_a_usable_step` with no box certificate, and no statement here covers a run with
  `kTier` (the restoration sub-driver forces `kWalk`);
- the caller step limit off (`caller_step_limit ≤ 0`) wherever `HonestRL` is read (P5'c and its
  users);
- the IDEALIZATION `UMajorRef` for every infinite-run theorem: each major may carry its own
  iteration budget, and no shipped solve is an infinite run;
- the tolerance-zero algorithm (`qpFeasTol = optTol = feasTol = 0`) is a mathematical
  idealization, not a configuration the solver accepts (the option validation is `r_gt(0.0)` for
  all four tolerances). The P5'd statements read no tolerance; at a positive `qpFeasTol` a run in
  `Regime5` with `HonestRL` on its tail (and, since the bounds re-pin, the interim [Hyp]
  `PlainProj` on its tail's plain commits, which Part C replaces by QP-17) does not converge
  (`regime5_not_converge`), so their convergent reading is the tolerance-zero one;
- normal returns only; `FunnelStrategy` only; production build only.
Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), NaN fails every comparison
(FP-15); P3 adds the engine tolerance `εQP` (a tolerance of the code, carried by the model) and
FP-6 (`fl(x + v)` may sit ulps beyond the ℝ model, not bounded by it); P4 and P5 add `measV`
reading `Rd.toR`, exact ℝ halving (FP-1), the trial-family reading of the radius and `σA = η`
(H1).
- **P3a, ε-box invariance** (`SqpDriverBox`; PROVED 2026-12-17, REVIEWED 2026-12-17, with the
  two review fix rounds of 2026-12-17, notes §1.12). `BoxSig` (the variable box and the step box),
  `BoxInv` (the iterate and both snapshots in the ε-box), the engine tolerance
  `epsQP = max(10·qpFeasTol, 0.1·sqpFeasTol)` (`1e-7` at the defaults, `epsQP_default`). One
  theorem per commit site: `accept_inBox` (within `εQP·S` after A1-A6), `failureStep_inBoxTol`
  (`feasTol` after F1; renamed `failureStep_inBox_exact` at the bounds re-pin, 2026-12-18, where
  it states the exact box), `rollback_inBox`, `resume_inBox`. The invariant over the 26 constructors:
  `box_step`, `box_term`, `box_reach`, `box_reach_boxTol`, `box_run_prefix`, at the run tolerance
  `runTol cfg εQP S = max(boxTol cfg, εQP·S)`; `hFull_le_reach`. At `907091f84` the exact box
  held only under `EngineExactBox` (`accept_inBox_exact`, `box_reach_exact`). **Current state
  (bounds re-pin, Part B, PROVED 2026-12-18, pin `af040ad00`):** every commit is a clamp (BX-6),
  so `accept_inBox_exact`, `failureStep_inBox_exact` and `box_reach_exact` state the exact box
  without `EngineExactBox` (`box_reach_exact` along every run from an in-box start); the
  ε-statements above are kept as the 0.2.1 statements (`box_reach_boxTol` and `hFull_le_reach`
  relabelled SUPERSEDED). Named hypotheses: `QpBox` (QP-3,
  EL-5, SOC-6 relative at `εQP`, QP-15 [R]), `StepScale` (the scale bound `S`; not assertable as a
  universal, read by the QP-3 TRACE), RS-19 (discharged by P3b), `BoxConform` (BX-1..BX-5, [R]),
  `ClampSpec` (BX-3, [R]); QP-3 on the SSN tier's own answer is [I], at `max(εQP, fb_tol)`. All
  three `qp_mode` values and both `hessian_mode` values are in scope, at
  `elastic_rung_engine = kWalk` (scope above). FINDING (at `907091f84`; resolved at `af040ad00`,
  where every trial is projected onto the box, BX-6): the driver commits
  `x + v` without projecting onto the box, and an optimal step may sit off the step box by
  `εQP·max(1, |bound|, ‖x_QP‖∞)`; the exact box at a commit is not a code fact (trace
  BOX-COMMIT; a code clamp is registered for a later release).
- **P3a witnesses** (`SqpDriverBoxModel`; PROVED 2026-12-17, REVIEWED 2026-12-17). `bxSig`, the
  box `[0, 1]` with the componentwise clamp: the five-major P2 run in the box at the positive run
  tolerance `εQP = 10⁻⁴`, a rollback and a terminal major; every P3a theorem above is applied.
  `exact_box_refuted_at_F1`: the exact box fails after a failure-step commit even with exact
  engines (RULE-LEVEL, not reproduced on an engine; DEGENERATE in its QP reading). At the bounds
  re-pin (2026-12-18) it is DELETED, its conclusion false of the re-pinned model, and restated as
  the historical `exact_box_refuted_at_F1_v021` (a refutation of the 0.2.1 failure-step rule,
  RULE-LEVEL); the F1 witness is rebuilt on a partially clamped step and lands in the box
  exactly (`f1_inBox_exact_witness`). Not exercised
  (header list): the warm full-step mode, a B2 move, E3 and SOC commits, a step off the step box
  within `εQP`, a magnitude `m > ‖v‖∞`, `kLbfgsDamped`, `kSsn`/`kIpqp`, the slack reset, an
  infinite bound.
- **P3b, the depth-1 recursion** (`SqpDriverDepth1`; PROVED 2026-12-17, REVIEWED 2026-12-17).
  `Sub := Major(role = sub)`. `subRunCfg_fields`; depth 1 by construction (`sub_no_resume`: a
  sub-driver never resumes; `sub_box_reach`: its invariant needs no RS-19); `returned_inBox`
  (RS-21 [R], the `finish(` census completed 2026-12-17); `subChain_inBox`;
  `rs19_of_subRefines` (RS-19 from `WrapBox`, SO-3 in ε-form and `SubRefines`);
  `box_reach_depth1`, and `box_reach_depth1_head` with `WrapBox` discharged by `wrapBox_head` for
  the code's wrapper shape (RS-20 [R]). Named hypothesis that stays: `SubRefines`, [I], pending
  P3-SUB.
- **P3b witnesses** (`SqpDriverDepth1Model`; PROVED 2026-12-17, REVIEWED 2026-12-17). A wrapper
  with one slack, one NON-DEGENERATE sub-major, a sub-solve chain and an escape chain (DEGENERATE:
  the escape starts at an optimal point), and a parent run whose major 2 is a feasible resume;
  `SubRefines` holds by construction (`d_subRefines`). Not exercised: a regularized restart, the
  all-rows continuation, a scaled parent, a candidate start, a sub-run longer than one major.
- **P4 (SR-2)** (`SqpDriverSr2`; PROVED 2026-12-17, REVIEWED 2026-12-17; `sr2_unbounded` and
  `sr2_h_tendsto` COMPLETE since 2026-12-18, when the tolerance-zero witness applied them). P4a:
  `sr2_major`, `sr2_major_post` (outside the six exceptional classes `Exc`, a continuing major's
  projection is a reference step of the published funnel, a `ResumeStep` or a stay),
  `prelude_proj`, `hnn_step`, `resumeStep_reductionArmF` (re-pin 2026-12-18; it replaces the deleted
  `resumeStep_reductionArm`). P4b: `started_after_first`,
  `wd_restore_le_one` (at most one watchdog restore per solve), `wd_needs_arming`,
  `fs_disarm_absorbing`, `rollback_undo`. P4c: `sr2_prefix`, `erase_run`, `sr2_unbounded`,
  `sr2_h_tendsto` (`h → 0` along the erased budget-lifted run), `capped_outcome_eventual_gen`;
  from the review fix, `regimeU_regime`, `resumeStep_widens`, `sr2_tail_never_widens`,
  `sr2_tail_theorem1`, `sr2_last_resume`. Named hypotheses: `PK`, RS-22, `RefConform` (EV-4 and
  EV-8 opened), `HNN`; `RegimeU`, that is Rg-B2 and Rg-Z ([I], pending P4-RG-B2 and P4-RG-Z), Rg-FS
  ([Hyp], warm full-step regime only), and Rg-RA for the tail theorems ([I], pending P4-RG-RA; its
  transfer to the erased run is ARGUED, not composed). The converse `Regime ⇒ RegimeU` on a
  measured major is ARGUED. At positive tolerances no convergent run satisfies `RegimeU` (ARGUED;
  P5'c proves the related non-convergence forms). K2, about the clamped-resume candidate (not
  shipped), is not discharged.
- **P4 witnesses** (`SqpDriverSr2Model`; PROVED 2026-12-17, REVIEWED 2026-12-17). The oracle
  family `rfO` (`cmO` with RS-22). The five-major P2 run as conforming majors
  (`p4_sr2_major_run`, `p4_prefix_run`, `p4_stay`, `p4_rollback_undo`); `erase_run` on a toy
  sequence (`p4_erase`); a watchdog run whose restore count is exactly one (`p4_watchdog`,
  `wd_count_eq_one`, which attains `wd_restore_le_one`), and the cold corollary
  `p4_cold_no_revert`; an infinite DIVERGENT budget-lifted run (`p4_lifted`, `h_k = e^{-k}`,
  honest in exact arithmetic only). The DEGENERATE readings are named in the header.
- **P5'a, the finite-run extraction** (`SqpDriverP5`; PROVED 2026-12-18, REVIEWED 2026-12-18; its
  correction 4 of 2026-12-18 REVIEWED 2026-12-18 by check). `extract_prefix`: on one solve, from
  `K₀` in `Regime5`, the erased points (one per stretch of stays ended by a commit or a resume)
  form a finite classified run `CritPrefix` of the published funnel at every conforming trial
  map, with the start-radius floor (L5), the ungated first-accepted-rung ladder (L6), the
  carry-forward and the entry cap; a conforming map exists; each stretch end commits or resumes,
  and every other major of `[K₀, N)` is a stay. Per major: `p5_commit`, `p5_reject`, `p5_stay`;
  `p5_run_inv`; `stretch_split`. Named hypotheses: `PK`, QP-14, QP-15 ([R], enforced by code),
  RS-22, `RefConform`, `Regime5` with `JudgedFin` ([I], pending P5-RG5-CENSUS), `hKN`, and no
  watchdog revert from `K₀` on.
- **P5'b, finite-horizon counting** (`SqpDriverP5Count`; PROVED 2026-12-18, REVIEWED 2026-12-18;
  its first correction of 2026-12-18 REVIEWED 2026-12-18, its second REVIEWED 2026-12-18 by check).
  On any `CritPrefix`: `sq1_fStretch_count`, `hStretch_width`, `hStretch_count`,
  `sq1_combined_count` and its closed form `sq1_combined_bound` (the h-type commits are at most
  `H̄` with no floor on `h`; all commits at most `N(ε)`). On the driver: `regime5_fStretch_count`
  and the headline `regime5_combined_count`. Both export `proj (seq (ι M)) = proj (seq N)` and the
  stays and stretch ends, so their bounds are bounds on the run's commits in `[K₀, N)`: worst-case
  termination guarantees, not rate estimates. Named hypotheses: the L-rows L3, L7f and L7h (read
  only at the tried radii, so equivalent to the rows there: [Argued], the realizability step
  `vals_realize` PROVED; trace P5-LROWS), the gate `hsmall`, `hU` (L1⁺, [Hyp]), `hmem` (named at
  `907091f84`, where it failed after a feasibility-arm resume outside the funnel; at `af040ad00`
  the resume is floored and `regime5_combined_count` derives it for `a ≥ 1`, re-pin note above), and
  `extract_prefix`'s.
- **P5'c, the zero-step dichotomy** (`SqpDriverP5Zero`; PROVED 2026-12-18, REVIEWED 2026-12-18;
  caller step limit off). `zero_step_leaf` (D1, the three zero-step leaves), `finish_of_converged`
  (D2), `plain_commit_step_floor` with its core (D3: a plain commit moves by at least
  `min(Δmin, qpFeasTol)`), `sr2_zero_dichotomy` (D4). Non-convergence: `optS_x_eq`,
  `plain_commit_move`, `lifted_run_facts`, `zero_dichotomy_not_converge`, `regime5_plain_recur`
  and `regime5_not_converge` (a run in `Regime5` with `HonestRL` on its tail, and since the bounds
  re-pin the interim [Hyp] `PlainProj` on its tail's plain commits, does not converge at
  `0 < qpFeasTol < 1`). Named hypotheses: `HonestRL` and the zero-step leaves' terminal readings
  ([I], pending P4-ZS-READ), `RegimeNZ` or `Regime5`, and P4's. Observed by code reading, [I],
  registered as a solver item: after a zero step that fails the convergence test, the driver
  keeps committing in place until a limit leaf.
- **P5'd, the infinite extraction and the tail trichotomy** (`SqpDriverP5Inf`; PROVED 2026-12-18,
  REVIEWED 2026-12-18). Stated for the tolerance-zero algorithm. `prefix_core`;
  `extract_hvenCritRun` (the budget-lifted run in `Regime5` is an `HvenCritRun` for every
  conforming map, with L5, the ungated L6, `hcf` and the restore cap discharged); the tail past
  the last restore is a `CriticalityRun` (`HvenCritRun.tail`, `HvenCritRun.tail_seq`);
  `sq1_trichotomy_tail`. Named hypotheses: `UMajorRef`, `Regime5`, `PK`, QP-14, QP-15, RS-22,
  `RefConform`, EQ-9, `Δmax < ⊤`, `Δinit < ⊤`, and, for `sq1_trichotomy_tail`, the merged L-rows
  (read only at the tried radii; P5-LROWS).
- **The tolerance-zero 1-D witness** (`SqpDriverZeroTolWitness`; added 2026-12-18, REVIEWED
  2026-12-18 by check). One variable, one equality row, `f = x`, `c = x + x²`, `x₀ = 1/4`; the QP
  steps are the QP's own (exact arithmetic; the multiplier `zLam` is a definition, not a proved KKT
  row); every major an f-type commit; `x_k → 0`,
  LICQ at the limit, `λ* = -1`. Applies `sr2_unbounded` and `sr2_h_tendsto` on a GENUINE
  CONVERGENT run (`p4_zero_tol`), `extract_prefix` (`p5_zero_tol_prefix`,
  `p5_zero_tol_nonvacuous`) and the driver counts (`p5b_zero_tol`, `p5b_zero_tol_reach`). The
  criticality measure is identically zero: non-vacuity of the extraction only; the counts are
  VACUOUS here.
- **The two-variable content witness** (`SqpDriverP5Witness2D`, `SqpDriverP5Witness2DApply`;
  added 2026-12-18, REVIEWED 2026-12-18 by an independent review at `d10467ea2`, no blocking
  finding; riders text REVIEWED 2026-12-18). `f = x + y²/2 + y⁴/4`, `c = x + x²`, start
  `(1/4, 1)`; `χ = y + y³ > 0` and `χ → 0`, so the L-rows' premise `ε ≤ χ` is met. (A) At the
  shipped tolerances, a four-major prefix: `extract_prefix` (`d2Sh_extract`), the analysis counts
  (`p5_w2_shipped_combined`, `p5_w2_shipped_fStretch`) and the driver counts with `M = 3` read
  from their statements (`p5_w2_regime5_combined_reach`, `p5_w2_regime5_fStretch_reach`); the
  configuration's departures from shipped are listed with why each is inert. (B) At tolerance
  zero, the infinite run: `extract_hvenCritRun`, the tail, `sq1_trichotomy_tail`
  (`p5_w2_zero_tol`). The QP answers are ARGUED, not proved: an exact-fraction check
  confirmed them, and the oracle relation is the weakest the contract rows allow.
- **Unexercised by any P4-P5 witness:** a rejected rung (so `JudgedFin` and `p5_reject` only
  vacuously), the h-type arm on a convergent tail, a resume, stay or undo on the P5 runs, the
  equality basis ON and Z0 (the basis is recorded off; inert, since the one row is independent),
  the watchdog on a P5 run, inequality rows and bounds, scaling.
- **Assumptions that stay in this entry** (each named in the theorems that read it): `SubRefines`,
  Rg-B2, Rg-Z, Rg-RA, Rg-FS, `Regime5`, `JudgedFin`, `HonestRL`, the zero-step terminal readings,
  `StepScale`, `EngineExactBox` (only where named), QP-3 on the SSN tier's own answer, the L-rows'
  tried-radius equivalence, `hU`, `hmem`, `UMajorRef`; Q4 and QP-4 are used by nothing; K2 is not
  discharged by design. Disclosed gaps: FP-6, the off-box commit FINDING (of `907091f84`;
  resolved at `af040ad00`), `exact_box_refuted_at_F1` (rule level; at `af040ad00` the historical
  `exact_box_refuted_at_F1_v021`), the radius keys off, the caller step limit off, the
  tolerance-zero idealization.
- Audit: `globalization-axioms.txt` 985 → 1591 entries across P3-P5, the 985 earlier entries a
  byte-identical prefix; `axioms.txt` and `qp-kernel-axioms.txt` unchanged; axioms
  `propext`/`Classical.choice`/`Quot.sound` only, no `sorry`, no `native_decide`, no `axiom`.

**2026-12-21 (append, REVIEWED 2026-12-21; see the review record below) — the round-off slack of
the interior-point line search (`LsSlack`, `LsMixed`).** Kind (B): theorems about rules, not about
the code as shipped. Code read at `22b0d355d` (`armijo_holds`, `roundoff_le`,
`is_acceptable_to_current`).
- **`LsSlack`, one stretch of f-type steps.** With the slack `10 ε |φ|` at every step a strictly
  convex function of one variable gives an endless run of full steps between two points
  (`filter_slack_cycles`, `funnel_slack_cycles`, `no_cycle_needs_exact_test`; RULE-LEVEL,
  degenerate: `θ = 0`). A larger `η` (`larger_eta_cycles`), an augmentation at these steps
  (`augmenting_cycles`) or a limit on the promised decrease alone (`small_promise_cycles`) does not
  exclude it; all three are RULE-LEVEL, on the same example, two of them with a larger constant in
  the objective. The carried rule grants the slack once per stretch: what was
  used is a debt `e`, and a promise above `κ δ` gets no slack. A stretch then loses at most one
  slack in total (`carry_total`), and no step of it is refused if every step truly decreases `φ` by
  at least `c m` with `κ (c − η) ≥ 1`, every computed value has an error of at most `δ/2`, and the
  stretch begins without a debt (`carry_no_false_refusal`). Below the limit a full debt can refuse
  a good step at every length (`full_debt_refuses`, RULE-LEVEL).
- **The carried rule limits the loss, not the number of steps.** A step that leaves `φ` unchanged
  adds `η m` to the debt. From debt zero, with a constant slack `δ` and a constant promise
  `m ≤ κ δ`, `K` such steps are all accepted exactly when `K η m ≤ δ` (`carry_null_steps`). That
  holds for every `K ≤ 1/(η κ)`, which is `2e7` for `η = 1e-8` and `κ = 5`, and a smaller promise
  allows more. So such a repetition ends, but only after more steps than any practical iteration
  limit. This is arithmetic from the statement, not a measurement. Such a step is refused at once
  only if its promise is above `κ δ` (`carry_refuses_null`). The charged rule treats
  f-type steps in the same way.
- **`LsMixed`, f-type steps, h-type steps and restorations.** In the charged rule the filter entry
  and (18b) read `φ − e`, and the overrun of (18b), at most one slack, is the new debt. Every
  accepted step is then a step of the exact method for `φ − e` (`charged_isRun`), and `(θ, φ − e)`
  is never in the filter (`charged_T1`). `θ → 0` if the slopes are bounded and `φ` is bounded below,
  for the slack `10 ε |φ|` (`charged_theta_tendsto_rel`, in `LsMixedMore`; a general slack has to be
  bounded on the run, `charged_theta_tendsto`). With an uncharged filter `θ → 0` fails, whatever
  remains of the debt after an augmentation (`uncharged_theta_not_tendsto`: RULE-LEVEL, a constant
  slack, abstract
  data, no smooth problem). The funnel needs no charge (`funnel_theta_tendsto`).
- **What "no cycle" means here.** Not for ever; it does not mean "soon" (see the number above).
  `charged_no_cycle` and `debt_no_cycle` exclude a period in the measures and the promised decreases
  together. Unlike `filter_no_cycle` they do not exclude a period in `(θ, φ)` alone, which is
  possible with promises that tend to zero (`measures_can_repeat`: RULE-LEVEL, degenerate, `θ = 0`
  and a constant slack, abstract data). For the charged rule a period in `(θ, φ − e)` is excluded
  (`charged_no_period_owing`). All of them assume a negative model value wherever `θ = 0`.
- **Assumption on steps without a test.** Every step of the run is one of the tested kinds, so a
  step that raises `φ` without touching the debt is outside. Finitely many such steps do no harm to
  `θ → 0` for the charged rule (`charged_tail`, `charged_tail_rel`): it is enough that from some
  iterate `K` on every step is a tested one, and that the filter at `K` is up-closed and contains
  `F_0`. For infinitely many nothing is claimed.
- **NOT covered:** second-order corrections; steps accepted without a test (soft step, watchdog,
  tiny step); removal of filter entries (the filter-reset rule); changes of the barrier parameter
  (for `θ → 0` with the charged rule: infinitely many of these four kinds);
  criticality, the termination of the line search and `α_min` (the charged rule can refuse trials
  that the exact method for `φ − e` accepts); the rounding of the tests, of the debt and of the
  stored entry; a slack in (18a), which the code has and the charged rule has not. The gate
  `θ ≤ θ_min` is not modelled; a step from above it that satisfies (19) and augments the filter has
  the shape of `ChargedStep.restore`.
- Audit: 52 new entries at the end of `globalization-axioms.txt`; axioms `propext`,
  `Classical.choice`, `Quot.sound` only.

**2026-12-21 (review record — the round-off slack).** The statements of `LsSlack` (42 theorems) and
`LsMixed` (10 theorems) are REVIEWED 2026-12-21 (independent statement review @ `3c44a7cc0`), by one
automated reader that did not write the modules, against the code at `22b0d355d`. Verdict: sign-off
for `LsSlack` on condition of comment changes; for `LsMixed` first no sign-off, because five
theorems asked for a bound of the slack on all measures, which `10 ε |φ|` does not have. They now
ask for it at the iterates of the run. The reader wrote and compiled the new form, and the
automated author confirmed it. The changed comments say what "no cycle" excludes, that results
about refused trials do not carry over, that (18a) has no slack in the charged rule, and that the
examples of the cycle are degenerate. They are applied in the reader's words; no other reader has
seen them. Not covered: the papers, which were not opened, and any C++ implementation of the rule.
Reviewed means that the statements and the prose are faithful as scoped, nothing more.

**2026-12-21 (append, REVIEWED 2026-12-21; see the review record below) — sharper hypotheses for
the charged slack (`LsMixedMore`).** Kind (B): theorems about rules that are not in the code @
`95d966134`. The entry on `LsSlack` and `LsMixed` above now cites them.
- **`φ` bounded below is enough.** For a slack `ρ |φ(x_k)|` with `η κ ρ + 2 ρ ≤ 1/2`, `θ → 0` holds
  under the hypotheses of `WB_theorem1` (`charged_theta_tendsto_rel`), and for the funnel with
  KLV24's published width update, the debt set to zero at each update, under those of `KLV_theorem1`
  (`funnel_theta_tendsto_rel`). A large debt needs a large `|φ|` at the step before, and if `φ` then
  falls, the fall pays the debt. With `ρ = 10 · 2⁻⁵²` the slack is `eps10`, the one of `roundoff_le`
  with the base `φ(x_k)`, and the condition holds whenever `η κ ≤ 1`.
- **Finitely many other steps.** `charged_tail` and `charged_tail_rel` ask for charged steps and for
  the bounds only from an iterate `K` on. The point `K` may lie in the filter and its debt may be
  any number, because after one charged step `(θ, φ − e)` is outside the filter
  (`charged_step_owing`).
- **What this asks of the code.** The two conditions on the filter at `K` always hold there: it is a
  list of corners with the ceiling `θ_max`, and the removal of dominated corners does not change the
  set. What interrupts a run of the relation is a clear of the filter (the reset rule, a change of
  the barrier parameter, `reset_barrier_history`), a corner added outside an accepted step (the
  start of the soft step, the return from the experimental proximal restoration), a retraction, a
  new `θ_max`, and a step without a test. `K` has to lie after the last of them.
- **Periods.** `charged_no_cycle_all` and `debt_no_cycle_all` need no upper bound of the slacks.
  `charged_no_period_owing` is the analogue of `filter_no_cycle` for `(θ, φ − e)`.
  `measures_can_repeat` (RULE-LEVEL, degenerate: `θ = 0`, a constant slack, abstract data) shows
  that `(θ, φ)` alone can repeat for ever. None of them limits the number of steps in practice; see
  the number in the entry above.
- `charged_step_debt`: after a step the debt is at most the slack of that step.
- **NOT covered:** as in the entry above; `ChargedStep` with a slack whose base is not `φ(x_k)`, for
  example `φ(x_k) − e`.
- Audit: 10 new entries at the end of `globalization-axioms.txt`; axioms `propext`,
  `Classical.choice`, `Quot.sound` only.

**2026-12-21 (review record — sharper hypotheses for the charged slack).** The statements of
`LsMixedMore` (10 theorems) are REVIEWED 2026-12-21 (independent statement review @ `9fd965799`),
by one automated reader, the one of the record above, against the code at `95d966134`. Verdict:
sign-off, on condition of comment changes. Not all of the module had an independent reader:
`charged_no_period_owing` and `measures_can_repeat` are the reader's own statements and proofs,
which the automated author of the module took over unchanged, so the author is their only reader.
`charged_tail` began as a statement of the reader; the author weakened its hypotheses, and the
reader checked the new form. The reader also checked in Lean, outside this library, that the
hypotheses of the two `ρ |φ|` theorems can hold together for `η = 1e-8`, `κ = 5` and
`ρ = 10 · 2⁻⁵²` (for the filter with `θ > 0` at every iterate and a positive debt after the first
step; for the funnel only with `θ = 0`), and that `charged_tail` applies to a run whose first point
lies in the filter. The changed comments and the README texts are the reader's words; no other
reader has seen them. Not covered: the papers, which were not opened, and any C++ implementation of
the rule. Reviewed means that the statements and the prose are faithful as scoped, nothing more.

**2026-12-21 (append; reviewed, see the review record below) — the funnel switching condition at
the full step (`FullStep`).** Kind (B): theorems about the relation. The places in hven that they
are compared with were read @ `d6ed36021`.
- **Correction.** Finding 2 named `wb_cert_alphaMin` with `s_f = 1` for the reading of KLV24 (10)
  at the full step. That theorem reads the trial step there (`filter_switching_one`).
- **The full-step reading.** `full_step_cert` is `klv_cert` with `δ α_min` for `δ`: from
  `δθ² ≤ −s` and `α ≥ α_min` follows `δ α_min θ² ≤ −αs`. `full_step_run` is KLV24 Theorem 1 with it,
  for the published funnel, a linear model and `φ` bounded below on the run.
- **The hypotheses that hven does not meet.** (i) The exact Armijo test: hven's has the round-off
  slack `10 ε |φ|`, so an f-type step with `α = 1` can leave `φ` as it is when
  `η δ θ² ≤ 10 ε |φ|`. (ii) `α ≥ α_min` on every f-type step. The first trial of
  a line search is not compared with `α_min`, so an f-type step below it is possible. In a trace
  (ii) can be checked: every f-type accept has a step of at least `α_min`.
- `full_step_needs_floor` (RULE-LEVEL; `θ = 1`, constant slope, abstract data): f-type steps
  `α_k → 0` for ever, `φ` bounded below, `θ` constant.
- `soft_entries_repeat` (RULE-LEVEL, abstract data): the filter holds the point where a soft stage
  starts, not the point that a soft step leads to. So the lower bound of `θ` at the restoration
  entries does not bound their number. Adding the entry point to the filter does not change this.
- **NOT covered:** a first trial below `α_min`; steps that are accepted without the funnel test
  (soft steps, the tiny step); second-order corrections; the round-off slack; changes of the
  barrier parameter; a width that is set anew; a model with curvature; rounding.
- Audit: 5 new entries at the end of `globalization-axioms.txt`; axioms `propext`,
  `Classical.choice`, `Quot.sound` only.

**2026-12-21 (review record — the switching condition at the full step).** The author of the
statements and proofs of `FullStep` (5 theorems) and of the texts above is the automated reader of
`LsSlack`, `LsMixed` and `LsMixedMore`, so that reader's own check is not an independent review. A
second automated reader, the author of `LsSlack`, reads the module. Verdict of the second reader:
the five theorems are faithful as scoped, after changes of wording in three comments (the round-off
slack as a second reason why hven's funnel is outside, the restoration step in `full_step_run`, and
what `soft_entries_repeat` states). That reader compared the module and these texts with the code @
`d6ed36021`, compiled the module, and checked in Lean, outside this library, that `s_f = 1` is an
admissible parameter, that for `α ≤ 1` the trial-step reading of (10) implies the full-step reading
and not conversely, and that the round-off slack admits an f-type step without a decrease. The two
readers have also read each other's other modules. No run of hven was made. The author checked in
Lean, outside this library, that the hypotheses of `full_step_run` can hold together with `θ > 0` at
every iterate, for f-type steps `α = 1` and `α_min = 1e-12`; h-type steps and restorations are not
exercised there. The papers were not opened; what the texts say about the proof of KLV24 Theorem 1
is taken from the entries above.

**2026-12-22 (append; reviewed, see the review record below) — a correction of the SQP driver
model: the exit of a certified restoration (`SqpDriver`, `SqpDriverRestoExit`).** `exitState` kept
the restored point of a certified infeasible verdict only if the sub-solve's status was
`infeasible`. The code tests the parent's status, which is `kInfeasible` exactly where the
sub-solve ended `kOptimal` with a claim. The condition is now `o.status = .optimal ∧ o.certified =
true` (`contracts/README.md`, correction 41; row RS-11). This is a correction of the model; the
code was right, and nothing in it changes.
- `exitState_certified`: a finite, certified answer of a phase that was not stopped is reported with
  its own point and multipliers, also when it is worse than the entry point.
- `certified_exit_differs`: with the rows `x = 0`, `x = 0`, `x = 1`, the entry point `x = 1/2` and
  the certified point `x = 0`, the exit is at `0`; before the correction it was at `1/2`.
  `certified_can_be_worse`: `0` minimizes the sum of the violations, and its largest violation is
  larger than that of `1/2`.
- No theorem became false and none changes its text. The theorems about `restoStep` and `Major` are
  about the corrected exit now.
- **NOT covered:** that the code certifies this point (the certificate is a recorded bit), and the
  status that the parent reports, which is not part of the model's state.
- Audit: 3 new entries at the end of `globalization-axioms.txt`; axioms `propext`,
  `Classical.choice`, `Quot.sound` only.

**2026-12-22 (review record — the exit of a certified restoration).** The corrected `exitState`
and the three theorems of `SqpDriverRestoExit` are REVIEWED 2026-12-22 (independent statement
review @ `78e3ca25e`) by one automated reader, which wrote none of the statements, against the
code @ `22b0d355d`. Verdict: sign-off, with one change of a text. The reader found that the keep
test is the one of the code, that no other statement about `exitState` or `restoStep` became
weaker or empty, and that the example is right. **Changed after the review:** the description of
the field `certified`, in `SubOut` and in the contract sheet. The flag needs a claim, no
refutation by the second-order check, and the certificate test; the sheet had named the last one
only. The new description is in the reader's words. A second automated reader, which wrote the
Lean text of this entry and had put the description into the files, compared it with the code @
`907091f84` and @ `22b0d355d` and found it exact: it asks for the three things that the code
tests, and for no other. A check that ended without a decision does not refute a point. **An
over-approximation:** the model does not tie the bit to a claim, so it keeps an answer that is
`optimal` and certified without one (the reader checked this in Lean, outside this library). The
code has no such answer. **Not checked by the reader:** a build at this commit (made afterwards,
with the audit), the line numbers at `907091f84`, and a run of hven. Reviewed means that the
statements and the prose are faithful as scoped, nothing more.

**2026-12-22 (append; reviewed, see the review record below) — a renewed budget of slack accepts
(`LsBudget`, `LsRenewal`), and the stored filter entry (`LsStored`).** Kind (B): theorems about
rules that are not in the code. Code read @ `22b0d355d`. **The budget rule is a candidate of a comparison by measurement. No
rule for the solver is decided, and today's solver has no budget.**
- **Purpose.** With the slack `10 ε |φ|` at every step an interior-point search can repeat steps
  for ever (`LsSlack.filter_slack_cycles`). A debt excludes this only after more steps than any
  practical limit. A budget counts the accepts that need the slack, and so ends the repetition
  after `B` of them.
- **`LsBudget`, one budget.** The slack is allowed in (20) only, for at most `B` f-type steps whose
  promised decrease is at most `κ δ`. A filter that stays unchanged after an h-type step needs (19)
  and the exact (20). `slack_count` and `slack_rise` bound the number of these steps and the rise
  of `φ` through them. `budget_run_exists` is a run that meets all hypotheses.
- **The limit on the promised decrease** (`-αs ≤ κ δ`) is used by no proof: the count alone ends
  every repetition. Its purpose is speed. It refuses at once a step whose promised decrease is
  large enough to be seen in `φ` and did not come; such a step should be shortened, not excused by
  rounding, and it should not use up the budget. In the measurements so far its gain is seen only
  on examples built to repeat.
- **`LsRenewal`, the renewed budget.** The general statements are about a list of events, renewals
  and slack accepts, in any order. They do not ask what the error is, whether it is a function of
  the point, whether it falls between renewals, or which test the slack relaxes. They need three
  things: every renewal value is at least `tol > 0`; it is at most `q` times the last one; the
  first one is at most `R`. `renewals_le_log` gives the bound `1 + log (R / tol) / log (1 / q)`.
- **The window.** `window_units_le` is the rule that renews on the largest of the last `w + 1`
  errors: at most `N` renewals and `w + B N` slack accepts, if every iteration counts. `w = 0` is
  the rule without a window (`plain_units_le`). A step that is taken back while its unit stays used
  is outside these two; `units_le` covers it. `le_windowMax`: at most `w` low errors in a row do
  not lower the reference below the level of the others. `window_bound_attained`: the bound is
  attained for a constant error (degenerate).
- **`LsStored`.** `run_infinite_range`: if every step either enters the point it leaves, with
  `θ > 0`, by the corrected entry, or lowers `φ`, the run takes infinitely many values `(θ, φ)`. In
  doubles there are only finitely many, so there such a run ends. Nothing is said about how soon.
- **What a program must do, and what the code does today.** The table is about the filter search
  with its default options.

  | Hypothesis | Today's code |
  |---|---|
  | the slack only in (20), counted, at most `B` times | NOT met: no count; the slack is in (18a), (18b) and (20) of every step |
  | after an h-type step the filter stays unchanged only if (19) and the exact (20) hold | NOT met: the verdict reads the relaxed (20) |
  | the reference is never raised within a phase | nothing to compare. It has to live outside the state that a new barrier problem or a restoration resets, and has to be put aside during a restoration |
  | a renewal value of at least `tol` | a program can test it: scaled by the tolerances, the error is at least 1 while the solve runs |
  | a run of steps without a test begins at a point entered in the filter | met for soft steps and for a restoration that begin at a tested point. **NOT met for tiny steps**, and **not for the relaxed steps of the watchdog**, which is off by default. For tiny steps the hypothesis would be met if the point that a tiny step leaves were entered, like the first point of a soft stage; this is not recommended here, because the entry can refuse the ordinary step that follows |
  | the filter is never cleared | met only after the last clear. The reset rule clears it at most 5 times per phase, and a new barrier problem starts a new filter |
  | an accepted step is not taken back | NOT met: the code goes back if the next evaluation is not finite. The counts allow it, if the unit stays used. For the statements on `θ` and on periods such a step has to be left out of the run; that this is allowed is argued, not proved |
  | one function `φ` | one barrier problem only. A barrier parameter that moves in every iteration is outside; the count of slack accepts is bounded there too |
  | for the statements on periods: at a tested point with `θ = 0` the direction is one of descent, and no run of steps without a test begins there | an assumption; the code does not test it |
  | bounded slopes, `φ` bounded below | assumptions about the problem and the run |
  | the acceptance tests in exact reals, a linear model | assumptions of the model |

- **NOT covered:** a slack in (18), paid from the budget or not: the counts hold for it, the
  statements on `θ` and on periods are not proved; trials that are refused, so false refusals and
  the end of a line search; optimality; the number of steps without the slack; the funnel, except
  for the counts; a debt; the watchdog; the rounding of the tests; for `LsStored`: overflow,
  entries with `θ = 0`, steps with a slack, and the claim that `θ_s < θ` after rounding, which is a
  hypothesis (it can fail for subnormal `θ`).
- Audit: 30 new entries at the end of `globalization-axioms.txt`; axioms `propext`,
  `Classical.choice`, `Quot.sound` only.

**2026-12-22 (review record — a renewed budget of slack accepts, and the stored filter entry).** The
statements of `LsBudget` (7 theorems), `LsRenewal` (15 theorems) and `LsStored` (8 theorems) are
REVIEWED 2026-12-22 (independent statement review, before they were committed; compiled against the
library @ `872c9cfb1`), by one automated reader, which wrote none of them, against the code @
`22b0d355d`. Verdict: signed off, 26 FAITHFUL and 4 FAITHFUL WITH NOTE; no statement changed. The
notes concern four docstrings of `LsRenewal`, which were corrected as the reader proposed. The
reader also corrected the texts above, among them the bound for a whole phase: 11000, and 10954
only if every iteration counts and uses at most one unit. The automated author of the modules
checked in Lean, outside this library, that the doubles of `TwoSum` (no limit on the exponent) with
any rounding to nearest meet the hypotheses of `LsStored.Grid`. Not covered: the papers, which were
not opened, the proof steps, and any C++ implementation of the rules. Reviewed means that the
statements and the prose are faithful as scoped, nothing more.

**2026-12-30 — the decision rules of the SQP driver (12 files, `Sqp*.lean` and
`FeasiblePointRecord.lean`).** Status: statements read three times by independent readers
on 2026-12-30, repaired after each reading; contract sheets are missing.
The code pin for the driver with the active-set kernel alone is `550bcbccf`. Each file names its
functions and lists its modeling gaps. Statements use exact numbers unless specified otherwise.

| File | What is proved | What is refuted, and the limits |
|---|---|---|
| `SqpRules` | under the rules listed the words of the end mean what is documented, up to the errors of the readings (`noWrongOptimal`, `noWrongInfeasible`, `noWrongCertificate`); "infeasible" is the documented local sense, not that no feasible point exists; restorations and the elastic ladder end; a step that is judged and accepted lowers the objective by a share of the squared violation or shrinks the funnel by a fixed factor (`acceptanceDescends`) | RULE-LEVEL: `x` can stand until a limit ends the run (`stays_for_ever_as_coded`); a step can raise the objective at a feasible point; an accepted point can come back; without exact second derivatives "infeasible" can rest on rounding |
| `SqpFirstOrderTest` | For steps satisfying the linearized rows and box, `optimal_first_order` bounds the objective slope below using nonnegative inequality prices. The loss bound is stationarity tolerance times the step’s ℓ¹ norm, complementarity tolerance times the number of positive bound and inequality products, plus the largest equality residual bound times the ℓ¹ norm of equality prices. | `convergence_conjuncts` tolerates small wrong-sign prices, and `finish` rechecks optimality at the cut prices when it cuts them. RULE-LEVEL: a bound on the maximum product alone does not give the same bound on their sum (`largest_is_not_the_sum`). |
| `SqpEndTest` | With exact test sums, nonnegative inequality prices and allowances covering the actual priced value and slope errors, the passing relative test excludes a point `v` that meets all rows to tolerance, lies in the box and satisfies `|v_j - x_j| < R_j / θ` in every component (`no_point_near_code`). Both points lie in the common domain where the priced inequality rows are convex and the priced equalities affine. | `relative_end_test` computes allowances from stored data. Coverage of the actual errors and the row-shape assumptions are premises. The examples address the price sign, convexity and `θ < 1`. |
| `SqpSecondOrderArc` | `Checker::confirm_arc` requires the measured fall to exceed its noise allowance. If that allowance covers the sum of the two absolute reading errors, the strict margin proves a true fall (`measured_fall`). A stationary price with nonnegative curvature along a direction excludes a second-order fall on the modeled arcs along it (`no_arc_of_price`). | `per_direction_is_no_pass`, `zero_curvature_is_no_pass` and `least_violation_refuted` give the limits of local conclusions. |
| `SqpSecondOrderPass` | For the nonzero-dimensional dense exact-Hessian search, assume exact rank decisions for the strong rows and examined weak faces, the exact face-search premises, exact bound-price signs and inclusion of the exact-price inner cone in the search cone. The search is in the null space of the strong rows. Its bound for critical directions is `-eps_gen * ‖d‖²` on the right-hand second-order coefficient of the snapped model in checker coordinates (`pass_is_second_order`, using the `t² / 2` normalization). | `eps_gen` is the generator threshold. A zero-dimensional search passes vacuously before a Hessian evaluation. Numerical rank, price and slope tolerances can differ from the premises. Agreement with the composite formula requires exact face classification and readings. Snapping can mask a fall of the original violation. `kLimited` and the large tier are outside the theorem. |
| `SqpEndCheck` | a fall above the allowance comes from negative curvature; the ends that are left fall strictly in value; the check ends if each way from an end does | about the subproblem, not the problem. The check exists only with exact second derivatives, in the main driver, with the active-set kernel alone |
| `SqpAskedSubproblems` | between two emptyings of the list at most `N + 1` compared subproblems are asked | RULE-LEVEL: every judged step empties the list, also a refused one, and so do a restoration that hands a point back and the end of the full-step mode; so the list alone does not end a solve (`clears_do_not_bound`) |
| `SqpRestorationJudge` | A judged acceptance strictly lowers the modeled violation under the strict decrease test. No-return and the cumulative promise bound (`promises_bounded`) apply on spans where every transition other than a judged acceptance leaves the modeled point fixed. | The solver can commit unjudged motion on the no-motion path, and a phase can end without finding a lower-violation point. |
| `SqpQuasiNewton` | Under the modeled update conditions both matrices stay positive definite on the modeled structural block, which can be restricted to the Hessian pattern by `lbfgs_nonlinear_only`. The window bound is uniform for fixed memory, curvature bounds and scale limits (`window_bounds`). | `build_qn_subproblem` scales the upper clamp from `sigma0`. RULE-LEVEL: the full-memory matrix can grow linearly in the update count (`dense_grows`). |
| `SqpElasticEstimate` | a refused rung that is taken lowers the relaxed objective, if no multiplier of a missed row is above the weight | RULE-LEVEL: with a larger multiplier the estimate can show a gain where there is none; the code does not test this |
| `SqpRowLimit` | `(n + 2) u` covers the rounding of a row; where the floor does not decide, a row of the subproblem that is held to the limit misses by at most a tenth of the tolerance in the caller's units | RULE-LEVEL: where the floor decides, it can miss more |
| `FeasiblePointRecord` | if the record shows a feasible point, one was evaluated; with one reading of all rows none is missed | RULE-LEVEL: a point whose two blocks are read with another point between them can be missed; a problem in assembled form has no record |

- The RULE-LEVEL cases were found by reading and by hand. None was looked for in runs of the solver.
  The example of `dense_grows` was also followed for 20000 updates in double precision, outside this
  library and outside the solver, without a refused or damped pair; the reader did not check that run.
- The unjudged commits on the `zero_step` path are `zeroStep` when the point stays fixed and
  `drift` when it moves. The no-motion test uses `qp.feasibility_tol` as its tolerance input.
  The same test can also finish, hand off the equality basis or request restoration.
- **Outside scope:** convergence to a stationary point, progress across chains of drifts, full steps
  after a warm start, the other QP engines and the large tier of the second-order check.
- Audit: 257 new entries at the end of `globalization-axioms.txt`; axioms at most `propext`,
  `Classical.choice`, `Quot.sound`.

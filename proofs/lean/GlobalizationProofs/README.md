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

Build: `lake build GlobalizationProofs`. Axiom audit: `lake env lean GlobalizationAxioms.lean`.
The output is recorded in `globalization-axioms.txt`. All 40 audited theorems depend only on
`propext`, `Classical.choice` and `Quot.sound`, the same three axioms the QpdProofs audit admits.
The tree contains no `sorry`, no `admit` and no new axioms. A clean build of the eight modules
took 40 s wall time (mathlib from the cache, `nice -n 19`). That figure is informational.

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
- **Global convergence of either method.** This is not attempted; the sketch below covers it.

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
   and `reset_bounds` on μ changes. T1 (ii) and `filter_no_cycle` assume none of them fire.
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

Suggested Debug asserts:
- At the top of each IPM iteration, `filter.acceptable(φ_k, θ_k)` (filter) or `θ_k ≤ τ_k`
  (funnel). Today these fire on the commit path, so they detect the hole.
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

The definitions above are meant to carry it. The lemma chains, with a rough rating of each step:

- **W&B05 §3 (filter).**
  1. Lemmas 1–3 are bounds on the model and on Taylor remainders. They are routine with mathlib's
     Taylor and compactness, once the problem is concretised to `ℝⁿ` with C² functions and
     Assumptions G.
  2. Lemma 4 is substantial: it needs the step computation (3) and the null-space curvature
     assumption (G3).
  3. Lemma 5 (finitely many augmentations ⇒ θ → 0) is routine from `refStep_dichotomy` plus
     summability.
  4. Lemma 6 is the Fletcher et al. area argument: infinitely many augmentations ⇒ θ → 0 along the
     subsequence. It is elementary but substantial, combining a measure or packing argument in
     ℝ² with `UpClosed`.
  5. Theorem 1 is a combination of the above.
  6. Lemmas 7–10 (the step size is bounded below, eventual f-type steps) and Theorem 2 are the
     substantial core: uniform constants, the α_min construction (done here) and case analysis.
- **KLV24 §4 (funnel).**
  - Theorem 1 (h → 0) is routine from `refStep_dichotomy` and F1: a two-case sum.
  - Lemma 5 (the inner loop terminates) is short for line search given a positive α_min. The
    funnel needs the explicit floor shown above.
  - The optimality results rest on QP-subproblem properties (Algorithm 5) and are substantial.
- **Effort.** The filter chain is the larger job (Lemma 6 and Lemmas 7–10). The funnel chain is
  shorter because its state is a scalar. A sensible first target is KLV24 Theorem 1 on top of this
  core.

# Contract sheet: `TrialEv`, the IPM trial-point evaluation (O-1 at trial points)

Code pin `f651ed1f8`. UNREVIEWED (P0). Abbreviations are in `README.md` (IPM section).

## Scope

This oracle covers every evaluation the P1 sub-machines make **at a trial point**:

- `modern_eval_trial_point` (IG:778-849), called once per ladder rung by `generic_line_search`
  (IG:1051-1057), including the rungs of the SOC and extended inner ladders, which reach it through
  `run_acceptance_backtrack` (IG:1490-1492, 1562-1564);
- the trial screen `screen_trial_values` (IG:96-104) and the `EvaluationError` it throws
  (IG:72-74);
- `SocRecovery::eval_trial_constraints` (IG:1342-1382), the SOC seed (IG:1430-1440) and
  accumulation (IG:1510-1516) evaluations;
- the nested soft pre-stage trial `try_soft_feasibility_step` (IS:1865-1927).

It does **not** cover the committed-point evaluation at the top of the loop (`eval_nlp`,
IS:3226-3283, the rollback's trigger): that is P2. Nor the classic merit ladders' own trial
evaluators (IG:285, 373, 441), which are out of P1 (classic acceptance is opaque).

## Lean signature (text; the P1 scratch type-checks the consuming definitions)

```lean
structure Meas where θ : ℝ; f : ℝ; aux : ℝ          -- ProgressMeasures (PM:31-35)
inductive Rung | uneval | judged (trial : Meas)     -- one rung's answer

structure TrialIn where
  μ      : ℝ        -- step_mu (IS:4445)
  α      : ℝ        -- the rung's α (relative to the ladder's direction)
  ctx    : TrialCtx -- OPAQUE: XSL, the (FTB-scaled, possibly capped) direction, obj scale,
                    -- the restoration seam state (active / nested / elastics)

-- The oracle is the conjunction of the rows below, and nothing else.
def trialEv (i : TrialIn) (r : Rung) : Prop := TE_1 i r ∧ TE_2 i r ∧ … ∧ TE_12 i r

-- SOC's constraint evaluation and the soft trial return a Bool "evaluable" / "reduced":
def socEvalOk  (i : TrialIn) (ok : Bool) : Prop := TE_9 i ok
def softTrial  (i : SoftIn) (reduced : Bool) : Prop := TE_10 i reduced
```

The ladder consumes `ans : ℕ → Rung` with `∀ j < m, trialEv (in j) (ans j)`; the model then
quantifies over every such sequence.

## C++ anchors (verified at `f651ed1f8`)

- Trial evaluator: IG:778-849 (point IG:788; assemble IG:791-797; screen IG:798; restoration seam
  IG:807-812; trial slack reset IG:814-827; barrier IG:829-837; nested shift IG:839-846; θ IG:848).
- Screen: IG:72-74, 96-104. Catch-only-`EvaluationError` discipline: IG:82-85, 1054.
- Rung loop: IG:1045-1094 (un-evaluable arm IG:1058-1065; accept IG:1078-1081; reject
  IG:1082-1092). Current measures: IG:1035-1043. Predicted reductions: IG:1070-1072.
- SOC evaluator: IG:1342-1382; seed IG:1430-1440; accumulation IG:1510-1516.
- Soft trial: IS:1865-1927.
- Eval-error log wiring: `SolverContext ctx{…, &this->eval_error_log_, …}` (IS:3074-3087);
  `note_eval_error` (IG:86-89); `EvalErrorLog::record` increments `count_` (EEL: `eval_error_log.h`
  lines 18-26). Window snapshot IS:4585; read IS:4811.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| TE-1 | **Point and α sequence.** The rung-`j` trial point is `XSL2 = XSL + α_j·DXSL` with `α_0 = 1` and `α_{j+1} = α_j / d` on both the un-evaluable and the rejected arm; an accepted rung returns its own `α_j` undivided. `DXSL` is the direction the caller passed (main: FTB-scaled and capped; SOC: `dsoc`; extended: `scale·DXSL`). [R] | IG:788, 1045, 1061, 1079-1081, 1084 | yes: **TRACE @ IG:1052**: `(context, j, α)` per rung | `ladderGo`; `ladder_accept_rung`, `ladder_exhaust_alpha` |
| TE-2 | **Un-evaluable ⇔ `EvaluationError`.** A rung is `uneval` iff the evaluation threw `EvaluationError`: from the model, or from the screen when the objective or any equality/inequality constraint value is non-finite. Any other exception propagates out of the solve (out of the model). [R] | IG:72-74, 82-85, 96-104, 791-798, 1051-1057 | yes: **UNIT** on `screen_trial_values` (NaN/±∞ in each block); **TRACE @ IG:1055**: the per-rung `eval_error_log_` delta | `Rung.uneval`; the dispatch's eval-error test |
| TE-3 | **Un-evaluable rung effects (transcribed).** No acceptance test runs; `eval_error_log_` +1; `ls_iters := j+1`; `α := α/d`; `first_rejection_iter := j` if unset; `theta_at_first_rejection` is **not** written. [R] | IG:1055, 1058-1065 | yes: **ASSERT @ IG:1064**: the acceptance state is bit-unchanged across the rung (snapshot at IG:1050) | `ladderGo` uneval arm; `ladder_all_uneval_frame`; `soc_needs_judged_rung0`; design correction 4 |
| TE-4 | **Judged output.** On a judged rung the oracle returns `trial = (θ_t, ptest, btest)` with `θ_t = ‖RHS2.tail(ec+ic)‖₁ ≥ 0` (over ℝ; in FP `θ_t ∈ [0, +∞]`, IFP-5). `ptest` is the σ-scaled objective plus the restoration seam term; `btest = −μ·Σ log s̃_i` plus the bound barrier, over the **trial-local** reset slacks `s̃`. [R] | IG:791-797, 807-837, 848, 1066 | yes: **ASSERT @ IG:1066**: `theta_t >= 0 && !std::isnan(theta_t)` | `Meas`; `accTest` (ceiling); `socTrigger` (`0 ≤ θ`) |
| TE-5 | **The trial slack reset is trial-local.** The reset of IG:814-827 writes only `XSL2`'s slack block and `RHS2`; `XSL` is untouched, and the commit applies the unreset `s + α·ds` (IS:5200). [R] | IG:814-827; IS:5200 | yes: **ASSERT @ IG:1066**: `XSL` hash unchanged since IG:1050 | frame (TE-8); the same-point lemma (P4, HELD) |
| TE-6 | **Current and predicted measures are transcribed, not oracle.** `cur = (‖RHS.all_cons‖₁, prim_obj, barr_obj)` once per ladder call; `dd = RHS.prim_dual_grad · DXSL.primals_slacks` once per call; per rung `pred.objective = −α·dd`, `pred.infeasibility = α·θ_c`. The switching acceptance reads only `pred.objective` (IG:1795-1816); `pred.infeasibility` is dead for the filter and funnel. [R] | IG:1035-1043, 1070-1072, 1795-1816 | yes: **UNIT** on `generic_line_search` with a scripted acceptance double | `TestIn` (`predF := -α·dd`) |
| TE-7 | **Restoration seams are inside the oracle.** While restoration is active the objective scale passed is 0 (IS:4576-4579) and the seam adds the restoration objective (IG:807-812); while nested, θ also carries the elastic shift `‖c + n − p‖₁` (IG:839-846). The model takes the returned triple as is. [R] | IS:4576-4579; IG:807-812, 839-846 | yes: **TRACE @ IG:848**: `restoration active/nested` beside `θ_t` | none in P1 (F-5 and F-6 are HELD-phase consumers) |
| TE-8 | **Frame.** The trial evaluation writes only `XSL2`, `RHS2`, the two restoration shift scratch vectors, `ctx.declaration_primals_scratch_` and the eval-error log. It does not write `XSL`, `DXSL`, `RHS`, μ, the acceptance state, the watchdog, the soft counter or the restoration strategy. [I: read of IG:778-849, 1051-1057; the NLP `assemble` body is user code, opaque] | IG:778-849, 1051-1057 | yes: **ASSERT**: snapshot the listed fields at IG:1050, compare at IG:1066 | every ladder lemma (the acceptance state is threaded only through `accTest`) |
| TE-9 | **SOC's constraint evaluation.** `eval_trial_constraints` evaluates objective and constraints at `XSL + α·dir`, screens both (throws on non-finite), and applies the same trial slack reset; it does **not** apply the nested elastic shift of IG:839-846. A throw is absorbed with one log entry: at the seed (α = 1 on `DXSL`) the link returns `kAcceptAsIs`; at an accumulation it ends the correction loop. [R] | IG:1342-1382, 1430-1440, 1510-1516 | yes: **TRACE @ IG:1433, 1513** | `ChainAns.socSeedOk`, `SocCorr.dir … accumOk`; `socGo` |
| TE-10 | **Soft trial.** `try_soft_feasibility_step` returns `true` iff `curr_pd = 0` (**without evaluating the trial**), or the full-step trial `XSL + DXSL` evaluates, screens finite (objective, gradient, RHS) and `trial_pd ≤ (1 − 10⁻⁴)·curr_pd`. An `EvaluationError` or a non-finite screen returns `false` with one log entry. [R] | IS:1865-1927; FSR:20 | yes: **UNIT**; **TRACE @ IS:1926**: `curr_pd`, `trial_pd` | `DispIn.softReduced`; design correction 8 |
| TE-11 | **Totality.** For every input the evaluation returns `uneval` or a judged triple, or throws a non-`EvaluationError` exception, which leaves the model. [I] | IG:82-85, 1051-1057 | **NOT ASSERTABLE**: a statement about every input, needed only so `trialEv` is not vacuous; the P1 consistency model exhibits witnesses | rule 5 consistency model |
| TE-12 | **The eval-error window.** The delta `eval_error_log_.count_ − eval_errs_before` read at IS:4811 counts exactly the absorbed failures of this iteration's main ladder, SOC seed and accumulations, and SOC and extended inner ladders. The rollback's log entry (IS:3271) precedes the snapshot (IS:4585); the soft trial's entries (IS:1908, 1915) are made only on the `kSoftFeasibilityStep` arm, which never reaches IS:4811. [R: the record sites are IG:1055, 1433, 1513 (generic) and IS:1908, 1915, 3271, by grep; IG:285, 373, 441 are the classic ladders, out of P1] | IS:4585, 4811; IG:1055, 1433, 1513; IS:1908, 1915, 3271 | yes: **ASSERT @ IS:4811**: the delta equals the sum of the per-rung TRACE deltas (TE-2) plus the SOC seed/accumulation TRACE (TE-9) | `fallback_commit_no_uneval`; `exhaust_commit_tested_rejected` (design correction 1) |

**Counts: 12 rows. 11 assertable, 1 not assertable.**

## NOT promised (condition 4)

These are deliberately absent. A theorem that needs one carries it as a named hypothesis.

- **Determinism** (design O-1: "same point → same values"). The model evaluation is user code and
  may be stateful; no row promises that two evaluations at the same point agree. The same-point
  lemma (trial θ at α = next iteration's current θ) needs it and is a P4 (HELD) hypothesis.
- **Evaluability at small α.** Nothing says that some rung eventually evaluates, or that an
  un-evaluable `α` implies an un-evaluable smaller or larger one.
- **Any decrease.** No row promises `θ_t < θ_c`, `φ_t < φ_c`, Armijo, or descent (`dd < 0`) at any α.
- **A finite `btest`, `ptest + seam` or `φ`.** The screen covers the objective and the constraint
  values only (IFP-5); the model's ℝ-valued `Meas` is an abstraction disclosed there.
- **Agreement between the soft trial and rung 0.** Both evaluate `XSL + DXSL`, but through
  different evaluators (`eval_nlp` with derivatives vs `assemble` of values); no row links them.
- **Comparability of nested trial and current θ** (`‖c + n − p‖₁` vs `‖r̃‖₁`, design F-5).

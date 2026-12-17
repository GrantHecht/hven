# Contract sheet: `TrialEv`, the IPM trial-point evaluation (O-1 at trial points)

Code pin `d1b883faf` (re-pinned 2026-12-17 from `f651ed1f8`; per-row triage below). Status: P0,
statements only, UNREVIEWED. Abbreviations are in `README.md` (IPM section); the paths are
unchanged at `d1b883faf`. Also used here: BM = `include/hven/detail/barrier/barrier_math.h`,
CTX = `include/hven/detail/ipm/solver_context.h`, EEL = `include/hven/detail/ipm/eval_error_log.h`,
REG = `include/hven/detail/core/experimental_registry.h`.

**Covered settings at `d1b883faf`.** `acceptance_mode ∈ {kFilter, kFunnel}` with every experimental
key at its resolved 0.2.1 default (`ipm.line_search_alpha_min`, `ipm.barrier_model_slope`,
`ipm.monotone_barrier`, `ipm.slack_reset_rule = 2` and the other keys on, REG:136-298; resolution
OCI:134-183). `restoration_mode`, `watchdog`, `max_second_order_corrections`,
`max_extended_backtracks` and `step_length_rule` stay free. The v0.2.0 search (those keys off) is
the `f651ed1f8` sheet's subject; a row whose mechanism runs only there is OBSOLETE here.

**Triage marks.** Each row's id carries its class: UNCHANGED, RE-ANCHORED (same semantics, new
lines), CHANGED (rewritten to `d1b883faf`). OBSOLETE and SUPERSEDED rows are one line each, after
the table.

## Scope

This oracle covers every evaluation the P1 sub-machines make **at a trial point**:

- `modern_eval_trial_point` (IG:813-891), called once per rung by `generic_line_search`
  (IG:1242-1248). That includes the second-order correction's single trials, which the main ladder
  runs after a rejected first trial (IG:1312-1329), through `run_acceptance_backtrack`
  (IG:1795-1797);
- the trial screen `screen_trial_values` (IG:98-105) and the `EvaluationError` it throws
  (IG:73-75);
- `SocRecovery::eval_trial_constraints` (IG:1589-1620): the SOC seed (IG:1696-1705) and the
  accumulation (IG:1820-1826) evaluations;
- the nested soft pre-stage trial `try_soft_feasibility_step` (IS:2218-2320).

It does **not** cover the committed-point evaluation at the top of the loop (`eval_nlp`,
IS:3891-3948, the rollback's trigger): that is P2. Nor the classic merit ladders' own trial
evaluators (IG:306, 398, 466), which are out of P1 (classic acceptance is opaque). Extended
backtracking is inert under the key (IG:1866-1867), so it runs no trial.

## Lean signature (text; the P1 scratch type-checks the consuming definitions)

```lean
structure Meas where θ : ℝ; f : ℝ; aux : ℝ          -- ProgressMeasures (PM:31-35)
inductive Rung | uneval | judged (trial : Meas)     -- one rung's answer

structure TrialIn where
  μ      : ℝ        -- step_mu (IS:5205)
  α      : ℝ        -- the rung's α, relative to the ladder's FTB-scaled direction
  ctx    : TrialCtx -- OPAQUE: XSL, the (FTB-scaled, possibly capped) direction, obj scale,
                    -- the restoration seam state (active / nested / elastics and their
                    -- fractions), the slack relaxation vector

-- The oracle is the conjunction of the live rows below, and nothing else (TE-5 is dropped).
def trialEv (i : TrialIn) (r : Rung) : Prop := TE_1 i r ∧ TE_2 i r ∧ TE_3 i r ∧ TE_4 i r ∧ … ∧ TE_12 i r

-- SOC's constraint evaluation and the soft trial return a Bool "evaluable" / "reduced":
def socEvalOk  (i : TrialIn) (ok : Bool) : Prop := TE_9 i ok
def softTrial  (i : SoftIn) (reduced : Bool) : Prop := TE_10 i reduced
```

The ladder consumes `ans : ℕ → Rung` with `∀ j < (rungs tested), trialEv (in j) (ans j)`; the
model then quantifies over every such sequence.

## C++ anchors (verified at `d1b883faf`)

- Trial evaluator: IG:813-891 (point IG:823; assemble IG:826-832; screen IG:833; elastic α
  IG:844-845; restoration seam IG:846-851; slack completion IG:853-867, kernel BM:73-97; barrier
  IG:869-877; nested elastic barrier and shift IG:879-888; θ IG:890).
- Screen: IG:73-75, 98-105. Catch-only-`EvaluationError` discipline: IG:83-90, 1245.
- Rung loop: IG:1217-1331 (α_min and trial-bound exits IG:1222-1236; un-evaluable arm
  IG:1249-1256; tiny step IG:1262-1269; accept IG:1286-1290; reject IG:1291-1300; early SOC
  IG:1312-1329). Current measures: IG:1157-1166. Slope: IG:1177-1179, 1203-1215. Predicted
  reductions: IG:1278-1280. Ladder constants: AM:39, 48, 53.
- SOC evaluator: IG:1589-1620; seed IG:1696-1705; accumulation IG:1820-1827.
- Soft trial: IS:2218-2320; FSR:23.
- Eval-error log wiring: `SolverContext ctx{…, &this->eval_error_log_, …}` (IS:3709-3723);
  `note_eval_error` (IG:87-90); `EvalErrorLog::record` increments `count_` (EEL:18-26, unchanged).
  Window snapshot IS:5495; read IS:5825.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| TE-1 · CHANGED | **Point and α sequence.** The rung-`j` trial point is `XSL2 = XSL + α_j·DXSL` with `α_0 = 1` and `α_{j+1} = α_j / d` on both the un-evaluable and the rejected arm; `DXSL` is the direction the caller passed (main: FTB-scaled, and capped after a rollback; SOC: the FTB-scaled `dsoc`). The ladder reads no rung count: before rung `j ≥ 1` it stops if `a_max·α_j < α_min` (α_min computed once, after rung 0, by the strategy, IG:1226-1227) and then if `j ≥ 100`; rung 0 is never compared with α_min. `a_max = ctx.ladder_primal_fraction_` is the FTB primal fraction (IG:1093, 1211; IS:5569). A SOC single trial (`single_trial_`) tests rung 0 only. An accepted rung returns its own `α_j` undivided; an accepted first-trial correction returns `α_soc` (IG:1323-1327); a tiny step returns `α_0 = 1` untested (TE-4). Every exit after rung `j` rejected returns `α_{j+1}`. [R] | IG:823, 1093, 1203-1236, 1252, 1262-1269, 1286-1300, 1312-1329; AM:39, 48 | yes: **TRACE @ IG:1243**: `(context, j, α, a_max)` per rung, plus the exit kind (`alpha_min_exit`, `trial_bound_exit`) | `ladderGo`; `ladder_accept_rung`, `ladder_exhaust_alpha`; the merged rows `LSOut.restore`, cap modelling (`LSOutCap`) and rule 8 of `ipm-ls-termination-targets.md` state the same rule in absolute units |
| TE-2 · RE-ANCHORED | **Un-evaluable ⇔ `EvaluationError`.** A rung is `uneval` iff the evaluation threw `EvaluationError`: from the model, or from the screen when the objective or any equality/inequality constraint value is non-finite. Any other exception propagates out of the solve (out of the model). [R] | IG:73-75, 83-90, 98-105, 826-833, 1242-1248 | yes: **UNIT** on `screen_trial_values` (NaN/±∞ in each block); **TRACE @ IG:1246**: the per-rung `eval_error_log_` delta | `Rung.uneval`; the dispatch's eval-error test |
| TE-3 · RE-ANCHORED | **Un-evaluable rung effects (transcribed).** No acceptance test runs; `eval_error_log_` +1; `ls_iters := j+1`; `α := α/d`; `first_rejection_iter := j` if unset; `theta_at_first_rejection` is **not** written; the rung counts in `rungs_tested` (IG:1237). A tiny-step rung 0 that is un-evaluable takes this arm too. [R] | IG:1237, 1246, 1249-1256 | yes: **ASSERT @ IG:1255**: the acceptance state is bit-unchanged across the rung (snapshot at IG:1241) | `ladderGo` uneval arm; `ladder_all_uneval_frame`; `soc_needs_judged_rung0`; design correction 4 (the merged `no_soc_after_eval_error`) |
| TE-4 · CHANGED | **Judged output.** On a judged rung the oracle returns `trial = (θ_t, ptest, btest)`. `θ_t = ‖RHS2.tail(ec+ic)‖₁ ≥ 0` (over ℝ; in FP `θ_t ∈ [0, +∞]`, IFP-5); the inequality rows hold `g + s̃ − r` (BM:89-95, `r` the slack relaxation vector, CTX:261). `ptest` is the σ-scaled objective plus the restoration seam term (TE-7). `btest = −μ·Σ log s̃_i` plus the bound barrier at the trial primals, plus the elastic barrier when nested; under `ipm.slack_reset_rule = 2` the trial slack is **not reset**: `s̃ = s + α·ds`, the slack block of `XSL2` (IG:823, 866-867). On a tiny-step rung 0 (`ctx.tiny_step_`, main ladder only, set at IS:5544-5554) the triple is computed but **no acceptance test runs**: `accepted := true`, `notify_unchecked_step()` (IG:1262-1269). [R] | IG:823-833, 846-891, 1262-1270; BM:73-97; IS:5544-5554 | yes: **ASSERT @ IG:1270**: `theta_t >= 0 && !std::isnan(theta_t)` | `Meas`; `accTest` (ceiling); `socTrigger` (`0 ≤ θ`); the merged `NamedExc.tiny` |
| TE-6 · CHANGED | **Current and predicted measures are transcribed, not oracle.** Once per ladder call: `cur = (θ_c, prim_obj, barr_obj)`, with `θ_c = ‖RHS.all_cons‖₁` outside a nested phase and `‖c + n − p‖₁` at α = 0 inside one (IG:1161-1164; IS:5240-5242); the scaled slope `dd` is `barrier_model_slope` (IG:915-950; `ipm.barrier_model_slope`, IG:1177-1179), the directional derivative of the tested barrier objective along the FTB-scaled direction; the slope per unit absolute step is `dd / a_max` (IG:1210-1212), or the original first trial's for a SOC trial (IG:1207-1209). Per rung: `pred.objective = −α·dd` (SOC trial: `−(a_max·α)·slope`), `pred.infeasibility = a_max·α·θ_c`, and the acceptance test gets the absolute step `a_max·α` (IG:1278-1287). The switching and Armijo tests read only `pred.objective` (IG:2202-2245); `pred.infeasibility` is dead for the filter and the funnel. [R] | IG:915-950, 1157-1215, 1278-1287, 2202-2245 | yes: **UNIT** on `generic_line_search` with a scripted acceptance double | `TestIn` (`predF`, the step length); `switching` |
| TE-7 · CHANGED | **Restoration seams are inside the oracle.** While restoration is active the objective scale passed is 0 (IS:5481-5484) and the seam adds the restoration objective (IG:846-851). While nested, the elastic pairs move at `α·primal_fraction` (IG:844-845, the fraction recorded at IG:1060-1064 and scaled by the cap at IS:5570-5573): `ptest` carries the elastic trial objective, `btest` the elastic log-barrier (IG:879-881), and θ the elastic shift `‖c + n − p‖₁` (IG:882-888). The current θ is the same measure at α = 0 (TE-6), so nested trial and current θ are comparable. The model takes the returned triple as is. [R] | IS:5481-5484, 5570-5573; IG:844-851, 879-888, 1060-1064 | yes: **TRACE @ IG:890**: `restoration active/nested`, `primal_fraction` beside `θ_t` | none in P1 (F-5 and F-6 are HELD-phase consumers) |
| TE-8 · RE-ANCHORED | **Frame.** The trial evaluation writes only `XSL2`, `RHS2`, the two restoration shift scratch vectors, `ctx.declaration_primals_scratch_` and the eval-error log (and, under `ipm.slack_reset_rule = 1` only, `XSL2`'s slack block). It does not write `XSL`, `DXSL`, `RHS`, μ, the acceptance state, the watchdog, the soft counter, the restoration strategy or the slack relaxation vector. [I: read of IG:813-891, 1242-1248; the NLP `assemble` body is user code, opaque] | IG:813-891, 1242-1248 | yes: **ASSERT**: snapshot the listed fields at IG:1241, compare at IG:1249 | every ladder lemma (the acceptance state is threaded only through `accTest`) |
| TE-9 · CHANGED | **SOC's constraint evaluation.** `eval_trial_constraints` evaluates objective and constraints at `XSL + α·dir`, screens both (throws on non-finite), and completes the inequality rows by the iteration's slack rule (under rule 2: `g + s − r`, no reset; IG:1616-1619). No correction runs inside a nested phase (IG:1653-1654), so no elastic shift arises. A throw is absorbed with one log entry: at the seed (α = 1 on the FTB-scaled `DXSL`, the first trial's point) the procedure returns `kAcceptAsIs` and the main ladder continues at rung 1; at an accumulation (α = 1 on the FTB-scaled `dsoc`, the tested corrected point) it ends the correction loop. [R] | IG:1589-1620, 1653-1654, 1696-1705, 1820-1827 | yes: **TRACE @ IG:1699, 1824** | `ChainAns.socSeedOk`, `SocCorr.dir … accumOk`; `socGo` |
| TE-10 · CHANGED | **Soft trial.** Under the key the pre-stage first rescales `DXSL` to one step length `β = min(alphap, alphad)` and sets `alphap = alphad = β` (IS:2228-2235; FSR:29-56). It returns `true` iff the trial `XSL + DXSL` evaluates, screens finite (objective, gradient, RHS) and `trial_pd ≤ (1 − 10⁻⁴)·curr_pd`, where both are the ℓ1 primal-dual error (IS:2188-2213), the trial's taken with the bound multipliers `z + β·dz` (IS:2303-2314). `curr_pd = 0` no longer short-circuits: the trial is evaluated and tested (IS:2262). An `EvaluationError` or a non-finite screen returns `false` with one log entry. μ here is `eval_mu` (IS:6035): a known defect at `d1b883faf` (should be `step_mu`), fix pending; this row records the code as it is. [R] | IS:2188-2320, 6035; FSR:23, 29-56 | yes: **UNIT**; **TRACE @ IS:2319**: `β`, `curr_pd`, `trial_pd` | `DispIn.softReduced`; design correction 8 (obsolete under the key) |
| TE-11 · RE-ANCHORED | **Totality.** For every input the evaluation returns `uneval` or a judged triple, or throws a non-`EvaluationError` exception, which leaves the model. [I] | IG:83-90, 1242-1248 | **NOT ASSERTABLE**: a statement about every input, needed only so `trialEv` is not vacuous; the P1 consistency model exhibits witnesses | rule 5 consistency model |
| TE-12 · RE-ANCHORED | **The eval-error window.** The delta `eval_error_log_.count_ − eval_errs_before` read at IS:5825 counts exactly the absorbed failures of this iteration's main ladder, including the SOC seed, single trials and accumulations it runs after its first trial. The rollback's log entry (IS:3936) precedes the snapshot (IS:5495); the soft trial's entries (IS:2286, 2293) are made only on the `kSoftFeasibilityStep` arm, which never reaches IS:5825. Extended backtracking is inert under the key (IG:1866-1867). [R: the record sites are IG:1246, 1699, 1824 (generic) and IS:2286, 2293, 3936, by grep; IG:306, 398, 466 are the classic ladders, out of P1] | IS:3936, 5495, 5825; IG:1246, 1699, 1824; IS:2286, 2293 | yes: **ASSERT @ IS:5825**: the delta equals the sum of the per-rung TRACE deltas (TE-2) plus the SOC seed/accumulation TRACE (TE-9) | the dispatch's un-evaluable arm; its v0.2.0 consumers `fallback_commit_no_uneval`, `exhaust_commit_tested_rejected` have no commit to read under the key (design correction 1 obsolete) |

- **TE-5 · OBSOLETE.** Under `ipm.slack_reset_rule = 2` there is no trial slack reset: the
  completion writes only the residual (BM:89-95) and the trial slack is `s + α·ds` (IG:823,
  866-867). Replacement: TE-4; the tested-vs-committed relation is `commit_conform` in
  `notes/ipm-driver-v021-statements.md` (c) (proved, UNREVIEWED), with the commit at IS:6370 and the
  post-commit relaxation at IS:6449-6458.

**Counts: 12 ids. Live rows 11 (10 assertable, 1 not assertable). By class: 0 unchanged,
5 re-anchored, 6 changed, 1 obsolete, 0 superseded.**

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
- **Agreement between the soft trial and rung 0.** They use different evaluators (`eval_nlp` with
  derivatives vs `assemble` of values), and under the key the soft trial is at the `β`-rescaled
  direction (TE-10), in general not rung 0's point; no row links them.
- **That the committed φ equals the tested φ.** After the commit, the κ_Σ clamp and the tiny-slack
  relaxation run (IS:6413-6458); θ is unchanged and φ does not increase over ℝ
  (`notes/ipm-driver-v021-statements.md` (c), UNREVIEWED), but no row here promises it.
- Dropped at this re-pin: "comparability of nested trial and current θ" (design F-5). At
  `d1b883faf` both are `‖c + n − p‖₁` (TE-6, TE-7).

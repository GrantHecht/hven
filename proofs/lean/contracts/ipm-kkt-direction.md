# Contract sheet: `Dir`, the KKT factorization, the step solve and the SOC back-solve (O-2/O-3)

Code pin `f6d11276a` (re-anchored 2026-12-17 from `d1b883faf`, itself re-pinned from `f651ed1f8`; per-row triage below; the re-anchor is recorded in `README.md`, IPM section). Status: P0,
REVIEWED 2026-12-17 (with P1). Abbreviations are in `README.md` (IPM section); the paths are
unchanged at `f6d11276a`. Also used here: BLS =
`include/hven/detail/ipm/globalization/backtracking_line_search.h`, IMPL =
`include/hven/detail/ipm/ipm_solver_impl.h`, REG = `include/hven/detail/core/experimental_registry.h`.

**Covered settings at `f6d11276a`.** As in `ipm-trial-evaluation.md`: `acceptance_mode ∈ {kFilter,
kFunnel}`, every experimental key at its resolved 0.2.1 default (REG:136-299; here in particular
`ipm.published_inertia_correction`, `ipm.step_residual_test`, `ipm.perturbed_pivot_curvature_test`,
`ipm.monotone_barrier`, `ipm.line_search_alpha_min`, `ipm.barrier_model_slope`); the other options
free. Row ids carry their class (UNCHANGED, RE-ANCHORED, CHANGED); OBSOLETE and SUPERSEDED rows are
one line each, after the table.

## Scope

As far as the ladder and the recovery dispatch branch on them:

- the inertia-correction ladder's outcome (`factor_impl`, IS:5004-5020) and the three guards that
  can re-run it after the step solve: the step-residual test, the dense step guard and the
  perturbed-pivot curvature test (IS:5340-5421);
- the step solve and its usability (`GoodStep`, IS:5340-5452);
- the transformations applied to the raw solution before the ladder (IS:5454-5485), the tiny-step
  test (IS:5563-5573) and the fraction-to-boundary pre-scale and step cap (IG:967-1068,
  1090-1096; IS:5574-5609);
- the SOC correction's back-solve on the live factorization (IG:1738-1780).

The PROBE predictor solve inside the classic governor (IG:1466-1511) belongs to `Gov` and does not
run under `ipm.monotone_barrier`. The inertia ladder's internals (Algorithm IC under
`ipm.published_inertia_correction`, Zfac cycling) are opaque.

## Lean signature (text)

```lean
inductive FacInfo | ok | numeric | hard            -- Eigen::Success / NumericalIssue / other

structure DirOut where
  stopped   : Bool       -- h_facs == kLadderStopped (token between ladder attempts)
  exhausted : Bool       -- kkt_exhausted, after the ladder and every guard re-run
  info      : FacInfo    -- after the inertia ladder and the guards' re-runs
  finite    : Bool       -- isfinite(DXSL.squaredNorm()) on info = ok
  dd        : ℝ          -- the ladder's slope on the FTB-scaled (capped) direction
  aMax      : ℝ          -- the FTB primal fraction (times the cap after a rollback)
  tiny      : Bool       -- the tiny-step test (IS:5566-5573)
  -- the direction itself is OPAQUE (TrialCtx); the ladder sees it only through TrialEv

-- The model's DispIn fields are read off DirOut:
--   noNum := info ≠ ok;  numeric := info = numeric;  finiteDir := finite;  exhausted := exhausted
def dirOracle (i : DirIn) (o : DirOut) : Prop := KD_1 i o ∧ … ∧ KD_12 i o
```

## C++ anchors (verified at `d1b883faf`, re-anchored to `f6d11276a`)

- Factorization + ladder outcome: IS:5004-5021. Stop between attempts: IS:5013-5019.
- No numerics: IS:5028-5032; step-residual guard IS:5344-5364; dense guard IS:5368-5392;
  curvature guard IS:5398-5420; Algorithm IC's `δ_w^last` IS:5425-5430; numeric/hard split
  IS:5442-5444; `DXSL := 0, α := 0` IS:5445-5448; `GoodStep` IS:5452.
- Pre-ladder transformations: far-slack IS:5458-5463; bound duals IS:5469-5472; nested elastics
  IS:5481-5485. Tiny-step test IS:5563-5573 (`kTinyStepTol`, AM:53).
- FTB: `max_primal_dual_step` IG:967-1068; guard and call IG:1090-1096; τ IS:5228, IMPL:1980-1984;
  `primal_step_fraction` BLS:25-29; capped path IS:5574-5595; plain path IS:5596-5606; no ladder on
  `!GoodStep` IS:5607-5609.
- Forced rejection on exhaustion: IS:5642-5643. Exhausted dispatch: IS:5758-5809.
- SOC back-solve: IG:1738-1780.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| KD-1 · CHANGED | **Outcome record.** One factorization episode per iteration yields `(stopped, exhausted, info)`. `exhausted` is also an out-parameter of each guard's re-run that can set it: the step-residual test (run only while `!exhausted`, IS:5344-5347), the dense step guard (dense arm, IS:5368-5371) and the perturbed-pivot curvature test (run only while `!noNum ∧ !exhausted`, IS:5398-5402). [R] | IS:5004-5021, 5340-5421 | yes: **TRACE @ IS:5452**: `exhausted`, `info`, `stopped`, and which guard re-ran | `DispIn.exhausted / noNum / numeric` |
| KD-2 · RE-ANCHORED | **Stop between ladder attempts.** `stopped` abandons the iteration (`honour_stop`, `break`) before any μ update or ladder. [R] | IS:5013-5019 | yes: **TRACE** (label `stopExit`, P2) | none in P1 (P2 `stopExit`) |
| KD-3 · CHANGED | **No numerics.** `noNum := info ≠ Success` after the inertia ladder (IS:5028), or after any of the three guards' re-runs (IS:5360-5363, 5388-5391, 5415-5419); `numeric := info = NumericalIssue`; otherwise the failure is a hard backend error. [R] | IS:5028, 5360-5363, 5388-5391, 5415-5419, 5442-5444 | yes: **UNIT/TRACE**: `info` against the split | dispatch arm A and `noDirHard` |
| KD-4 · CHANGED | **No numerics ⇒ no direction.** `DXSL := 0`, `α := 0`, `GoodStep := false`; no ladder and no chain run. If the inertia ladder already left no numerics (IS:5028), no governor update runs: only the barrier tail at the current μ, when `ic > 0 ∨ bounds` (IS:5195-5207; no μ-event, BG-1). If a **guard's re-run** set it, the governor had already run (IS:5136-5190): μ may have moved and a μ-event reset may have fired in this iteration (IS:5287-5290 precede the step solve at IS:5340). [R] | IS:5028, 5136-5207, 5287-5290, 5360-5363, 5388-5391, 5415-5419, 5445-5452, 5607-5609 | yes: **ASSERT @ IS:5452**: `kkt_no_numerics → !GoodStep && alpha == 0` | `dispatch`; `inertia_dispatch_alpha_zero`; design correction 10 |
| KD-5 · RE-ANCHORED | **Usability.** `GoodStep := ¬noNum ∧ isfinite(‖DXSL‖²)`. A non-finite direction runs no ladder (`Citer.h_facs := −1`) and ends DIVERGING at the loop tail (P2). [R] | IS:5452, 5607-5609, 6220 | yes: **TRACE @ IS:5452** | `DispIn.good`; `noDirNonfinite` |
| KD-6 · CHANGED | **Exhausted inertia with a usable step still runs the ladder.** On `exhausted ∧ GoodStep` the ladder runs in full, including its tiny-step exit and the second-order corrections after a rejected first trial (IG:1263-1270, 1313-1330), and its tests may register an accept in the acceptance state; then `Citer.accepted := false` (IS:5642-5643) and the dedicated dispatch runs instead of the chain (IS:5758). The step-residual and curvature guards are skipped on `exhausted` (IS:5344, 5399). [R] | IS:5344, 5399, 5574-5609, 5642-5643, 5758 | yes: **TRACE @ IS:5641**: the ladder's `accepted` before the force (not observable after IS:5643: FLAG in the labels file) | `phantom_register_breaks_membership`; `inertia_dispatch_alpha_zero`; design correction 2 |
| KD-7 · CHANGED | **FTB pre-scale (transcribed).** When `ic > 0 ∨ bounds ∨ nested-active`, the slack, bound-distance and (nested) elastic caps give `Smax`, `Lmax` at `τ = ctx.fraction_to_boundary_ = max(fraction_to_boundary, 1 − step_mu)` (IS:5228; IMPL:1980-1984; Waechter-Biegler 2006 (8)); the KKT blocks are scaled in place per `step_length_rule`; `alphap := Smax`, `alphad := Lmax`; the nested elastic fractions are recorded (IG:1060-1064); `ladder_primal_fraction_ := primal_step_fraction(alphap, alphad)` (IG:1093; BLS:25-29). The ladder runs on the scaled direction. Positivity of the scaled slacks along `α ∈ (0, 1]` is `IpmStepRules.ftb_keeps_positive` for τ ∈ (0, 1) (OCI:261 keeps `fraction_to_boundary` in (0, 1); in FP `fl(1 − μ) = 1` once `μ < 2^{−54}`, so τ = 1 is possible there). [R] | IG:967-1068, 1090-1096; IS:5228; IMPL:1980-1984; OCI:261 | yes: **UNIT** (IpmStepRules already covers the kernel); **TRACE @ IS:5228**: τ | TE-4 (`btest` finite over ℝ); `ladder` |
| KD-8 · CHANGED | **The capped path.** If `step_cap < 1`: FTB, then `DXSL *= step_cap`, `alphap *= step_cap`, `alphad *= step_cap`, `ladder_primal_fraction_` recomputed from the capped lengths, the nested elastic fractions scaled by the cap, then `run_acceptance_backtrack` without a second FTB (IS:5574-5595). Every ladder α is relative to the capped direction, and `a_max` includes the cap. This call bypasses `compute_step`, so `early_soc_alphap_` is null and **no second-order correction runs on a capped iteration** (IG:1106-1112, 1313-1314; the chain's SOC link returns `kAcceptAsIs` under the key, IG:1632-1633). The tiny-step test is taken before the cap (IS:5566-5573), so a tiny step on a capped iteration takes the capped first trial. [R] | IS:5566-5595; IG:1106-1112, 1313-1314, 1632-1633 | yes: **TRACE @ IS:5593**: `step_cap`, `a_max` | `CapS`; `commit_alpha_cases` (α relative to the capped main direction) |
| KD-9 · CHANGED | **SOC back-solve.** Each correction solves the **live** factorization once (`dsoc := −solve(rhs_soc)`); a non-finite `dsoc` ends the correction with `(false, +∞)`. Far-slack recovery, the bound-multiplier direction recomputed from `dsoc`'s unscaled `dx` at the step's μ (IG:1761-1764), and the FTB re-scale at the iteration's τ follow (IG:1775-1780). Corrections run only from `compute_step` (KD-8), never on a capped iteration and never inside a nested phase (IG:1654-1655). [R] | IG:1654-1655, 1738-1780 | yes: **TRACE @ IG:1748**: finiteness | `SocCorr.nonfiniteDir / dir`; design correction 6 (obsolete under the key) |
| KD-10 · RE-ANCHORED | **Opaque pre-ladder transformations.** The far-slack multiplier recovery, the bound-dual direction and the nested elastic recovery transform `DXSL` (or side state) before FTB; P1 sees their result only through `dd` and `TrialEv`. [R] | IS:5454-5485 | yes: **TRACE**: `DXSL` hash after IS:5485 | none in P1 (opacity row) |
| KD-11 · CHANGED | **The slope per direction.** The ladder computes `dd` for whatever direction it is handed: `barrier_model_slope` under `ipm.barrier_model_slope` (IG:915-950, 1177-1179), the directional derivative of the tested barrier objective (objective term, slack and bound barriers, and inside a nested phase the elastic terms at `primal_fraction`); the tests read `dd / a_max` per unit absolute step (IG:1211-1213). A SOC trial reads the original direction's first step `α_{k,0}` and slope instead (IG:1204-1210, 1723-1736). Extended backtracking is inert under the key (IG:1867-1868). [R] | IG:915-950, 1177-1216, 1723-1736, 1867-1868 | yes: **TRACE @ IG:1215**: `(context, dd, a_max, slope)` | `socGo`; the merged rule-8 row of `ipm-ls-termination-targets.md` (α_min on the absolute slope) |
| KD-12 · RE-ANCHORED | **Totality.** For every iteration the factorization episode yields an outcome record, or the solve throws (out of the model). [I] | IS:5004-5452 | **NOT ASSERTABLE**: a statement about every input; it keeps `dirOracle` non-vacuous | rule 5 consistency model |

**Counts: 12 ids. Live rows 12 (11 assertable, 1 not assertable). By class: 0 unchanged,
4 re-anchored, 8 changed, 0 obsolete, 0 superseded.**

## NOT promised (condition 4)

- **Correct inertia when `exhausted = false`.** That is the factorization's own claim; the model
  never relies on it. The curvature test (KD-1) adds a check, not a promise.
- **Descent** (`dd < 0`), or `pred.objective > 0` at any rung.
- **Solve accuracy** (`K·d = −r` to any tolerance), and finiteness of `DXSL` on `info = ok`. The
  step-residual test measures the residual; it promises no bound.
- **A usable SOC direction**, or that a correction reduces the violation.
- **Determinism** of the factorization (orderings, threads) or of the solve.
- **That `exhausted` and `info` are independent**, or any correlation between them.
- **That τ < 1 in floating point** (KD-7): `fl(1 − μ) = 1` once `μ < 2^{−54}`.
- Dropped at this re-pin: "that the cap bounds every committed step; SOC commits are not capped".
  Under the key no correction runs on a capped iteration (KD-8); the other capped-iteration commits
  (ladder, tiny, soft, watchdog) all use the capped direction.

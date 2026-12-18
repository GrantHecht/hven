# Contract sheet: the variable box and the step box (P3)

Code pin **`907091f84`** (the v0.2.1 release candidate; its SQP and QP code is byte-identical to
`69dd2182c`, the pin the P3 statements were drafted at, so every anchor reads the same at both).
Rows added 2026-12-17 with the P3 proofs; REVIEWED 2026-12-17. Abbreviations are in `README.md`. Review fix
round 2026-12-17: BX-1's anchors corrected (the driver builds through the seam, not through
`detail::build_subproblem`); BX-5 restated in ε-form; the engine halves (QP-3, EL-5, SOC-6) are
now relative at the engine tolerance `εQP`, so no commit is promised to be in the exact box.
Second review fix, 2026-12-17: the three engine halves share one form, the certificate's reading
at some magnitude `m ≥ ‖v‖∞` (under `hessian_mode = kLbfgsDamped` the engine solves the lifted
problem and its magnitude is the lifted primal's norm; both `hessian_mode` values are covered),
and `StepScale` bounds that magnitude by `S`.
Final review of the P3-P5 package: this sheet is REVIEWED 2026-12-18, with its riders applied
(BX-1's ASSERT made a tolerance check; the warm-start anchor of the NOT-promised list corrected).

## Scope

These rows belong to no single oracle. They give the box readings that the P1 model RECORDS
(`Ans.qctx`, `Ans.inBoxTol`, `Ans.b2`, `Ans.srX`) and the opaque clamp `Sig.clamp` their meaning,
through `BoxSig` (a structure beside `Sig`; `Sig`, `DState`, `Ans`, `Major` and `Oracles` are
unchanged) and the per-major conformance `BoxConform` (`GlobalizationProofs/SqpDriverBox.lean`).
They are consumed by P3 only (`notes/sqp-driver-p3p5-statements.md` §1). The engine halves of
the box (QP-3, EL-5, SOC-6, relative at `εQP`) stay on their own sheets; the named hypotheses
`StepScale` (the certificate's scale, at the magnitude it used, is at most `S`) and `EngineExactBox` (the engines are exact,
NOT a code fact) are in `SqpDriverBox.lean`.

## Lean signature (text; the compiled forms are in `SqpDriverBox.lean`)

```lean
structure BoxSig (σ : Sig) where
  lb ub : Fin σ.n → EReal               -- seam.lower()/upper(), the effective box (AES:28-30)
  hlu : ∀ i, lb i ≤ ub i
  lo up : σ.QpCtx → Fin σ.n → EReal     -- qp.lower/qp.upper of a built subproblem
def BuildBox (B : BoxSig σ) (ctx : σ.QpCtx) (x : Vec σ.n) : Prop :=        -- BX-1
  ∀ i, B.lb i ≤ (x i : EReal) + B.lo ctx i ∧ (x i : EReal) + B.up ctx i ≤ B.ub i
def ClampSpec (B : BoxSig σ) : Prop := ∀ x, InBoxε B 0 (σ.clamp x)          -- BX-3
structure BoxConform (B : BoxSig σ) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  build : BuildBox B a.qctx (buildState (preludeState cfg s a) a).x                       -- BX-1
  inBoxTol : a.inBoxTol = true → ∀ v, a.qs.p = some v → InStep B a.qctx cfg.feasTol v       -- BX-2
  b2 : ∀ x ev, a.b2 = some (x, ev) → x = σ.clamp (preludeState cfg s a).x                   -- BX-4
  sr : ∀ ε v, 0 ≤ ε → (qsE a).p = some v → InBoxε B ε ((dispS cfg s a).x + v) →
    InBoxε B ε a.srX                                                                       -- BX-5
```

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| BX-1 | **The step box is the box shifted by the build point.** `BoxConform.build`: the context a major routes on was built at the post-build point `x`, and `lb ≤ x + lo`, `x + up ≤ ub` componentwise. The build sets `qp.lower = lower_ - x`, `qp.upper = upper_ - x` (equality over ℝ) in `seam.build_subproblem` (AES:837-838, called at S:13466) and in `seam.build_subproblem_without_hessian` (AES:886-887, the quasi-Newton builder, called at S:7212 and S:13475); `detail::build_subproblem` (S:1203-1233) is not called by the driver (re-anchored 2026-12-17). The caller step limit only tightens them, and B2 rebuilds after its clamp; every other move of `x` marks the subproblem stale. [R] | AES:837-838, 886-887; S:7212, 13466, 13475; S:7109-7116 (tightening); S:10325-10330 (B2 rebuild) | yes: **ASSERT @ S:10412** at FP-6's tolerance (2026-12-18; an exact comparison is expected to fail by ulps, FP-6): `qp.lower(i) + x(i) ≥ lb(i) - 16·ε·max(1, |lb(i)|, ‖x‖∞)` and `qp.upper(i) + x(i) ≤ ub(i) + 16·ε·max(1, |ub(i)|, ‖x‖∞)` componentwise, `ε` the double epsilon, for finite bounds (the exact equality holds over ℝ; the ulp-level residual is FP-6) | `step_lands`, `accept_inBox`, `accept_inBox_exact`, `failureStep_inBoxTol`, `xT_inBox` (`SqpDriverBox`) |
| BX-2 | **The recorded `inBoxTol` bit is `retryable`'s box conjunct.** `BoxConform.inBoxTol`: `inBoxTol = true` means every coordinate of the answer's step lies in the step box widened by `common.feasibility_tol`. This opens QP-5's last conjunct. [R] transcription | S:1327-1331, called with `opts_.common.feasibility_tol` at S:11378 | yes: **UNIT** on `qp_failure_is_retryable` (exists, QP-5: the boundary at exactly `± feasTol`) | `failureStep_inBoxTol`; `exact_box_refuted_at_F1` |
| BX-3 | **The clamp lands in the box.** `ClampSpec`: `σ.clamp x = x.cwiseMax(lower).cwiseMin(upper)` lies in `[lb, ub]` (with `lb ≤ ub`). Used by B2 and by E2's candidate. Exact in IEEE arithmetic: `max` and `min` do not round. [R] | S:10317 (B2); S:11154-11163 (E2 candidate) | yes: **ASSERT @ S:10318** and **@ S:11160**: the clamped vector lies in `[seam.lower(), seam.upper()]` componentwise | `build_inv`, `runMajor_box` (E2 candidate) |
| BX-4 | **B2's point is the clamp of the post-prelude point.** `BoxConform.b2`: when B2 fires, `x := clamp(x)` at the post-prelude point. [R] | S:10314-10325 | yes: **TRACE @ S:10325**: the pre-B2 and post-B2 points; the replay recomputes the clamp | `build_inv` |
| BX-5 | **The slack reset keeps the ε-box when its base point is in it** (sub-driver only, experimental `restoration_slack_reset`; ε-form RESTATED 2026-12-17, since the base point is only `εQP`-close once QP-3 is relative). `BoxConform.sr`: `x_reset := x_trial`, then `reset_restoration_trial` rewrites only the slack block, to `max(0,·)/σ` with `σ ≥ 1`, and the wrapper's slack box is `[0, +∞)`. So for every `ε ≥ 0` an `x_trial` in the ε-box gives an `x_reset` in the ε-box (the x-block is unchanged; a slack `max(0,·)/σ ≥ 0 ≥ -ε`). [R] over ℝ; the slack block's `max(0,·)/σ ≥ 0` is exact in IEEE arithmetic | S:11883-11888; SER:453-476 (`reset_slacks`); SER:352-353 (slack box; `kRestorationSlackBound = +∞`) | yes: **ASSERT** after S:11888: `x_trial` in the ε-box → `x_reset` in the ε-box, at the run's tolerance | `xT_inBox` (A6), through `accept_inBox` |

**Counts: 5 rows. 5 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **The engines return steps inside the step box.** They certify a step to the engine tolerance,
  relative (QP-3, EL-5, SOC-6 at `εQP`); exactness is the named hypothesis `EngineExactBox`.
- **An accept commit lands in the exact box.** It lands within `εQP · S` of it (`accept_inBox`),
  in the exact box only under `EngineExactBox` (`accept_inBox_exact`). See the FINDING in
  `notes/sqp-driver-p3p5-statements.md` §1.12.
- **The step box is exact in floating point.** `fl(l − x)`, `fl(u − x)` round, so `fl(x + v)` can
  sit ulps beyond what the ℝ model says (FP-6).
- **A commit projects onto the box.** No commit projects (S:12337, 12359); B2 repairs only a point
  whose next subproblem is not finite (S:10314).
- **The start point is in the box.** It is the hypothesis `hx` of every run theorem (B5): a warm
  point is not projected (the solve start takes `x = warm_ingest ? warm.x : x0`, S:6091, after the
  `x0`-only projection S:4444-4470; anchor corrected 2026-12-18: S:4122 is the column-scaling
  rule), and `project_start_point = false` is legal.
- **The box is the declared box.** A declared bound beyond `common.infinite_bound` is not enforced
  (AES:28-30); every row is about the effective box.
- **The failure step stays in the exact box.** BX-2 widens the box by `feasTol`
  (`exact_box_refuted_at_F1`, RULE-LEVEL, not reproduced on an engine).

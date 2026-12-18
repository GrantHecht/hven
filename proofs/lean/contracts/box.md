# Contract sheet: the variable box and the step box (P3)

Code pin **`907091f84`** (the v0.2.1 release candidate; its SQP and QP code is byte-identical to
`69dd2182c`, the pin the P3 statements were drafted at, so every anchor reads the same at both).
Rows added 2026-12-17 with the P3 proofs; UNREVIEWED. Abbreviations are in `README.md`.

## Scope

These rows belong to no single oracle. They give the box readings that the P1 model RECORDS
(`Ans.qctx`, `Ans.inBoxTol`, `Ans.b2`, `Ans.srX`) and the opaque clamp `Sig.clamp` their meaning,
through `BoxSig` (a structure beside `Sig`; `Sig`, `DState`, `Ans`, `Major` and `Oracles` are
unchanged) and the per-major conformance `BoxConform` (`GlobalizationProofs/SqpDriverBox.lean`).
They are consumed by P3 only (`notes/sqp-driver-p3p5-statements.md` §1). The engine halves of
the box (QP-3, EL-5, SOC-6) stay on their own sheets.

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
  sr : ∀ v, (qsE a).p = some v → InBoxε B 0 ((dispS cfg s a).x + v) → InBoxε B 0 a.srX     -- BX-5
```

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| BX-1 | **The step box is the box shifted by the build point.** `BoxConform.build`: the context a major routes on was built at the post-build point `x`, and `lb ≤ x + lo`, `x + up ≤ ub` componentwise. The build sets `qp.lower = l - x`, `qp.upper = u - x` (equality over ℝ), the caller step limit only tightens them, and B2 rebuilds after its clamp; every other move of `x` marks the subproblem stale. [R] | S:1224-1229, AES:837-838; S:7109-7116 (tightening); S:10325-10330 (B2 rebuild) | yes: **ASSERT @ S:10412**: `qp.lower + x ≥ lb` and `qp.upper + x ≤ ub` componentwise, exact over ℝ; an ulp failure is FP-6 evidence | `step_lands`, `accept_inBox`, `failureStep_inBoxTol`, `xT_inBox` (`SqpDriverBox`) |
| BX-2 | **The recorded `inBoxTol` bit is `retryable`'s box conjunct.** `BoxConform.inBoxTol`: `inBoxTol = true` means every coordinate of the answer's step lies in the step box widened by `common.feasibility_tol`. This opens QP-5's last conjunct. [R] transcription | S:1327-1331, called with `opts_.common.feasibility_tol` at S:11378 | yes: **UNIT** on `qp_failure_is_retryable` (exists, QP-5: the boundary at exactly `± feasTol`) | `failureStep_inBoxTol`; `exact_box_refuted_at_F1` |
| BX-3 | **The clamp lands in the box.** `ClampSpec`: `σ.clamp x = x.cwiseMax(lower).cwiseMin(upper)` lies in `[lb, ub]` (with `lb ≤ ub`). Used by B2 and by E2's candidate. Exact in IEEE arithmetic: `max` and `min` do not round. [R] | S:10317 (B2); S:11154-11163 (E2 candidate) | yes: **ASSERT @ S:10318** and **@ S:11160**: the clamped vector lies in `[seam.lower(), seam.upper()]` componentwise | `build_inv`, `runMajor_box` (E2 candidate) |
| BX-4 | **B2's point is the clamp of the post-prelude point.** `BoxConform.b2`: when B2 fires, `x := clamp(x)` at the post-prelude point. [R] | S:10314-10325 | yes: **TRACE @ S:10325**: the pre-B2 and post-B2 points; the replay recomputes the clamp | `build_inv` |
| BX-5 | **The slack reset keeps the box when its base point is in it** (sub-driver only, experimental `restoration_slack_reset`). `BoxConform.sr`: `x_reset := x_trial`, then `reset_restoration_trial` rewrites only the slack block, to `max(0,·)/σ` with `σ ≥ 1`, and the wrapper's slack box is `[0, +∞)`. So an `x_trial` in the box gives an `x_reset` in the box. [R] over ℝ; the slack block's `max(0,·)/σ ≥ 0` is exact in IEEE arithmetic | S:11883-11888; SER:453-476 (`reset_slacks`); SER:352-353 (slack box; `kRestorationSlackBound = +∞`) | yes: **ASSERT** after S:11888: `x_trial` in the box → `x_reset` in the box | `xT_inBox` (A6), through `accept_inBox` |

**Counts: 5 rows. 5 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **The step box is exact in floating point.** `fl(l − x)`, `fl(u − x)` round, so `fl(x + v)` for
  a `v` at its bound can sit ulps outside `[l, u]` (FP-6). The ℝ model has no such gap.
- **A commit projects onto the box.** No commit projects (S:12359); B2 repairs only a point whose
  next subproblem is not finite (S:10314).
- **The start point is in the box.** It is the hypothesis `hx` of every run theorem (B5): a warm
  point is not projected (S:4122), and `project_start_point = false` is legal.
- **The box is the declared box.** A declared bound beyond `common.infinite_bound` is not enforced
  (AES:28-30); every row is about the effective box.
- **The failure step stays in the exact box.** BX-2 widens the box by `feasTol`
  (`exact_box_refuted_at_F1`, RULE-LEVEL, not reproduced on an engine).

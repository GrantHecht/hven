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

**Bounds re-pin to `af040ad00` (REVIEWED (statements) 2026-12-18; Parts A and B PROVED and their proofs reviewed 2026-12-18).** The rows marked so below are re-pinned to the final code pin `af040ad00` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`; final anchor pass done, README correction 40); every other row keeps pin `907091f84`. At `af040ad00` every driver-formed trial point is projected onto the box (BX-6), so every commit lands in the box EXACTLY and the engines' tolerance no longer carries the box; the NOT-promised list below is annotated accordingly.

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
| BX-1 | **The step box is the box shifted by the build point.** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: unchanged; consumed by `stepP_inStep`, `stepP_perturb` and `refused_retryable`, no longer by the commit theorems (BX-6). At `af040ad00` the build runs through `build_exact_subproblem` (S:13836-13838, `seam.build_subproblem`) or `build_qn_subproblem` (S:7290-7338, `seam.build_subproblem_without_hessian` S:7336), the caller step limit is `limit_subproblem_step` (S:7276), and B2 rebuilds at S:10486-10490. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* `BoxConform.build`: the context a major routes on was built at the post-build point `x`, and `lb ≤ x + lo`, `x + up ≤ ub` componentwise. The build sets `qp.lower = lower_ - x`, `qp.upper = upper_ - x` (equality over ℝ) in `seam.build_subproblem` (AES:837-838, called at S:13466) and in `seam.build_subproblem_without_hessian` (AES:886-887, the quasi-Newton builder, called at S:7212 and S:13475); `detail::build_subproblem` (S:1203-1233) is not called by the driver (re-anchored 2026-12-17). The caller step limit only tightens them, and B2 rebuilds after its clamp; every other move of `x` marks the subproblem stale. [R] | AES:837-838, 886-887; S:7212, 13466, 13475; S:7109-7116 (tightening); S:10325-10330 (B2 rebuild) | yes: **ASSERT @ S:10412** at FP-6's tolerance (2026-12-18; an exact comparison is expected to fail by ulps, FP-6): `qp.lower(i) + x(i) ≥ lb(i) - 16·ε·max(1, |lb(i)|, ‖x‖∞)` and `qp.upper(i) + x(i) ≤ ub(i) + 16·ε·max(1, |ub(i)|, ‖x‖∞)` componentwise, `ε` the double epsilon, for finite bounds (the exact equality holds over ℝ; the ulp-level residual is FP-6) | `step_lands`, `accept_inBox`, `accept_inBox_exact`, `failureStep_inBox_exact`, `xT_inBox` (`SqpDriverBox`) |
| BX-2 | **The recorded `inBoxTol` bit is `retryable`'s box conjunct.** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: read on the post-refusal answer (QP-5, QP-16) and both ways, `inBoxTol = true ↔` the box conjunct holds (`refused_retryable`); no longer consumed by the box chain, since the failure-step commit is a clamp (S:11657-11658). Anchors S:1314-1333; reads S:11651, 11717-11718. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* `BoxConform.inBoxTol`: `inBoxTol = true` means every coordinate of the answer's step lies in the step box widened by `common.feasibility_tol`. This opens QP-5's last conjunct. [R] transcription | S:1327-1331, called with `opts_.common.feasibility_tol` at S:11378 | yes: **UNIT** on `qp_failure_is_retryable` (exists, QP-5: the boundary at exactly `± feasTol`) | `failureStep_inBox_exact`; `exact_box_refuted_at_F1_v021` |
| BX-3 | **The clamp lands in the box.** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: also the clamps of the start point (S:4536-4539, 6168), the restoration hand-back (S:8340) and B2 (S:10475), and over ℝ `project_step_onto_box` (S:1400-1449; BX-6). Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* `ClampSpec`: `σ.clamp x = x.cwiseMax(lower).cwiseMin(upper)` lies in `[lb, ub]` (with `lb ≤ ub`). Used by B2 and by E2's candidate. Exact in IEEE arithmetic: `max` and `min` do not round. [R] | S:10317 (B2); S:11154-11163 (E2 candidate) | yes: **ASSERT @ S:10318** and **@ S:11160**: the clamped vector lies in `[seam.lower(), seam.upper()]` componentwise | `build_inv`, `runMajor_box` (E2 candidate) |
| BX-3′ | **The clamp is coordinatewise** (REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18, pin `af040ad00`). `ClampExact B`: `σ.clamp y i = max (lb i) (min (y i) (ub i))`: every clamp the driver forms is `cwiseMax(lower).cwiseMin(upper)`, and `project_step_onto_box` clamps per coordinate. Needed where a fact about a single coordinate is read (`stepP_inStep`, `refused_retryable`); `ClampSpec` alone says only that the result lies in the box. [R] | S:4537, 6168, 8340, 10475; S:1417-1434 | yes: **UNIT** on `project_step_onto_box`: each output coordinate is the clamp of `x_i + p_i` onto `[lo_i, up_i]` over a grid including bounds at `±inf`, `lo = up`, and points on and off the box | `clamp_of_inBox`, `stepP_inStep`, `stepP_perturb`, `refused_retryable` (bounds re-pin) |
| BX-4 | **B2's point is the clamp of the post-prelude point.** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: S:10464-10498 (clamp S:10475). Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* `BoxConform.b2`: when B2 fires, `x := clamp(x)` at the post-prelude point. [R] | S:10314-10325 | yes: **TRACE @ S:10325**: the pre-B2 and post-B2 points; the replay recomputes the clamp | `build_inv` |
| BX-4′ | **B2 needs a point strictly outside the box** (REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18, pin `af040ad00`). `BoxConform.b2out`: when B2 fires, the post-prelude `x` is not in the exact box: `outside_box_by_rounding` counts only a coordinate strictly outside (S:3133) and returns `outside` (S:3141-3143). [R] | S:10472-10473; S:3125-3144 | yes: **ASSERT @ S:10474**: some coordinate of `st.x` lies strictly outside `[seam.lower(), seam.upper()]` | `b2_none_of_boxInv`, `rgB2_reach` (Rg-B2 along every run from an in-box start) |
| BX-5 | **The slack reset keeps the ε-box when its base point is in it** *(Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: restated on the main trial point `xTrialB σ a.zeroed x v`, the projected trial in the wrapper's box, in place of `x + v`; at `af040ad00`: `x_reset := x_trial` S:12218, `reset_restoration_trial` S:12220, installed S:12252. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.)* (sub-driver only, experimental `restoration_slack_reset`; ε-form RESTATED 2026-12-17, since the base point is only `εQP`-close once QP-3 is relative). `BoxConform.sr`: `x_reset := x_trial`, then `reset_restoration_trial` rewrites only the slack block, to `max(0,·)/σ` with `σ ≥ 1`, and the wrapper's slack box is `[0, +∞)`. So for every `ε ≥ 0` an `x_trial` in the ε-box gives an `x_reset` in the ε-box (the x-block is unchanged; a slack `max(0,·)/σ ≥ 0 ≥ -ε`). [R] over ℝ; the slack block's `max(0,·)/σ ≥ 0` is exact in IEEE arithmetic | S:11883-11888; SER:453-476 (`reset_slacks`); SER:352-353 (slack box; `kRestorationSlackBound = +∞`) | yes: **ASSERT** after S:11888: `x_trial` in the ε-box → `x_reset` in the ε-box, at the run's tolerance | `xT_inBox` (A6), through `accept_inBox` |
| BX-6 | **Every committed point lies on the box** (REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18, pin `af040ad00`; restated in the fix round after the statement review, rider 4: the row read "each trial point lies in `[lb, ub]` exactly", which needs finite inputs). The main and E3 trial is `x_trial = project_step_onto_box(x, lower, upper, p)` (S:11874), or `x` itself when the zeroing rule fires (S:11883; QP-17); the SOC trial is projected around `x` (S:12147-12148); the failure-step trial is the projection of the raw step (S:11657-11658). Over ℝ each is `σ.clamp (x + v)` (`xTrialB`). **Every committed point lies in `[lb, ub]` exactly in IEEE**, and so does every trial point formed from a finite `x` and a finite step: a clamped coordinate is set to the bound, an unclamped one that rounds past it is snapped to it (S:1430-1435). Every step the projection receives is finite: the main and elastic answers pass the optimal-answer guard (S:11061; S:2269, 2287), the SOC answer passes it before its status check (S:12066), and the failure step is `retryable`, hence sized and finite (S:1314-1333); a trial formed from non-finite input is never committed (the judge's finite guard rejects it). The point and its evaluation are what the commit installs (S:12669, 12691). [R]; the gap between `x_trial − x` and the recorded step is half an ulp of `bound − x_i` per clamped coordinate (B-G1) | S:1400-1449; 1314-1333, 2269, 2287, 11061, 12066; 11657-11658, 11871-11888, 12143-12152, 12668-12712 | yes: **ASSERT @ S:11888, 11662, 12152**: the trial point lies in `[seam.lower(), seam.upper()]` exactly (bitwise comparisons) when it is formed from finite inputs; **ASSERT** at the commit (S:12669, 12691): the committed point does | `commitPoint_shape`, `accept_inBox`, `accept_inBox_exact`, `xT_inBox`, `failureStep_inBox_exact`, `box_reach_exact`, `h_eq_full_reach` (bounds re-pin Part B) |
| BX-7 | **The judged step is the projected step** (REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18, pin `af040ad00`). The recorded `predT`, `predF1` and `predFl` are `predicted_decrease(qp, ·)` (or its quasi-Newton form) of the projected step, or of the zeroed step: main and E3 S:11894-11895, failure step S:11660-11661, routed floor exit S:11766-11767. The zero-step test reads the projected norm (S:11877, 11918-11920). [R] | S:11660-11661, 11766-11767, 11877, 11894-11895, 11918-11920 | yes: **TRACE @ S:11895, 11661, 11767**: the recorded `pred` and the step it was computed from; the replay recomputes `predicted_decrease` | `mainCtx`, `F1gate`, `f1Ctx`, the routed floor exit, `ConformAt` (bounds re-pin Part B) |
| BX-8 | **The recorded `predT` is not finite when the routed answer has no step** (REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18; added in the fix round after the statement review, B3), pin `af040ad00`). `AnsOk`'s last clause: on the optimal branch, `(qsV cfg s a).p = none → a.predT.fin = none`. A recording convention: `pred_df` (S:11894-11895) is computed only on a sized, finite step, since the projection block runs on the optimal branch after the optimal-answer guard (S:11061 for the main answer; S:2269, 2287 for the elastic one), which demotes a missized or non-finite optimal answer to a failed subproblem. It replaces QP-14 (the raw `pred`) as the premise of `accept_has_step`. [R] | S:11061, 2269, 2287, 11871-11895 | yes: **ASSERT @ S:11894**: `mj.qs.x` has size `n` and is finite where `pred_df` is computed | `qsE_pred_none`, `accept_has_step` (bounds re-pin Part B) |

**Counts: 10 rows. 10 assertable, 0 not assertable.** (BX-3′, BX-4′, BX-6 and BX-7 added UNREVIEWED (bounds re-pin statements, 2026-12-18), BX-8 in its fix round; they were 5 and 5.)

## NOT promised (condition 4)

- **The engines return steps inside the step box.** They certify a step to the engine tolerance,
  relative (QP-3, EL-5, SOC-6 at `εQP`); exactness is the named hypothesis `EngineExactBox`.
- *(REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18, pin `af040ad00`: at `af040ad00` three items below no longer hold of the code, "An accept commit lands in the exact box", "A commit projects onto the box" and "The failure step stays in the exact box": every trial is projected (BX-6) and every commit lands in the exact box (`accept_inBox_exact`, `failureStep_inBox_exact`). They are kept as the record of `907091f84`. "The engines return steps inside the step box" and "The step box is exact in floating point" still hold as NOT promised.)*
- **An accept commit lands in the exact box.** It lands within `εQP · S` of it (`accept_inBox`),
  in the exact box only under `EngineExactBox` (`accept_inBox_exact`). See the FINDING in
  `notes/sqp-driver-p3p5-statements.md` §1.12.
- **The step box is exact in floating point.** `fl(l − x)`, `fl(u − x)` round, so `fl(x + v)` can
  sit ulps beyond what the ℝ model says (FP-6).
- **A commit projects onto the box.** No commit projects (S:12337, 12359); B2 repairs only a point
  whose next subproblem is not finite (S:10314).
- **The start point is in the box.** *(REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18, pin `af040ad00`: at `af040ad00` the warm `x` is clamped too under `project_start_point`, S:6161-6169, default `true`, SOPT:883; with it off a start left off the box is accepted, gap B-G4.)* It is the hypothesis `hx` of every run theorem (B5): a warm
  point is not projected (the solve start takes `x = warm_ingest ? warm.x : x0`, S:6091, after the
  `x0`-only projection S:4444-4470; anchor corrected 2026-12-18: S:4122 is the column-scaling
  rule), and `project_start_point = false` is legal.
- **The box is the declared box.** A declared bound beyond `common.infinite_bound` is not enforced
  (AES:28-30); every row is about the effective box.
- **The failure step stays in the exact box.** BX-2 widens the box by `feasTol`
  (`exact_box_refuted_at_F1_v021`, RULE-LEVEL, not reproduced on an engine).

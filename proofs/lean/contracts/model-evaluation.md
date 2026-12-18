# Contract sheet: `Ev`, model evaluations (finite or non-finite outcomes; EvaluationError)

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README correction 37 and "Independent review of the base sheets"). Abbreviations are in `README.md`.

**Bounds re-pin to `af040ad00` (UNREVIEWED (bounds re-pin statements, 2026-12-18)).** The rows marked so below are re-pinned to the final code pin `af040ad00` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`; final anchor pass done, README correction 40); every other row keeps pin `907091f84`. At `af040ad00` the trial points are projected (`box.md`, BX-6): the failure-step trial at the clamp (S:11662), the main trial at `xTrialB` (S:11888), the SOC trial at the projected point (S:12152).

## Scope

This oracle covers every call from the driver into the caller's model at the points `run_major`
and its commit arm reach:

- the trial values (`trial_values`, S:2965-2984), called at S:11383 (F1), S:11560 (main trial),
  S:11820 (SOC trial), S:10318 (B2) and, in the restoration sub-driver with
  `restoration_slack_reset` on, the slack-reset trial (`reset_restoration_trial` called at S:11888,
  which calls `trial_values` at S:13577; added 2026-12-18 at the review);
- the derivative refresh (`refresh_derivatives_at`, S:3002-3012) at the commit (S:12362), at SOC
  acceptance (S:11848), at B2 (S:10321), at the QN reject pair (S:11980) and at the restoration
  candidate (S:7526);
- the Hessian inside the subproblem build (`build_exact_subproblem`, S:13464-13475);
- the restoration's full evaluations (`trial_full`, S:2988-2996; S:7503, S:8199).

The model abstracts one evaluation as `Vals` (design §1.2): `f`, `h`, the finiteness flag and the
opaque derivative bundle. The QP oracle reads the bundle through `QpCtx`.

## Lean signature (text, not compiled)

```lean
structure Vals where
  f        : ℝ∞ₙ           -- the objective, with NaN/±∞ representable (see FP-15); `none` = NaN
  h        : ℝ∞ₙ           -- constraint_violation_l1 of the returned rows (EV-4)
  finite   : Bool           -- ev.all_finite (values; after a refresh also the gradient)
  bundle   : Bundle         -- the opaque derivative bundle (gradient, Jacobians); read through QpCtx

inductive EvKind | values | refresh | full

-- One evaluation. A throw of anything but EvaluationError is the exception terminal, not an output.
def evOracle : EvKind → Point → (Vals ⊕ Exception) → Prop
```

Aligned with `GlobalizationProofs/SqpDriver.lean` 2026-12-18 (review): `Vals` has `f`, `h`,
`finite` and the opaque `bundle`; there is no `jacFin` field (the Jacobian finiteness the
restoration start choice reads, EV-7, is inside the `Resto` oracle and is not a `Vals` field).
`EvKind` has `values`, `refresh` and `full`; there is no `hessianBuild` kind: the Hessian inside
the subproblem build (EV-5) reaches the model only through the `build` oracle. The Lean relation
is `Oracles.ev : EvKind → Vec n → Vals → Prop`; the exception arm is outside the model (README,
"Exception unwinding is out of scope").

## C++ anchors (verified at `907091f84`)

`eval_nlp` S:559-614; `eval_nlp_values` S:616-640; `constraint_violation_l1` S:678-692;
`unevaluable_bundle` S:2934-2945; `trial_values` S:2965-2984; `trial_full` S:2988-2996;
`refresh_derivatives_at` S:3002-3012; `build_exact_subproblem` S:13464-13475.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| EV-1 | **Trial values never throw `EvaluationError`.** `trial_values` catches it and returns `unevaluable_bundle`: `f`, `cE`, `cI` and the gradient all NaN, `all_finite = false`. [R] | S:2965-2984, 2934-2945 | yes: **UNIT** on a model whose `eval_values` throws: the result has `!all_finite` and `isnan(f)` | the totality of every trial evaluation in `runMajor` (F1, main trial, SOC, B2) |
| EV-2 | **A non-finite trial reaches the judge as non-finite.** `trial_values` returning `!all_finite` forces `f := NaN` (S:2968-2977; a caught `EvaluationError` returns `unevaluable_bundle`, `f` NaN, S:2980-2982), so `StepContext` is non-finite and `judge` returns `kReject` with cause `kNonFinite` (FC:51-55). A `-∞` inequality row (whose `h` contribution is 0) therefore cannot be accepted on `f` alone. [R] **Values evaluations only** (corrected 2026-12-18, README correction 37): a refresh with a non-finite gradient leaves `f` finite (AES:772); a refresh that throws sets `grad := NaN` and `all_finite := false` and leaves `f` (S:3008-3009); `trial_full` (S:2988-2996) forces nothing. The Lean row `EV_2` is restricted to `k = .values` accordingly. | S:2968-2977, 2980-2982; FC:51-55 | yes: **ASSERT @ S:11561**: `!mj.ev_trial.all_finite → std::isnan(mj.ev_trial.f)` (same check at S:11384 and S:11821) | X1 reachability from non-finite trials; design statement "the driver never steps onto a NaN" (S:9616-9624 comment) |
| EV-3 | **`finite` is exactly the conjunction of finiteness.** The driver evaluates through the seam. For values: `all_finite ↔ isfinite f ∧ cE finite ∧ cI finite` (AES:733-747). A refresh additionally ANDs the gradient (AES:772). A derivative-refresh `EvaluationError` sets `grad := NaN` and `all_finite := false` (S:3002-3012). The NlpModel-level twins at S:616-642 and S:559-614 are what the restoration's `resto_base` evaluations use (S:8162, 8341). [R] | AES:733-747, 772; S:3002-3012 | yes: **UNIT** on `AssemblyEvalSeam::eval_nlp_values`/`refresh_derivatives` and `refresh_derivatives_at`, with injected NaN and throws | N1/T1 (a non-finite gradient after a commit surfaces as `¬kkt.finite` at the next measure; KM-2) |
| EV-4 | **`h` is the NaN-propagating l1 measure.** `h = Σ|cE_i| + Σ_{cI_j > 0 ∨ isnan cI_j} cI_j`, summed in index order (S:678-692). A NaN row is never dropped. Bounds are **not** included. [R] | S:678-692 | yes: **UNIT** (NaN in `cI`, `-∞` in `cI`, mixed signs) | `hOld` (S:9372), `ctx.h_new` (S:11565), the F1 gate, the restoration `h_r` and `h_entry` (S:8516, 7496), and every funnel lemma lifted from `SqpRetraction` |
| EV-5 | **Hessian `EvaluationError`.** In the main driver at the start point (`!is_restoration_sub_driver_ ∧ at_start`), the exception propagates, giving the exception terminal. Everywhere else the subproblem is built without a Hessian, with a NaN Hessian (S:13475-13476). The NaN then makes `subproblem_data_finite` false, which leads to T5, N2 or T6. [R] | S:13464-13475, 3047-3050 | yes: **UNIT** with a model whose Hessian throws at x0 (expects the exception) and at a later iterate (expects T5, N2 or T6 by label) | exception leaf; T5/N2/T6 guards |
| EV-6 | **Other exceptions propagate.** A model throw that is not `EvaluationError` (or a size-check `invalid_argument`, S:561-611, 618-631) is not caught on these paths. It ends the solve through `InterruptedSolveRecorder` (S:12113-12123). [R] for the catch clauses, [I] that no outer frame catches. | S:2965-2996, 12113-12123 | yes: **UNIT** with a model throwing `std::runtime_error` in `eval_values` mid-solve: the result status is `kInterrupted` via `record_interrupted_solve` | exception leaf |
| EV-7 | **The restoration start candidate is evaluated, not trusted.** A candidate is taken only if its evaluation is finite, its Jacobian is finite and `h(cand) < h(entry)`, both in caller scale (S:7494-7549). [R] | S:7494-7549 | yes: **TRACE @ S:7547**: `restoration_seed_used`, with `h(cand)` and `h_entry` | R-level start choice (inside the `Resto` oracle) |
| EV-8 | **The commit's values are the judged values.** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), UNREVIEWED (bounds re-pin statements, 2026-12-18): unchanged in content; on a zeroing (QP-17) the trial is `x` itself, evaluated afresh (S:11888) and refreshed at the commit (S:12691-12694), so the committed bundle is a NEW evaluation at the old point (EV-10). Direct branch S:12679-12712, SOC branch S:12668-12678. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* On commit the trial bundle `ev_trial` (or `ev_soc`) becomes `st.ev` after a derivative refresh. The refresh "deliberately does not re-evaluate the values" (AES:769-770), so `f`, `cE` and `cI` are unchanged and `h(x_{k+1})` equals the `ctx.h_new` that was judged. [R] | S:12336-12364; AES:757-773 | yes: **ASSERT @ S:12365**: `constraint_violation_l1(st.ev) == mj.ctx.h_new` (bitwise; holds by construction). This site is inside the direct branch and misses the SOC commit (S:12338); the re-anchored **P4-EV-8 @ S:12381** (row EV-8 (opened) below) covers both branches and supersedes it (cross-reference added 2026-12-18) | funnel-state lemmas over commits (A1/A2/A3 width updates read `h_new`); SqpZeroStep `hs` |
| EV-9 | **Nondeterminism of the model is admitted.** The relation allows a different `Vals` on each call at the same point. The driver re-evaluates the same point only at B2 (a different point, clamped) and at restoration read-back, so no model lemma may assume repeatability. [I] | — | **NOT ASSERTABLE**: it is a permission, not a postcondition. Recorded so that P1 does not introduce a function `Ev : Point → Vals`. | P1 signature choice (relation, not function) |
| EV-10 | **Repeatability for the convergence test (a named hypothesis, NOT a code fact)** (UNREVIEWED (bounds re-pin statements, 2026-12-18), pin `af040ad00`; expected to change within v0.2.2). `EvRep σ x e e'`: two evaluations at the same point give bundles the convergence test `σ.CT` (KM-7) reads alike. EV-9 admits a different `Vals` at each call, so this is [Hyp]. It is needed only where the probe's verdict, taken on the bundle held at `x` (S:13816), is carried to the next major, whose bundle is the zero commit's re-evaluation at the same `x` (S:11888, 12694). It holds for every model whose values-only and full evaluation paths agree at a point. [Hyp] | S:11888, 12694 vs S:13816 | yes, per instance: **TRACE** at the probe-route zero commit (S:11885) and at the next major's test (S:10178): `CT` at the committed prices on both bundles; a difference is a counterexample on that run (the universal row is not decidable) | `passZero_next_converged` (bounds re-pin Part C) |
| EV-4 (opened) | **Every stored `h` is nonnegative** (pin `907091f84`; EV-4 opened for P4, added 2026-12-18; REVIEWED 2026-12-18). EV-4's measure at the pin is `constraint_violation_l1` at S:678-692 (the `ef0cc6796` lines S:655-669; the body is unchanged): `Σ|cE_i|` plus `cI_j` for `cI_j > 0 ∨ isnan cI_j`, so every addend is `≥ 0` or NaN, and a finite `h` is `≥ 0`. It holds for every evaluation a major reads: the main trial (`mj.ctx.h_new`, S:11565), the failure-step trial (S:11384), the SOC trial (S:11830), the slack-reset trial (S:11893), the committed bundle and the B2 clamp's evaluation (S:10318). Lean: `RefConform.hnn` (`SqpDriverSr2`): for each `Vals` among a major's answers (`evT`, `evF1`, `socA.ev`, `srEv`, `evC`, the B2 evaluation), a finite `h` is `≥ 0`; with RS-22 it gives the state invariant `HNN` (`hnn_step`). [R] | S:678-692; S:10318, 11384, 11565, 11830, 11893 | yes: **UNIT @ S:678-692** (EV-4's unit test, re-anchored): also check that every finite result is `>= 0`. No ASSERT is needed: nonnegativity holds by construction (worklist P4-EV-4) | `RefConform.hnn` → `HNN`, `hnn_step` (P4); through `MajorRef`/`UMajorRef`, every P4 and P5 run theorem (`sr2_*`, `extract_prefix`, `regime5_*`, `sr2_zero_dichotomy`, `extract_hvenCritRun`) |
| EV-8 (opened) | **The commit's `f` and `h` are the judged ones, on the direct, SOC and failure-step commits** (pin `907091f84`; EV-8 opened for P4, added 2026-12-18; REVIEWED 2026-12-18). The direct accept installs `mj.ev_trial` after `refresh_derivatives_at` (S:12359-12364). The refresh writes only the gradient, the Jacobians and `all_finite` (S:3002-3011; AES:757-773, which "deliberately does not re-evaluate the values", AES:769-770), and the judged context has `f_new = mj.ev_trial.f`, `h_new = constraint_violation_l1(mj.ev_trial)` (S:11563, 11565). A promoted SOC installs `mj.ev_soc` (S:12338), refreshed in place at the promotion (S:11848), with `mj.ctx = soc_ctx` (S:11840), `soc_ctx.f_new = mj.ev_soc.f` and `soc_ctx.h_new = constraint_violation_l1(mj.ev_soc)` (S:11828, 11830). The failure step evaluates `mj.ev_trial` at S:11383, judges it with `f_new = mj.ev_trial.f` and `h_new = constraint_violation_l1(mj.ev_trial)` (S:11384, 11390, 11392), and commits it through the direct branch (S:12359-12364). Lean: `RefConform.commitEv` (on `Popt`, the commit's `evC` has the `f` and `h` of `(vOut …).ctx`) and `RefConform.failEv` (on `Pfail ∧ F1g`, `evC` has `evF1`'s `f` and `h`). [R] | S:11383-11392, 11563-11565, 11828-11848, 12336-12380; S:3002-3011; AES:757-773 | yes: **ASSERT @ S:12381** (after the commit's branch closes at S:12380, so it is reached on both the SOC branch, S:12338, and the direct branch, S:12364): `constraint_violation_l1(st.ev) == mj.ctx.h_new` and `st.ev.f == mj.ctx.f_new`, bitwise (EV-8's ASSERT re-anchored, with `f` added; worklist P4-EV-8) | `RefConform.commitEv`, `.failEv` (`SqpDriverSr2`): the reference-step reading of A1, A2, A3 and F1 commits in `sr2_major`; through `MajorRef`/`UMajorRef`, every P4 and P5 run theorem |

**Counts: 10 rows. 9 assertable, 1 not assertable.** (EV-10 added UNREVIEWED (bounds re-pin statements, 2026-12-18); they were 9 and 8.)

The two opened rows (2026-12-18) are EV-4 and EV-8 read at pin `907091f84` in the stronger form
P4 consumes. They are the same rows, not new ones, so the counts do not change. The EV-4 and EV-8
rows above are the forms the P1/P2 model consumes. Notes: `notes/sqp-driver-p3p5-statements.md`
§2.2.

## NOT promised (condition 4)

- **Finiteness at any point**, including points that are feasible, inside the box or near an
  accepted iterate. The model may return non-finite values anywhere.
- **Repeatability** (EV-9). `Ev` is not a function of `x`.
- **Continuity or smoothness** of `f`, `c` or `h`. No Lipschitz constant and no Taylor remainder
  is assumed. Analysis theorems (criticality, the funnel rate) carry those as their own
  hypotheses.
- **Agreement between `trial_values` and `eval_nlp`** at the same point. They are different
  callbacks of the caller's model.
- **"A non-finite gradient can only occur at the start point".** The S:9616-9624 comment says
  this, but the rollback exists precisely because an accepted trial can have a non-finite gradient
  (S:9549-9564).
- **`h` includes the box.** It does not (EV-4). FH:207-215's claim that every driver iterate
  satisfies the bounds "by construction" is false at F1 and up to ulps elsewhere (design finding 1;
  FP-6).

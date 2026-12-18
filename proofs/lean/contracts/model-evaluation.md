# Contract sheet: `Ev`, model evaluations (finite or non-finite outcomes; EvaluationError)

Code pin `f6d11276a` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). UNREVIEWED (P0). Abbreviations are in `README.md`.

## Scope

This oracle covers every call from the driver into the caller's model at the points `run_major`
and its commit arm reach:

- the trial values (`trial_values`, S:2965-2984), called at S:11383 (F1), S:11560 (main trial),
  S:11820 (SOC trial) and S:10318 (B2);
- the derivative refresh (`refresh_derivatives_at`, S:3002-3012) at the commit (S:12362), at SOC
  acceptance (S:11848), at B2 (S:10321), at the QN reject pair (S:11980) and at the restoration
  candidate (S:7526);
- the Hessian inside the subproblem build (`build_exact_subproblem`, S:13464-13475);
- the restoration's full evaluations (`trial_full`, S:2988-2996; S:7503, S:8199).

The model abstracts one evaluation as `Vals` (design §1.2): `f`, `h` and the finiteness flags. The
full derivative bundle is opaque, and the QP oracle reads it through `QpCtx`.

## Lean signature (text, not compiled)

```lean
structure Vals where
  f        : ℝ∞ₙ           -- the objective, with NaN/±∞ representable (see FP-15); `none` = NaN
  h        : ℝ∞ₙ           -- constraint_violation_l1 of the returned rows (EV-4)
  finite   : Bool           -- ev.all_finite (values; after a refresh also the gradient)
  jacFin   : Bool           -- jacobian_values_finite (read by restoration start choice / escapes)

inductive EvKind | values | refresh | hessianBuild | full

-- One evaluation. A throw of anything but EvaluationError is the exception terminal, not an output.
def evOracle : EvKind → Point → (Vals ⊕ Exception) → Prop
```

## C++ anchors (verified at `f6d11276a`)

`eval_nlp` S:559-614; `eval_nlp_values` S:616-640; `constraint_violation_l1` S:678-692;
`unevaluable_bundle` S:2934-2945; `trial_values` S:2965-2984; `trial_full` S:2988-2996;
`refresh_derivatives_at` S:3002-3012; `build_exact_subproblem` S:13464-13475.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| EV-1 | **Trial values never throw `EvaluationError`.** `trial_values` catches it and returns `unevaluable_bundle`: `f`, `cE`, `cI` and the gradient all NaN, `all_finite = false`. [R] | S:2965-2984, 2934-2945 | yes: **UNIT** on a model whose `eval_values` throws: the result has `!all_finite` and `isnan(f)` | the totality of every trial evaluation in `runMajor` (F1, main trial, SOC, B2) |
| EV-2 | **A non-finite trial reaches the judge as non-finite.** `trial_values` returning `!all_finite` forces `f := NaN` (S:2967-2977), so `StepContext` is non-finite and `judge` returns `kReject` with cause `kNonFinite` (FC:51-55). A `-∞` inequality row (whose `h` contribution is 0) therefore cannot be accepted on `f` alone. [R] | S:2967-2977; FC:51-55 | yes: **ASSERT @ S:11561**: `!mj.ev_trial.all_finite → std::isnan(mj.ev_trial.f)` (same check at S:11384 and S:11821) | X1 reachability from non-finite trials; design statement "the driver never steps onto a NaN" (S:9616-9624 comment) |
| EV-3 | **`finite` is exactly the conjunction of finiteness.** The driver evaluates through the seam. For values: `all_finite ↔ isfinite f ∧ cE finite ∧ cI finite` (AES:733-747). A refresh additionally ANDs the gradient (AES:772). A derivative-refresh `EvaluationError` sets `grad := NaN` and `all_finite := false` (S:3002-3012). The NlpModel-level twins at S:616-642 and S:559-614 are what the restoration's `resto_base` evaluations use (S:8162, 8341). [R] | AES:733-747, 772; S:3002-3012 | yes: **UNIT** on `AssemblyEvalSeam::eval_nlp_values`/`refresh_derivatives` and `refresh_derivatives_at`, with injected NaN and throws | N1/T1 (a non-finite gradient after a commit surfaces as `¬kkt.finite` at the next measure; KM-2) |
| EV-4 | **`h` is the NaN-propagating l1 measure.** `h = Σ|cE_i| + Σ_{cI_j > 0 ∨ isnan cI_j} cI_j`, summed in index order (S:678-692). A NaN row is never dropped. Bounds are **not** included. [R] | S:678-692 | yes: **UNIT** (NaN in `cI`, `-∞` in `cI`, mixed signs) | `hOld` (S:9372), `ctx.h_new` (S:11565), the F1 gate, the restoration `h_r` and `h_entry` (S:8516, 7496), and every funnel lemma lifted from `SqpRetraction` |
| EV-5 | **Hessian `EvaluationError`.** In the main driver at the start point (`!is_restoration_sub_driver_ ∧ at_start`), the exception propagates, giving the exception terminal. Everywhere else the subproblem is built without a Hessian, with a NaN Hessian (S:13470-13474). The NaN then makes `subproblem_data_finite` false, which leads to T5, N2 or T6. [R] | S:13464-13475, 3047-3050 | yes: **UNIT** with a model whose Hessian throws at x0 (expects the exception) and at a later iterate (expects T5, N2 or T6 by label) | exception leaf; T5/N2/T6 guards |
| EV-6 | **Other exceptions propagate.** A model throw that is not `EvaluationError` (or a size-check `invalid_argument`, S:561-611, 618-631) is not caught on these paths. It ends the solve through `InterruptedSolveRecorder` (S:12113-12123). [R] for the catch clauses, [I] that no outer frame catches. | S:2965-2996, 12113-12123 | yes: **UNIT** with a model throwing `std::runtime_error` in `eval_values` mid-solve: the result status is `kInterrupted` via `record_interrupted_solve` | exception leaf |
| EV-7 | **The restoration start candidate is evaluated, not trusted.** A candidate is taken only if its evaluation is finite, its Jacobian is finite and `h(cand) < h(entry)`, both in caller scale (S:7494-7549). [R] | S:7494-7549 | yes: **TRACE @ S:7547**: `restoration_seed_used`, with `h(cand)` and `h_entry` | R-level start choice (inside the `Resto` oracle) |
| EV-8 | **The commit's values are the judged values.** On commit the trial bundle `ev_trial` (or `ev_soc`) becomes `st.ev` after a derivative refresh. The refresh "deliberately does not re-evaluate the values" (AES:769-770), so `f`, `cE` and `cI` are unchanged and `h(x_{k+1})` equals the `ctx.h_new` that was judged. [R] | S:12336-12364; AES:757-773 | yes: **ASSERT @ S:12365**: `constraint_violation_l1(st.ev) == mj.ctx.h_new` (bitwise; holds by construction) | funnel-state lemmas over commits (A1/A2/A3 width updates read `h_new`); SqpZeroStep `hs` |
| EV-9 | **Nondeterminism of the model is admitted.** The relation allows a different `Vals` on each call at the same point. The driver re-evaluates the same point only at B2 (a different point, clamped) and at restoration read-back, so no model lemma may assume repeatability. [I] | — | **NOT ASSERTABLE**: it is a permission, not a postcondition. Recorded so that P1 does not introduce a function `Ev : Point → Vals`. | P1 signature choice (relation, not function) |

**Counts: 9 rows. 8 assertable, 1 not assertable.**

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

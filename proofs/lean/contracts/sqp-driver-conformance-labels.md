# SQP driver conformance labels (draft of condition 1's LABEL table)

Code pin `ef0cc6796`. **FINAL for P1.** The 22 labels and their guards, as the `Major`
constructors use them, are REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; lead
check @ 0c1ffb925); the rest of this sheet is UNREVIEWED and goes into the P2 review. Abbreviations are in `README.md`. The Lean side is
`GlobalizationProofs/SqpDriver.lean`: `Label` (the 22), `Leaf` (a label with its sub-labels, the
replay's natural key), and `Major` (one constructor per leaf row below; see "Lean mapping"). Every
instrumentation point this table needs is a line of `LINUX-WORKLIST.md` (`LBL-*`, `REC-*`).

## Purpose

Condition 1: every leaf constructor of the P1 model gets a **stable label**. Leaves and the 22
path-ending push sites of `run_major` correspond one to one; that is the natural key. The Linux
side will emit the label once per major under `HVEN_TESTING` (or as a trace key). It will then
replay batteries and assert that **each observed major matches a constructor whose guard holds**.

So every guard below is written as a predicate over **quantities the code has in hand at that
push**: locals, `st.*` and `mj.*` fields, and oracle outputs already returned. It is not written
over model quantities. Where the code does not have a guard in hand at the push line, the row says
so under "observable?".

Labels are stable strings. A sub-label (`/X`) refines a label without changing the leaf it keys.
A **suffix** after `·` is decided after the push, in the caller arm (the commit/stop split C1/C0).

## Exhaustiveness: what is claimed, and what it rests on (condition 3)

- **Model exhaustiveness is match-completeness of the Lean function.** P1 writes `runMajor` as a
  total Lean function whose every `if`/`match` is on decidable predicates of the state and the
  oracle answers. Lean's match-completeness then makes "every model path ends in a leaf" true
  **by construction**. `Major` is the graph of `runMajor`, and `runMajor_cases` maps each result
  to its leaf. That is a statement about the **model only**.
- **Model↔code completeness, for normal returns, is not a Lean theorem.** It rests on two things
  outside Lean:
  1. **This 22-site census.** At `ef0cc6796`, `push_history(` occurs at exactly 23 lines of S:
     S:9411 (inside `end_with_attempt`, the terminal second row; not path-ending) and the 22
     path-ending sites below. [R: a grep of the whole file] Every NORMAL-RETURN path through a
     major pushes exactly one path-ending row (exception unwinding pushes none and is out of the
     model's scope, `GlobalizationProofs/SqpDriver.lean` "Exclusions"; e.g. an `EvaluationError`
     at the start point is rethrown at S:13259-13266), and the code itself enforces it: S:11980-11986 throws
     `logic_error` unless each continued major pushed exactly one row, and S:11997-12005 does the
     same for a finishing major, allowing `terminal_rows` extra rows.
  2. **The Linux conformance replay**, which checks that each observed major's label has a guard
     that holds on the trace.
- **The header comment's "ten" is wrong.** `SI:1999` says `run_major` "Holds all ten push
  sites". There are **22**. The same stale "ten" appears at SI:2055, S:5580, S:8790, S:9131 and
  S:12009. [R] (Their companion claim, "four of the ten push sites sit after an
  `enter_restoration`", is right about the four: S:11102, 11353, 11853, 11894.)

## Named quantities (all read in the code at the cited lines)

| name | definition (code) | anchor |
|---|---|---|
| `kf` | `mj.kkt.finite` from `measure_iterate()` at S:9474, as tested at S:9493. (P1 correction: the P5 re-measure, S:9663-9664, runs AFTER this test, on the `kf` branch only; it never feeds `kf`.) | S:9474, 9493 |
| `rb` | the rollback admission, evaluated on entry to `roll_back_nonfinite_step`: `st.rollback.valid ∧ st.full_step_funnel == nullptr ∧ ¬shrink_hits_floor(st.rollback.delta)` | S:9434-9435 |
| `T` | `mj.converged ∨ st.interrupted ∨ token_stop ∨ probe_exhausted ∨ work_exhausted ∨ stall_exhausted ∨ time_exhausted ∨ guard_stall_exhausted ∨ iter + restoration_iters ≥ eff_max_iter` | S:9994-10041 |
| `stopT` | `(st.interrupted ∨ token_stop) ∧ ¬mj.converged` | S:10042 |
| `qf` | `subproblem_data_finite(st.qp)` after B1 and B2 | S:10220, 2954-2957 |
| `hf` | `hessian_free_certificate(st, mj, seam, …)` returned true | S:10232; S:13201-13257 |
| `s1`, `s2`, `s3` | `stop_flag_set(qp_stop_)` at the build, dispatch and ladder polls | S:10282, 10495, 10955 |
| `Eg` | `qs.status == kInfeasible ∨ e2_termination_to_elastic ∨ bound_refusal_to_elastic ∨ rungs_exhausted_to_elastic` | S:10765-10794, 10861-10867, 10928-10929 |
| `U` | `ladder_usable` (production: `report.usable`) | S:10959-10969 |
| `LT` | `ladder_exit_is_terminal` | S:11031-11036 |
| `E1g` | `LT ∧ ¬stop_phase_on_qp_failure_ ∧ walk_owns ∧ qp_failures_in_a_row < max_consecutive_qp_failures ∧ qs.x.size() == n ∧ qs.x.allFinite() ∧ r ≠ kNone ∧ ¬(r == kShrink ∧ shrink_hits_floor(st.delta))`, with `r = next_rung()` | S:11037-11042 |
| `ff` | `subproblem_failure_at_feasible_point(mj)`: `¬sub ∧ status ∈ {NE, IL} ∧ gates.within(feasTol)` | S:12437-12441, 1343-1346 |
| `cs` | `stop_phase_on_qp_failure_ ∧ walk_owns` | S:11186 |
| `F1g` | `qp_failure_step ∧ walk_owns ∧ full_step_funnel == nullptr ∧ bound_refusals == 0 ∧ row_refusals == 0 ∧ retryable ∧ ‖qs.x‖∞ > 0 ∧ (pred > 0 ∨ (violation_l1 > feasTol ∧ h_trial ≤ 0.5·violation_l1)) ∧ verdict ∈ {AccF, AccH}` | S:11223-11248 |
| `RO` | `qp_failures_in_a_row < max_consecutive_qp_failures ∧ qp_failure_is_retryable(st.qp, qs, feasTol)` | S:11283-11284 |
| `NF` | `r == kNone ∨ (r == kShrink ∧ shrink_hits_floor(st.delta))`, with `r = next_rung()` at S:11310 | S:11310-11319 |
| `fe(π)` | `trust_region_floor_exit(mj, st.ev.f, π)` | S:12443-12446, 1348-1352 |
| `πr` | `usable_x ? predicted_decrease(st.qp, qs.x) : NaN` | S:11323-11327 |
| `Z` | `zero_step = ¬region_limited ∧ step_norm ≤ qp_no_motion_tol(qp.feasibility_tol, step_norm)` | S:11439-11441 |
| `Z0g` | `Z ∧ st.eqb.on ∧ st.eqb.suspect ∧ hand_off_enabled` (production: `hand_off_enabled = true`) | S:11447-11451 |
| `ze` | `zero_elastic_exhaustion = Z ∧ elastic_applied ∧ ctx.h_old > feasTol` | S:11463-11464 |
| `rc` | `reject_cause` of the **first** verdict (`kNone` unless that verdict was `kReject`) | S:11469-11471 |
| `v` | the final verdict, `mj.row.verdict` | S:11788 |
| `fl` | `shrink_hits_floor(st.delta)` at the reject branch | S:11830 |

Path prefixes:

- `P_test := kf ∧ ¬T` (reached the build).
- `P_qp := P_test ∧ qf ∧ ¬s1 ∧ ¬s2` (reached the elastic test).
- `P_el := P_qp ∧ Eg ∧ ¬s3`.
- `P_fail := P_qp ∧ ¬Eg ∧ qs.status ≠ kOptimal`. This uses EL-4: `Eg ∧ U` makes the projected
  status `kOptimal`, so a failed status after the elastic test implies `¬Eg`.
- `P_opt := P_qp ∧ (¬Eg ∨ (¬s3 ∧ U)) ∧ qs.status == kOptimal`.
- `P_route := P_fail ∧ ¬cs ∧ ¬F1g`.
- `P_v := P_opt ∧ ¬Z0g`.

## The 22 labels

| # | label | push site (S) | caller(s) | design leaf | guard (code predicate) | sub-labels / suffix | observable at the push? |
|---|---|---|---|---|---|---|---|
| 1 | `ROLLBACK` | 9447 | 9494, 10242 | N1, N2 | `rb ∧ (¬kf ∨ (P_test ∧ ¬qf ∧ ¬hf))` | `/MEASURE` iff `¬kf` (N1); `/SUBPROBLEM` iff `kf` (N2) | **yes**: `st.rollback.*` is intact at S:9447 (it is overwritten at S:9448-9456) |
| 2 | `NONFINITE_ITERATE` | 9503 | — | T1 | `¬kf ∧ ¬rb` | `/START` iff `at_start_point(st)`; else `/ITERATE` | **partly**: `¬rb` is known only as the lambda's return value at S:9494. **Why** it refused (no snapshot, full-step mode or floor) is destroyed at S:9436 (`rollback.valid := false`) before the push. Capture it at S:9434 if the replay needs it. |
| 3 | `STOP` | 10033 (inside `stop_exit`) | 10043, 10283, 10496, 10956 | T3, T7 | `/EXIT_TEST`: `kf ∧ T ∧ stopT`. `/BUILD`: `P_test ∧ qf ∧ s1`. `/DISPATCH`: `P_test ∧ qf ∧ ¬s1 ∧ s2`. `/LADDER`: `P_qp ∧ Eg ∧ s3` | the four caller sub-labels; `token` flag = `token_stop` (EXIT_TEST) or `¬st.interrupted` (others) | **only at the caller**: `stop_exit` cannot tell which of its four callers invoked it. The label must be passed in, as an argument of `stop_exit`/`abandon_stopped_qp`. **FLAG** |
| 4 | `FINISH_TEST` | 10047 | — | T2, T4 | `kf ∧ T ∧ ¬stopT` | `/CONVERGED` iff `mj.converged`; else `/LIMIT/{PROBE, WORK, STALL, TIME, GUARD, ITER}` (first true, in code order S:10057-10068), then `/BEST` iff `kFinishBudgetBest` (S:10086-10096), else `/CURRENT` | **yes** |
| 5 | `HF_CERT` | 10238 | — | T5 | `P_test ∧ ¬qf ∧ hf` | — | **yes** |
| 6 | `NONFINITE_SUBPROBLEM` | 10276 | — | T6 | `P_test ∧ ¬qf ∧ ¬hf ∧ ¬rb` | `/START`, `/ITERATE` (as label 2) | **partly**, as label 2 (S:10242) |
| 7 | `LADDER_RUNG` | 11058 | — | E1 | `P_el ∧ ¬U ∧ E1g` | `/SHRINK`, `/COLD`, `/ALGEBRA`, `/REG` by `r` | **yes** |
| 8 | `LADDER_FEASIBLE_EXIT` | 11073 | — | T8 | `P_el ∧ ¬U ∧ ¬E1g ∧ ff ∧ ¬mj.fallback_report` | — (main driver only, via `ff`) | **yes** |
| 9 | `LADDER_RESTORATION` | 11102 | — | E2 | `P_el ∧ ¬U ∧ ¬E1g ∧ ¬(ff ∧ ¬mj.fallback_report)` | `/REFUSED`, `/RESUMED`, `/EXITED` by `elastic_outcome`; `/SEEDED` iff `elastic_cand.x ≠ nullptr` | **yes** |
| 10 | `CURVATURE_SWITCH` | 11192 | — | T9 | `P_fail ∧ cs` | — (sub-driver only in practice: `stop_phase_on_qp_failure_` is set only on a sub-driver, S:7818) | **yes** |
| 11 | `FAILURE_STEP` | 11257 | — | F1 | `P_fail ∧ ¬cs ∧ F1g` | `/F` or `/H` by `verdict`; suffix `·COMMIT` or `·STOPPED` (see below) | **yes** |
| 12 | `FLOOR_EXIT_ROUTED` | 11331 | — | T10 | `P_route ∧ RO ∧ NF ∧ fe(πr)` | `/NO_RUNG` iff `r == kNone`; `/FLOOR` iff a floor shrink | **yes** |
| 13 | `FEASIBLE_FAILURE_EXIT` | 11339 | — | T11 | `P_route ∧ RO ∧ NF ∧ ¬fe(πr) ∧ ff` | as label 12 | **yes** |
| 14 | `ROUTED_RESTORATION` | 11353 | — | F3 | `P_route ∧ RO ∧ NF ∧ ¬fe(πr) ∧ ¬ff` | `/REFUSED`, `/RESUMED`, `/EXITED` by `outcome`; `/NO_RUNG`, `/FLOOR` | **yes** |
| 15 | `ROUTED_RUNG` | 11365 | — | F2 | `P_route ∧ RO ∧ ¬NF` | `/SHRINK`, `/COLD`, `/ALGEBRA`, `/REG` by `r`; `/REPLAY` iff `replay` (S:11288) | **yes** |
| 16 | `FAILURE_EXIT` | 11372 | — | T12 | `P_route ∧ ¬RO` | `/MINOR_CAP` iff the caller's `minor_cap_exit` (S:12291-12293) | **yes** (the sub-label is decided in the caller arm) |
| 17 | `EQB_HANDOFF_ZERO` | 11455 | — | Z0 | `P_opt ∧ Z0g` | — | **yes** |
| 18 | `FLOOR_EXIT_REJECT` | 11836 | — | T13 | `P_v ∧ v == kReject ∧ fl ∧ fe(mj.ctx.pred_df)` | — | **yes** |
| 19 | `FLOOR_RESTORATION` | 11853 | — | X2 | `P_v ∧ v == kReject ∧ fl ∧ ¬fe(mj.ctx.pred_df)` | `/REFUSED`, `/RESUMED`, `/EXITED` | **yes** |
| 20 | `REJECT_SHRINK` | 11863 | — | X1 | `P_v ∧ v == kReject ∧ ¬fl` | `/NONFINITE`, `/CEILING`, `/ARMIJO`, `/DECREASE` by `rc`; `/ELASTIC` iff `elastic_applied` (with `elastic_weight_exhausted`) | **yes** |
| 21 | `RESTORE_VERDICT` | 11894 | — | X3 | `P_v ∧ v == kRestore` | `/ZERO_ELASTIC` iff `ze`; `/OVERRIDE` iff `rc == kFunnelDecrease` (elastic override, S:11496-11510); else `/SIGNATURE` (the judge's own `kRestore`, FC:66-74). Then `/REFUSED`, `/RESUMED` or `/EXITED` | **yes** |
| 22 | `ACCEPT` | 11903 | — | A1–A6 | `P_v ∧ v ∈ {kAcceptObjectiveStep, kAcceptFeasibilityStep}` | `/SOC` iff `mj.soc_applied` (A3). `/SLACK_RESET` iff `rc ≠ kNone ∧ ¬soc_applied` (A6). `/ZERO` iff `Z ∧ ¬ze` (A4). `/FULL_STEP` iff `st.full_step_funnel ≠ nullptr ∧ ¬Z ∧ rc == kNone` (A5). Else `/F` (A1) or `/H` (A2) by `v`. Suffix `·COMMIT` or `·STOPPED` | **yes, except `/SLACK_RESET`**: the code's `admitted` (S:11748) is block-scoped and gone at S:11903. The derived predicate `rc ≠ kNone ∧ ¬soc_applied` is in hand, and identifies A6 only because the verdict-rewrite census of S:11465-11773 allows no other Reject→Accept path [I]. **FLAG** |

### The caller-arm suffix (C0/C1)

Labels 11 and 22 return `kCommitAccepted`. The caller then decides
`C0 := st.interrupted ∨ budget.stop.stop_requested()` (S:12084).
- `·STOPPED` (C0) means the judgement is retracted and the solve ends `kInterrupted` at `x_k`
  (S:12084-12115).
- `·COMMIT` (C1) is S:12121-12225.

The token is read **inline** at S:12084. Its value is known only inside the branch, so the suffix
must be emitted inside each branch, not re-read afterwards (ENV, "NOT promised": the token is not
stable). **FLAG (placement only)**

### The terminal second row

`end_with_attempt` (S:9408-9416) pushes a second row at S:9411 after these labels: 6, 8, 9
(unless resumed), 10, 12, 13, 14 (unless resumed), 16, 18, 19 (unless resumed), 21 (unless
resumed). Labels 9, 14, 19 and 21 call it only when the outcome is `refused` or `exited`. The
replay should key that row `TERMINAL_ATTEMPT`. It is not a leaf: it carries no state change and
restores the latch (ENV-5).

### Micro-steps the replay should also see (not leaves)

These change state inside a major before its single push. Each one is observable at the push
through an existing row field or counter delta:

| micro-step (design) | observable as | anchor |
|---|---|---|
| P3 watchdog arm | `in_full_step()` / `full_step_funnel ≠ nullptr` on the first major | S:9607-9612 |
| P5 watchdog revert | `row.watchdog_restored` | S:9747 |
| P7 polish adoption | `stationarity_polish_adoptions` delta | S:9966 |
| B2 box projection | `nonfinite_box_projections` delta | S:10184 |
| stagnation projection (QP-7) | `qp_failure_box_projections` delta | S:10754 |
| E3 elastic applied | `row.elastic_applied` (also true on an IPQP fallback report, S:10655) | S:11121 |
| SOC attempted / applied | `soc_steps`, `soc_applied` deltas; `row.soc_applied` | S:11531, 11677, 11789 |
| slack-reset retract | `SqpLadderSeam::reset_refusals` (test build only); otherwise not observable | S:11759-11771 |
| elastic restoration override | label 21 `/OVERRIDE` | S:11496-11510 |
| unjudged-commit note | label 22 `/ZERO` | S:11513-11517 |

## Lean mapping (P1)

`Major cfg O c s r` in `GlobalizationProofs/SqpDriver.lean` has 26 constructors over the 22
labels: label 1 splits by caller (N1/N2), label 3 by caller (T3 and the three T7 polls), and every
other label is one constructor whose sub-labels are indices of `Leaf`. The guards are the ones
above, written over the RECORDED readings of `Ans` and the transcribed state functions.

| # | label | `Leaf` | `Major` constructor(s) | Lean guard (names in `SqpDriver.lean`) |
|---|---|---|---|---|
| 1 | `ROLLBACK` | `rollback site` | `rollbackMeasure`, `rollbackSubproblem` | `¬kf ∧ RB s`; `Ptest ∧ ¬qf ∧ hf = none ∧ RB (post-build)` |
| 2 | `NONFINITE_ITERATE` | `nonfiniteIterate start` | `nonfiniteIterate` | `¬kf ∧ ¬RB s` |
| 3 | `STOP` | `stop site` | `stopExitTest`, `stopBuild`, `stopDispatch`, `stopLadder` | `kf ∧ StopT`; `Ptest ∧ qf ∧ s1`; `… ∧ ¬s1 ∧ s2`; `Pqp ∧ Eg ∧ s3` |
| 4 | `FINISH_TEST` | `finishTest k` | `finishTest` | `kf ∧ ExitT ∧ ¬StopT` |
| 5 | `HF_CERT` | `hfCert` | `hfCert` | `Ptest ∧ ¬qf ∧ hf = some λ` |
| 6 | `NONFINITE_SUBPROBLEM` | `nonfiniteSubproblem start` | `nonfiniteSubproblem` | `Ptest ∧ ¬qf ∧ hf = none ∧ ¬RB (post-build)` |
| 7 | `LADDER_RUNG` | `ladderRung r` | `ladderRung` | `Pqp ∧ Eg ∧ ¬s3 ∧ ¬U ∧ E1g r` |
| 8 | `LADDER_FEASIBLE_EXIT` | `ladderFeasibleExit` | `ladderFeasibleExit` | `… ∧ ∀ r, ¬E1g r ∧ FF ∧ ¬fallback` |
| 9 | `LADDER_RESTORATION` | `ladderRestoration o seeded` | `ladderRestoration` | `… ∧ ∀ r, ¬E1g r ∧ ¬(FF ∧ ¬fallback)`, `Resto` |
| 10 | `CURVATURE_SWITCH` | `curvatureSwitch` | `curvatureSwitch` | `Pfail ∧ cs` |
| 11 | `FAILURE_STEP` | `failureStep v sfx` | `failureStep` | `Pfail ∧ ¬cs ∧ F1g`; `sfx` by `C0` |
| 12 | `FLOOR_EXIT_ROUTED` | `floorExitRouted nr` | `floorExitRouted` | `RouteP ∧ RO ∧ NFat nr ∧ FloorExit` |
| 13 | `FEASIBLE_FAILURE_EXIT` | `feasibleFailureExit nr` | `feasibleFailureExit` | `… ∧ ¬FloorExit ∧ FF` |
| 14 | `ROUTED_RESTORATION` | `routedRestoration o nr` | `routedRestoration` | `… ∧ ¬FloorExit ∧ ¬FF`, `Resto` |
| 15 | `ROUTED_RUNG` | `routedRung r replay` | `routedRung` | `RouteP ∧ RO ∧ nextRung = some r ∧ ¬(r = shrink ∧ floor)` |
| 16 | `FAILURE_EXIT` | `failureExit` | `failureExit` | `RouteP ∧ ¬RO` (`/MINOR_CAP` is an arm status, not a `Leaf` index) |
| 17 | `EQB_HANDOFF_ZERO` | `eqbHandoffZero` | `eqbHandoffZero` | `Popt0 ∧ ZeroStep ∧ eqbOn ∧ eqbSuspect` |
| 18 | `FLOOR_EXIT_REJECT` | `floorExitReject` | `floorExitReject` | `Popt ∧ v = reject ∧ floor ∧ FloorExit` |
| 19 | `FLOOR_RESTORATION` | `floorRestoration o` | `floorRestoration` | `Popt ∧ v = reject ∧ floor ∧ ¬FloorExit`, `Resto` |
| 20 | `REJECT_SHRINK` | `rejectShrink cause elastic` | `rejectShrink` | `Popt ∧ v = reject ∧ ¬floor` |
| 21 | `RESTORE_VERDICT` | `restoreVerdict why o` | `restoreVerdict` | `Popt ∧ v = restore`, `Resto` |
| 22 | `ACCEPT` | `accept k sfx` | `accept` | `Popt ∧ accepts v`; `k = acceptKind`; `sfx` by `C0` |

Two deliberate differences from the code-level table, both equivalences:

- `P_fail` and `P_opt` use `PastElastic := ¬Eg ∨ (¬s3 ∧ U)` instead of `¬Eg`. The table's
  simplification rests on EL-4; the model does not need EL-4 for routing.
- `A6`'s sub-label is the model's explicit `srAdmitted`, i.e. worklist LBL-3, not the derived
  predicate `rc ≠ kNone ∧ ¬soc_applied`.

## Guards that are not code-observable at the push (summary)

No guard is **fully** unobservable. Four need the instrumentation somewhere other than the push
line:

1. **Labels 2 and 6, the rollback-refusal reason.** Destroyed at S:9436 before the push. `¬rb`
   itself is observable as the lambda's return value.
2. **Label 3, the caller identity** (T3 versus T7, and which of the three T7 polls). It is not
   visible inside `stop_exit`, so it must be passed in.
3. **Label 22 `/SLACK_RESET`.** It is observable only through a derived predicate that rests on
   an [I] census of verdict rewrites. An explicit flag set at S:11754 would make it [R].
4. **The C0/C1 suffix.** It reads a token inline, so emit it inside the branch.

Every guard also depends on environment reads (the stop token, the clock, the callback latch)
**through the values the code stored** (`token_stop`, `time_exhausted`, `st.interrupted`). A
replay can check the guard against the recorded values. It cannot re-derive them, which is
inherent in condition 1's design.

## Finding: the `+∞/+∞` no-shrink liveness gap (condition 5)

**Classification: SHIPPED-BEHAVIOUR** for the no-shrink transition. Condition 5 requires both
the option values and the path to be named. Both are named here, from code read at the pin:

- **Option values.** `trust_region_initial = +∞`, `trust_region_max = +∞`, a cold solve (no
  `warm_state_ingest`), every other option at its default (`trust_region_min = 1e-10`,
  SOPT:708). Validation passes [R]: OC:169 (`+∞ > 0`); OC:188 exempts an infinite
  `trust_region_initial` from the `max ≥ initial` check; OC:202 and OC:208-209 (`min ≤ +∞` on
  both).
- **Path.** W1 sets `Δ := +∞` (S:6089); W2 is not taken on a cold solve (S:6090). At every
  `REJECT_SHRINK` (X1): `shrink_hits_floor(+∞)` is false, because `isfinite` fails (S:12449,
  checked at S:11830). Then S:11864 sets `Δ := shrunk_radius(+∞) = trust_region_max = +∞`
  (S:12453). The same holds at every other write:
  - the `kShrink` rung (W5, S:10820; its floor guards S:11042 and S:11319 are false);
  - the rollback (W4, S:9452; guard S:9435 is false);
  - the resume (W3, S:8484: `max(Δmin, 0.1·+∞) = +∞`, S:12456-12460).

  Growth is skipped while `Δ` is infinite (TRH:40). The restoration sub-driver inherits
  `Δinit = Δmax = +∞` (S:7542-7545). **So `Δ = +∞` at every major of the solve, and every floor
  guard is false.** `FLOOR_EXIT_REJECT` and `FLOOR_RESTORATION` are unreachable. The `/FLOOR`
  sub-labels of labels 12 to 14 are unreachable (their `/NO_RUNG` forms remain).

**Consequence (RULE-LEVEL until reproduced).** ST-1/ST-2's floor-based termination measure
`⌈log2(Δ/Δmin)⌉` has no finite value. A rejection run then ends only by an accept, by the judge's
`kRestore` signature (FC:66-74: needs `rejections_at_iterate ≥ 4` and conjuncts (b)-(d), so never
while `h_old ≤ kFunnelFeasEps`), by the elastic override, or by `FINISH_TEST/LIMIT/ITER` at the
iteration cap.

A witness candidate, **not executed** [I]: `n = 1`, unconstrained, `f(x) = sqrt(1 + x²)`,
`x0 = 2`, exact Hessian, the walk, defaults otherwise. No QP window applies, because
`qp.trust_region_radius` defaults to `+∞` and `caller_step_limit` to `0` (SOPT:721). The QP step
is then the Newton step `p ≈ -10`, with `pred > 0` and `h = 0`, so the step is f-type. Since
`f(-8) ≈ 8.06 > f(2) ≈ 2.24`, the Armijo test rejects it, cause `kArmijo`. No SOC is attempted
(`h_new = h_old`), no override applies, and no signature fires ((b) fails). X1 does not mark the
subproblem stale, so the next major sees the same QP. The expectation is `REJECT_SHRINK/ARMIJO`
at every major until `FINISH_TEST/LIMIT/ITER`. Per the lead's rule this must be **reproduced on
Linux before it is called a defect**.

**Model consequence.** Every termination theorem carries `Δmax < ⊤`. That is the FP-sound form.
`Δinit < ⊤` would suffice in the ℝ model, but not in the code: with `Δmax = +∞`, FP-2's overflow
edge can turn a finite radius into `+∞`.

## Contract rows ↔ labels (cross-reference)

| labels | rows the guard or sub-label reads |
|---|---|
| 1, 2, 6 | KM-2, FP-1, EV-3, EV-5 |
| 3 | ENV-2, ENV-3 |
| 4 | KM-4, KM-6, QP-8, LA-5, POL-3, ENV-4, FP-14 |
| 5 | POL-4, EV-5 |
| 7, 8, 9 | EL-1 … EL-9, QP-5, QP-6, RS-1 … RS-16 |
| 10 | RS-14 (sub-driver) |
| 11 | QP-5, FP-12, FP-13, EV-2 |
| 12, 13, 14, 15, 16 | QP-5, FP-1, FP-8, KM-3, RS-* (label 14) |
| 17 | EQ-3, FP-7 |
| 18, 19, 20 | FP-1, FP-8, FP-10, SOC-1 … SOC-8, RS-* (label 19) |
| 21 | EL-6, FP-7, RS-* |
| 22 | SOC-5, SOC-7, FP-7, EV-8, ENV-6 (suffix) |

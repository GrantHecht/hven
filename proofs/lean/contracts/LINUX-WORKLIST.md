# LINUX-WORKLIST: the v0.2.1 work order for the SQP conformance replay

Code pin `f6d11276a` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). Status: **P1, UNREVIEWED.** This file is condition C2 of the P0 approval.
It lists, one line each, every ASSERT, UNIT, TRACE and static check that the contract sheets in
this directory call for, the four label-instrumentation points, the label emission itself, and
the readings the P1 model RECORDS rather than transcribes (`GlobalizationProofs/SqpDriver.lean`,
`Ans`). Keep it in sync with the sheets: a row added, struck or re-pinned there is added, struck or
re-pinned here in the same commit.

Line format: `row id | KIND @ file:line | exact predicate or check`. Abbreviations as in
`README.md` (S = `src/sqp/sqp_solver.cpp`, at the pin). Every ASSERT is an `#ifdef HVEN_TESTING`
check in the standalone test executable (`docs/testing.md`); every TRACE is a value emitted per
major under `HVEN_TESTING` (or a trace key) that the replay asserts; every UNIT is a test against
a pure helper; a static check is a grep census in CI, re-run per re-pin. NOT-ASSERTABLE rows are
listed at the end so that the count is complete.

## Labels and their instrumentation (conformance replay, condition 1)

- LBL-0 | TRACE @ each of the 22 push sites (S:9579 … 12074, `Label.pushSite`) | emit the `Leaf` (label + sub-labels) once per major; the replay asserts each observed major matches the `Major` constructor of that leaf with its guard true on the recorded readings
- LBL-0b | TRACE @ S:9543 (`end_with_attempt`) | key the terminal second row `TERMINAL_ATTEMPT`; assert `terminal_rows` advances by exactly 1 and the latch is restored (ENV-5)
- LBL-1 | TRACE @ S:9566 (before S:9568 clears `rollback.valid`) | the rollback-refusal reason ∈ {`no_snapshot` = `!rollback.valid`, `full_step` = `full_step_funnel != nullptr`, `floor` = `rejection_hits_floor(rollback.delta, rollback.step_inf)` (S:9567; `shrink_hits_floor(rollback.delta)` with `sqp.trust_region_shrink_to_step` off, the default)}, for labels `NONFINITE_ITERATE` and `NONFINITE_SUBPROBLEM`
- LBL-2 | TRACE @ S:10162 (`stop_exit`) and S:10244 (`abandon_stopped_qp`), passed in by the callers S:10175, 10415, 10628, 11107 | the caller label `STOP/{EXIT_TEST, BUILD, DISPATCH, LADDER}`
- LBL-3 | TRACE @ S:11918 (inside `if (admitted)`), read at S:12074 | an explicit `slack_reset_admitted` flag; label `ACCEPT/SLACK_RESET` iff it is set (replaces the [I] verdict-rewrite census)
- LBL-4 | TRACE @ S:12255, inside each branch | the suffix `·STOPPED` inside the C0 branch (S:12256-12286) and `·COMMIT` after S:12291; never re-read the token after the branch

## Readings the P1 model records (`Ans` fields marked RECORDED)

- REC-kf | TRACE @ S:9625 | `mj.kkt.finite` from the S:9606 measurement (before any P5 re-measure)
- REC-converged | TRACE @ S:10179 | `mj.converged` after P5 and P7 (with KM-4)
- REC-within | TRACE @ S:9372 | `mj.feasibility_gates().within(feasibility_tol)`
- REC-resid | TRACE @ S:9757 | `max(kkt.residual(), kkt.complementarity)` when `full_step_funnel != nullptr`
- REC-limit | TRACE @ S:10179 | the first true of `probe/work/stall/time/guard` and whether the arm is `kFinishBudgetBest`
- REC-token | TRACE @ S:10157 | `token_stop`
- REC-qf | TRACE @ S:10352 | `subproblem_data_finite(st.qp)` after B1 and any B2
- REC-b2 | TRACE @ S:10340 | B2 fired (`nonfinite_box_projections` delta)
- REC-s123 | TRACE @ S:10414, 10627, 11106 | `stop_flag_set(qp_stop_)` at each poll
- REC-eg | TRACE @ S:11081 | `Eg` with its three predicates `e2_termination_to_elastic`, `bound_refusal_to_elastic`, `rungs_exhausted_to_elastic`
- REC-inbox | TRACE @ S:11434 | `qp_failure_is_retryable`'s box-with-`feasTol` conjunct (S:1327-1331)
- REC-rung-in | TRACE @ S:10963 | the `RetryRungInputs` fields (`used`, `window_active`, `step_inf`, `shrunk_radius`, `warm_nonempty`, `walk_owned`, `dependent_or_zero_motion`, `retry_regularization(ρ) != ρ`)
- REC-ovr | TRACE @ S:11657 | `elastic_step_requests_restoration(…)`
- REC-eqb | TRACE @ S:11602 | `st.eqb.on`, `st.eqb.suspect`
- REC-sr | TRACE @ S:11912 | `slack_reset_admits`'s parent-violation test, and `ev_reset.all_finite`
- REC-tokC | TRACE @ S:12255 | `budget.stop.stop_requested()` at the commit poll
- REC-cb | TRACE @ S:9011 | the callback action at this major's path-ending push

## qp-subproblem.md

- QP-1 | ASSERT @ S:10782 | `mj.qs.status != QpStatus::kInexact`
- QP-2 | ASSERT @ S:11558 | `mj.qs.x.size() == st.n` (enforced by the answer guard S:10893 since `f6d11276a`; a cross-check, expected never to fire)
- QP-3 | ASSERT @ S:10908 | on `kOptimal`: `qp.lower(i) <= qs.x(i) <= qp.upper(i)` for all `i`, exact (a ulp failure is FP-6 evidence)
- QP-4 | TRACE @ S:10908 | `max_i |qs.x(i) - c_i|` (NaN-propagating max) and `w = min(Δ, qp.trust_region_radius)`, `c_i = clamp(0, lower_i, upper_i)`; replay asserts `max_i |qs.x(i) - c_i| <= w*(1 + tol)` (stated relative tolerance `tol`; no ratio: `w = 0` is legal, OC:164, and the assert is then exact; `w` may be `+inf`, then vacuous for non-NaN `qs.x`)
- QP-5 | UNIT @ S:1314-1333 | `qp_failure_is_retryable`: boundary at exactly `lower - tol`/`upper + tol`, NaN entry, mis-sized `x`, each status
- QP-6 | ASSERT @ S:10782 | each `qs.counters.diagnostics` field read by routing is `>= 0`
- QP-7 | UNIT @ S:1377-1397 | `project_onto_subproblem_box`: the post-image lies in `[lower, upper] ∩ window`
- QP-7 | ASSERT @ S:10907 | after the stagnation projection: `lower <= qs.x <= upper`
- QP-8 | ASSERT @ S:10573 | the added `minor_iters` and `factorizations` are `>= 0`
- QP-8 | ASSERT @ S:10721 | the cap retry's added counters are `>= 0`
- QP-9 | static check @ S (whole file) | per-field write census: `x`, `lambda_e/i`, `ev`, `delta`, the strategy mutators, `rejections_at_iterate`, `counted_run_at_iterate`, `qp_failures_in_a_row`, `retry_rungs_used`, `rollback.valid`, `full_step_funnel`, `resto.entries`, `resto.accepted_at_resume`, `steps_accepted`, `seed`/`have_seed` have no write site in S:10418-10907
- QP-9 | ASSERT @ S:10417 → S:10908 | snapshot of the QP-9 fields at S:10417 equals the fields at S:10908 (runtime cross-check of the census)
- QP-10 | TRACE @ S:11292 | `row.region_limited`, `row.radius_binding`, `row.cap_binding`
- QP-12 | replay configuration @ S:10848-10858 | any replay asserting QP-3 or QP-4 runs with `perturb_restoration_walk_step == 0`
- QP-13 | UNIT @ S:1339-1364 | `choose_retry_rung`: the returned rung is never in `in.used`; each rung's own precondition (shrink: cuts; cold: warm non-empty; algebra/reg: walk-owned; reg: dependent-or-zero and a changed value)
- QP-14 | UNIT @ S:1241-1249 and `qn_lift_bridge.cpp:135-145` | `predicted_decrease` (both forms) returns a non-finite value for a `p` holding `inf`, `-inf` or NaN, including at an entry with `g_i = 0`
- QP-14 | ASSERT @ S:11568 | `!mj.qs.x.allFinite() → !std::isfinite(mj.ctx.pred_df)`
- QP-15 | ASSERT @ S:11558 | `mj.qs.x.size() == st.n && mj.qs.x.allFinite()` (follows E3, so it also checks the projected answer). ENFORCED BY CODE since `f6d11276a`: the answer guard `demote_unusable_optimal_answer` (S:10893; rungs S:2200, 2218; SOC S:11738) demotes such an answer to `numError` first, so this assert is a cross-check of the guard and is expected never to fire

## model-evaluation.md

- EV-1 | UNIT @ S:2965-2984 | a model whose `eval_values` throws `EvaluationError`: `!all_finite` and `isnan(f)`
- EV-2 | ASSERT @ S:11561 | `!mj.ev_trial.all_finite → std::isnan(mj.ev_trial.f)`
- EV-2 | ASSERT @ S:11384 | the same, on the failure-step trial
- EV-2 | ASSERT @ S:11821 | the same, on the SOC trial
- EV-3 | UNIT @ AES:733-773, S:3002-3012 | `eval_nlp_values`/`refresh_derivatives`/`refresh_derivatives_at` with injected NaN and throws: `all_finite` equals the conjunction of finiteness
- EV-4 | UNIT @ S:678-692 | `constraint_violation_l1`: NaN in `cI` propagates, `-inf` in `cI` adds 0, mixed signs
- EV-5 | UNIT @ S:13464-13475 | a Hessian throw at x0 propagates; at a later iterate the label is `HF_CERT`, `ROLLBACK/SUBPROBLEM` or `NONFINITE_SUBPROBLEM`
- EV-6 | UNIT @ S:12113-12123 | a `std::runtime_error` in `eval_values` mid-solve: status `kInterrupted` via `record_interrupted_solve`
- EV-7 | TRACE @ S:7547 | `restoration_seed_used`, `h(cand)`, `h_entry`
- EV-8 | ASSERT @ S:12365 | `constraint_violation_l1(st.ev) == mj.ctx.h_new` (bitwise)

## linear-algebra.md

- LA-1 | static check @ S:9097-12596 | no `Factor`/`inertia`/`LinearStatus` identifier outside `counters.` accumulation
- LA-2 | UNIT @ S:10086-10116, 13435-13455 | a `dense_policy` forcing factorization failure: no adoption, `stationarity_polish_adoptions` unchanged
- LA-3 | UNIT @ SO2H:121, 180-183 | an injected decomposition failure yields `kLimited/kNumerical`, never `kRefuted`
- LA-4 | TRACE @ S:10908 | a major with `dense_singular_refactors > 0 ∨ dense_shifted_terminations > 0` and status `kOptimal` also passes QP-3
- LA-5 | ASSERT @ S:7713, 8326, 10084, 10573, 10721, 11757, 13439 | each `factorizations` addend `>= 0`

## kkt-measurement.md

- KM-1 | ASSERT @ S:9606 | a second `measure_kkt` on the same arguments is bitwise equal, and the evaluation counters do not move
- KM-2 | ASSERT @ S:9625 | `!mj.kkt.finite → isnan(stationarity) ∧ isnan(feasibility) ∧ isnan(complementarity)`, and `!st.ev.all_finite → !mj.kkt.finite`
- KM-3 | UNIT @ SI:630-652 | `FeasibilityGates`: NaN on each side, `caller_guard` both ways; `within → engine_within`
- KM-4 | TRACE @ S:10179 | `tested_stationarity/feasibility/complementarity`, `dual_sign` and `converged`; the replay recomputes the four conjuncts
- KM-5 | TRACE @ every push | `row.violation_l1` and `row.tr_radius`; replay asserts `tr_radius >= trust_region_min` and judge `h_old == violation_l1`
- KM-6 | TRACE @ S:10179 | the tested readings equal the readings of the `kkt` the test read (re-taken after S:9796 and S:10097)

## second-order-probe.md

- SO-2 | ASSERT @ S:8333 | `refuted → so.h_escape < so.h0 ∧ so.x_escape.size() == n`
- SO-3 | ASSERT @ S:8333 | `refuted → lo <= x_escape <= up`, exact
- SO-4 | UNIT @ SO2H:121-124 | an evaluation throw or non-finite value yields `kLimited/kEvaluationFailed`
- SO-5 | UNIT @ SO2H:125-126 | `factorizations_left = 0` returns `kLimited/kLimitInForce` with `res.factorizations == 0`
- SO-6 | TRACE @ S:8426 | restoration message `verdict_s == "stopped"` with `rs.status`
- SO-7 | TRACE @ S:8435 | `escapes_this_entry`; replay asserts `<= max_restoration_escapes`
- SO-8 | ASSERT @ S:8331 | each folded work addend `>= 0`

## soc-subproblem.md

- SOC-1 | TRACE @ S:11682 | `soc_steps` delta; replay checks `verdict == kReject ∧ second_order_correction ∧ !elastic_applied ∧ h_trial > violation_l1 ∧ ev_trial.all_finite`
- SOC-2 | UNIT @ SER:25-50 | `build_soc_subproblem`: every block but `be`/`bi` bitwise equal; `bi_j` shifted only for active `j`
- SOC-3 | ASSERT @ S:11726 | the engine stop flag equals `qp_stop_` after the scope (needs a test-only accessor)
- SOC-4 | ASSERT @ S:11739 | `qs_soc.status != kInexact`
- SOC-5 | TRACE @ S:11835 | `soc_f`, `soc_h`, and `soc_ctx.pred_df == mj.ctx.pred_df`
- SOC-6 | ASSERT @ S:11816 | on `kOptimal`: `qp.lower <= qs_soc.x <= qp.upper`, exact
- SOC-7 | TRACE @ S:12074 | label `ACCEPT/SOC` iff `mj.soc_applied`
- SOC-8 | UNIT @ FC:42-44, 67-118 | `judge(reject ctx)` then `retract_last_judgement()` leaves `width()` unchanged

## elastic-ladder.md

- EL-1 | TRACE @ S:11081 | `row.ladder.entry`; the replay recomputes `Eg` (with REC-eg)
- EL-2 | TRACE @ S:11109 | `ladder.entry == kIpqpFallback` iff `mj.fallback_report` engaged
- EL-3 | ASSERT @ S:11110 | `report.usable == (report.qp_status == kOptimal && (closed || reduced || promises_f))`
- EL-4 | ASSERT @ S:11268 | `mj.qs.status == kOptimal`
- EL-5 | ASSERT @ S:11110 | on `kOptimal`: `lo <= p_elastic <= up`, exact
- EL-6 | ASSERT @ S:11268 | `weight_exhausted → qp_status == kOptimal`
- EL-7 | UNIT @ SER:232-258 | `elastic_project(…, carry_multipliers = false)`: `lambda_e`, `lambda_i`, `z` all zero
- EL-8 | TRACE @ S:11209, 11224, 11253 | labels `LADDER_RUNG`, `LADDER_FEASIBLE_EXIT`, `LADDER_RESTORATION/*`
- EL-9 | TRACE @ S:11107 | label `STOP/LADDER`

## restoration-subsolve.md

- RS-1 | UNIT @ RH:129-132 | `restoration_entry_admissible`: `e < M ∧ (e == 0 ∨ a > r)` at each boundary
- RS-1 | TRACE @ S:7368 | refusal message `s ∈ {"nested", "entry_rule"}`
- RS-2 | TRACE @ S:7385 | refusal message `s == "budget"`
- RS-3 | ASSERT @ S:7325 → S:7368, 7385 | snapshot of `x, λ, ev, delta`, the funnel, `entries`, `used`, `accepted_at_resume` unchanged at both `kRefused` returns of that call
- RS-4 | TRACE @ S:7402 | `entries` before and after (`+1` iff not a continuation)
- RS-5 | TRACE @ S:11253, 11504, 12020, 12065 | sub-label `REFUSED/RESUMED/EXITED`
- RS-6 | ASSERT @ S:7711 | `phase.counters.major_iters >= 0` and the phase's `max_iterations >= 1`
- RS-7 | TRACE @ S:8587 | `feasible_resume`, `reduction_resume`, `h_r`, `box_r`, `excursion_h_in`; the replay recomputes the gate
- RS-8 | ASSERT @ S:8634 | each RS-8 field, including `st.delta >= trust_region_min`; the latch fields unchanged since S:8583 (correction 31)
- RS-9 | TRACE @ S:12534, 12578 | `st.resto.status` ∈ {Infeasible, NumericalError, IterationLimit, Stalled, WorkLimit, TimeLimit, Interrupted}
- RS-10 | TRACE @ S:8514 | reason `kRestorationNonFinite` and `moved_x == false`
- RS-11 | ASSERT @ S:8888 | `moved_x → (Infeasible ∧ certified) ∨ stopped_in_recovery ∨ gates_r.no_worse_than(entry_gates)`
- RS-12 | ASSERT @ S:8435 | `escapes_this_entry <= max_restoration_escapes`
- RS-13 | ASSERT @ S:7322 | a recursion-depth counter `<= 1`; and @ S:7370, `!continuation` when the budget refusal fires (correction 33)
- RS-14 | UNIT @ S:8121-8133 | a model throwing inside restoration: `kInterrupted` via `record_interrupted_solve`, `restoration_iters` includes the folded phase
- RS-15 | TRACE @ S:8902 | `interrupted`, `stopped_in_recovery`, `moved_x`
- RS-16 | TRACE @ S:11253, 11504, 12020, 12065 | one row per requester, `restoration_entered == (outcome != kRefused)`
- RS-17 | ASSERT @ S:7671 | `ropts` passes `validated` and `ropts.trust_region_min == opts_.trust_region_min`

## equality-basis.md

- EQ-1 | ASSERT @ S:9110 | inside `drop_row_coordinate_carries`: `x`, `λ`, `delta` unchanged
- EQ-2 | TRACE @ S:10304 | `equality_basis.split_changes` delta and `subproblem_is_stale`
- EQ-3 | TRACE @ S:11606 | label `EQB_HANDOFF_ZERO`
- EQ-3 | ASSERT @ S:11606 | `x, λ, delta`, the funnel width, `rejections_at_iterate`, `counted_run_at_iterate` unchanged
- EQ-4 | TRACE @ S:11006 | `recompute_after_qp_failure` returned true
- EQ-5 | TRACE @ S:12380 | `lift_refusal_sites.commit_lift` delta
- EQ-6 | TRACE @ S:11692 | `st.eqb.basis.reduces()` at the SOC build
- EQ-6 | TRACE @ S:7565 | `st.eqb.basis.reduces()` at the restoration rows
- EQ-7 | static check @ S (whole file) | the QP-9 per-field census also shows no write of the EQ-7 fields inside an eqb call (`refresh/hand_off_equality_basis`, `recompute_after_qp_failure` take `st.eqb`, not `st`; `drop_row_coordinate_carries` writes only `have_seed`)
- EQ-7 | ASSERT @ S:10263-10301, 11002-11006, 11602-11606 | snapshot compare of the EQ-7 fields around each eqb call (runtime cross-check)
- EQ-9 | TRACE @ major start, S:10304, S:11006, S:11602 | `eqb.on` at each point; the replay asserts `on` never rises after S:6302 and is `false` after S:11606
- EQ-9 | static check @ S (whole file) | census of `eb.on =` / `eqb.on =` writes: S:4781, 4791, 4802 write `false`; S:6302 is the only other

## multiplier-proposals.md

- POL-1 | TRACE @ S:10079 | `stationarity_polishes` delta
- POL-2 | ASSERT @ S:10099 | `st.x` unchanged across the block; `mj.kkt` equals a fresh `measure_kkt`
- POL-3 | TRACE @ S:10179 | limit sub-label `/GUARD` only after a refusal with `guard_stalled`
- POL-4 | UNIT @ S:13409-13455 | a model with an infinite Hessian at a KKT point: label `HF_CERT`
- POL-5 | ASSERT @ S:10084, 13439 | each factorization addend `>= 0`

## environment.md

- ENV-1 | TRACE @ S:9485 | the callback action per row (in-tree identity S:9526-9531 already asserted)
- ENV-2 | static check @ S:9097-12596 | `stop_requested()` occurs exactly at S:10157 and S:12255 in `run_major` and the caller arm (plus S:8300-8311, 8111-8112 in restoration)
- ENV-3 | TRACE @ S:10415, 10628, 11107 | labels `STOP/BUILD`, `STOP/DISPATCH`, `STOP/LADDER`
- ENV-4 | TRACE @ S:10179 | limit sub-label `/TIME`
- ENV-5 | UNIT @ S:9540-9548 | a callback answering `kStop` on every row: the terminal status is unchanged by the terminal row
- ENV-6 | TRACE @ S:12255-12286, 12413-12443, 12515-12594 | final status and the last label's suffix
- ENV-7 | UNIT @ S:8029-8096 | a callback stopping at depth 1: parent `interrupted` and `stopped_in_recovery`
- ENV-8 | TRACE @ S:7322, 8902 | `interrupted` before and after each `enter_restoration`

## floating-point.md

- FP-1 | ASSERT @ S:9584 | `st.delta >= opts_.trust_region_min`
- FP-1 | ASSERT @ S:10971 | `st.delta >= opts_.trust_region_min`
- FP-1 | ASSERT @ S:12035 | `st.delta >= opts_.trust_region_min`
- FP-1 | TRACE @ every push | `row.tr_radius`; replay asserts `>= trust_region_min` (with KM-5)
- FP-2 | ASSERT @ S:12319 | `old <= st.delta ∧ st.delta <= trust_region_max`
- FP-3 | ASSERT @ S:8616 | `st.delta >= trust_region_min`
- FP-4 | ASSERT @ S:6193 | `trust_region_min <= delta <= trust_region_initial` (before S:6194, the `sqp.trust_region_reset` write; the identity off the key)
- FP-5 | ASSERT @ S:6194, 8616, 9584, 10971, 12035, 12322 | `!std::isnan(st.delta)`
- FP-6 | TRACE @ every push | `box_violation_inf(x)`; replay asserts `<= 16·ε·scale` outside F1 commits and `<= feasibility_tol` after F1
- FP-7 | TRACE @ S:11592 | `step_norm`, `region_limited`, `zero_step`; the replay recomputes `zero_step`
- FP-8 | UNIT @ S:1371-1375 | `trust_region_floor_exit_applies`: NaN pred, NaN f, `±inf` f, boundary
- FP-10 | UNIT @ FC:51-55 | `FunnelStrategy::judge` with each context field NaN or `±inf`: `kReject/kNonFinite`
- FP-11 | TRACE @ S:12074 | `width()` before and after each accept (witnesses only)
- FP-13 | TRACE @ S:11408 | label `FAILURE_STEP` with `pred`, `h_trial`, `violation_l1`
- FP-14 | ASSERT @ S:7675 | `eff_max_iter - spent <= INT_MAX`
- FP-15 | UNIT @ SI:628-629, S:1373, 8273-8276 | each gate helper with NaN inputs refuses
- FP-16 | TRACE @ S:8587 | `h_r`, `excursion_h_in`, `box_r`
- FP-17 | UNIT @ TRH:37-53 | `trust_region_grows`: each rule, NaN pred, infinite delta, failure step
- FP-18 | static check @ S (whole file) | `st.delta` is written only at S:6190, 6192, 6194 (alias S:5796), 8616, 9584, 10971, 12035, 12318, 12322; the aliases at S:6336, 6689 are read-only

## NOT ASSERTABLE (listed for completeness; no Linux work)

QP-11, EV-9, LA-6, LA-7, SO-1 (already covered by `-Wswitch`), SO-9, SOC-9, EL-10, RS-18, EQ-8,
ENV-9, FP-9, FP-12.

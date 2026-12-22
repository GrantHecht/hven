# LINUX-WORKLIST: the v0.2.1 work order for the SQP conformance replay

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). Status,
per phase (updated 2026-12-18): P1 items: the P1 sheet revisions are REVIEWED 2026-12-18 (second
independent review, `README.md` "Second independent review: the P1 revisions"), and the P1 lines
of this file were **sampled 2026-12-18 (about one third)** by that review, the rest not checked;
the P2 items
REVIEWED 2026-12-16 with the P2 sign-off (the P1 revisions of the sheets that `README.md`'s status
line lists, the labels table made final among them, keep the status given there); the P3 items
(QP-3, EL-5, SOC-6 and SO-3 re-pinned, RS-19..RS-21, P3-SUB, the `box.md` items and BOX-COMMIT)
REVIEWED 2026-12-17; the P4 and P5 items (P4-*, P5-*) REVIEWED 2026-12-18, at the final review of
the P3-P5 package, whose riders also restated the QP-3, SO-3, RS-19, RS-21 and BX-1 lines; the
items of the eight base sheets (`model-evaluation.md`, `linear-algebra.md`, `kkt-measurement.md`,
`second-order-probe.md`, `soc-subproblem.md`, `elastic-ladder.md`, `multiplier-proposals.md`,
`environment.md`) REVIEWED 2026-12-18, with that review's riders applied (`README.md`, "Independent
review of the base sheets"; KM-2b added, LA-4 moved to the NOT ASSERTABLE list). The bounds re-pin to the final code pin `af040ad00` (UNREVIEWED (bounds re-pin statements, 2026-12-18)) adds the lines marked so (QP-10b, QP-16, QP-17, EV-10, KM-7, EL-11, RS-23, BX-3′, BX-4′, BX-6, BX-7, and BX-8 from its fix round) and annotates P4-RG-B2 and FP-6, all with `af040ad00` anchors (final anchor pass, `README.md` correction 40); every other line keeps pin `907091f84`. This
file is condition C2 of the P0 approval.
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
- LBL-3 | TRACE @ S:11918 (inside `if (admitted)`), read at S:12074 | an explicit `slack_reset_admitted` flag; label `ACCEPT/SLACK_RESET` iff it is set (makes the label observable directly; the verdict-rewrite census it was introduced to replace is [R] since 2026-12-18: writes S:11658, 11839, 11919)
- LBL-4 | TRACE @ S:12255, inside each branch | the suffix `·STOPPED` inside the C0 branch (S:12256-12286) and `·COMMIT` after S:12291; never re-read the token after the branch

## Readings the P1 model records (`Ans` fields marked RECORDED)

- REC-kf | TRACE @ S:9625 | `mj.kkt.finite` from the S:9606 measurement (before any P5 re-measure)
- REC-converged | TRACE @ S:10171, before the exit test (moved 2026-12-18 at the review from S:10179, inside the exit branch S:10171-10179, where a major that wrongly computed `converged = false` was never traced) | `mj.converged` after P5 and P7 (with KM-4)
- REC-within | TRACE @ S:9372 | `mj.feasibility_gates().within(feasibility_tol)`
- REC-resid | TRACE @ S:9757 | `max(kkt.residual(), kkt.complementarity)` when `full_step_funnel != nullptr`
- REC-limit | TRACE @ S:10179 | the first true of `probe/work/stall/time/guard` and whether the arm is `kFinishBudgetBest`
- REC-token | TRACE @ S:10157 | `token_stop`
- REC-qf | TRACE @ S:10352 | `subproblem_data_finite(st.qp)` after B1 and any B2
- REC-b2 | TRACE @ S:10340 | B2 fired (`nonfinite_box_projections` delta)
- REC-s123 | TRACE @ S:10414, 10627, 11106 | `stop_flag_set(qp_stop_)` at each poll
- REC-eg | TRACE @ S:11079, before the test (moved 2026-12-18 from S:11081, inside the `Eg`-true branch, where the false case was never emitted) | `Eg` with its three predicates `e2_termination_to_elastic`, `bound_refusal_to_elastic`, `rungs_exhausted_to_elastic`
- REC-inbox | TRACE @ S:10945, 11017, 11378 and 11434 (the first three added 2026-12-18: the conjunct is also read by `Eg`, S:10945 and 11017, and by `F1g`, S:11378, not only on the routed-failure path S:11434) | `qp_failure_is_retryable`'s box-with-`feasTol` conjunct (S:1327-1331) at each read
- REC-rung-in | TRACE @ S:10961, inside the `next_rung` lambda before its return (moved 2026-12-18 from S:10963, outside the lambda, which ends at S:10962), at every call | the `RetryRungInputs` fields (`used`, `window_active`, `step_inf`, `shrunk_radius`, `warm_nonempty`, `walk_owned`, `dependent_or_zero_motion`, `retry_regularization(ρ) != ρ`)
- REC-ovr | TRACE @ S:11657 | `elastic_step_requests_restoration(…)`
- REC-eqb | TRACE @ S:11602 | `st.eqb.on`, `st.eqb.suspect`
- REC-sr | TRACE @ S:11912 | `slack_reset_admits`'s parent-violation test, and `ev_reset.all_finite`
- REC-tokC | TRACE @ S:12255 | `budget.stop.stop_requested()` at the commit poll
- REC-cb | TRACE @ S:9011 | the callback action at this major's path-ending push

## qp-subproblem.md

- QP-1 | ASSERT @ S:10782 | `mj.qs.status != QpStatus::kInexact`
- QP-2 | ASSERT @ S:11558 | `mj.qs.x.size() == st.n` (enforced by the answer guard S:10893 since `69dd2182c`; a cross-check, expected never to fire)
- QP-3 | ASSERT @ S:10908 (pin `907091f84`; re-pinned and restated 2026-12-17: S:10757 was the `ef0cc6796` line) | on `kOptimal`, after the answer guard (S:10893) and the stagnation projection (S:10900-10907): for every `i` with `qs.x(i) < qp.lower(i)`, `(qp.lower(i) - qs.x(i)) / max(1, |qp.lower(i)|, m) <= epsQP`, and symmetrically above `qp.upper(i)`, with `m` the certificate's own `xmag` (`‖qs.x‖∞` under `hessian_mode = kExact`; under `kLbfgsDamped` the lifted primal's norm, read in `QnLiftBridge::solve` before the un-lift, qn_lift_bridge.cpp:244-268); `epsQP = max(10 * qp.feasibility_tol, 0.1 * common.feasibility_tol)` (the relative reading the certificate gives; NOT the exact box). ROUTE-AWARE (2026-12-18): on the one [I] route, the SSN tier's own answer kept when its refinement is refused (the route the TRACE below records), the bound is `max(epsQP, fb_tol)` with `fb_tol = min(common.optimality_tol, common.feasibility_tol)` (S:12693; ssn_engine.cpp:251), not `epsQP`
- QP-3 | TRACE @ S:10908 (pin `907091f84`) | per routed answer, the certificate's scale `max(1, |bound|, m)` at each violated bound (`m` as in the ASSERT above), `qp_mode` and `hessian_mode`; the replay records the largest scale per run (`StepScale`'s `S`) and the routes the answer took (walk certificate, `kInexact` promotion, face refinement, the SSN tier's own answer)
- QP-4 | TRACE @ S:10908 | `max_i |qs.x(i) - c_i|` (NaN-propagating max) and `w = min(Δ, qp.trust_region_radius)`, `c_i = clamp(0, lower_i, upper_i)`; replay asserts `max_i |qs.x(i) - c_i| <= w*(1 + tol)` (stated relative tolerance `tol`; no ratio: `w = 0` is legal, OC:164, and the assert is then exact; `w` may be `+inf`, then vacuous for non-NaN `qs.x`)
- QP-5 | UNIT @ S:1314-1333 | `qp_failure_is_retryable`: boundary at exactly `lower - tol`/`upper + tol`, NaN entry, mis-sized `x`, each status
- QP-6 | ASSERT @ S:10782 | each `qs.counters.diagnostics` field read by routing is `>= 0`
- QP-7 | UNIT @ S:1377-1397 | `project_onto_subproblem_box`: the post-image lies in `[lower, upper] ∩ window`
- QP-7 | ASSERT @ S:10907 | after the stagnation projection: `lower <= qs.x <= upper`
- QP-8 | ASSERT @ S:10573 | the added `minor_iters` and `factorizations` are `>= 0`
- QP-8 | ASSERT @ S:10721 | the cap retry's added counters are `>= 0`
- QP-9 | static check @ S (whole file; aligned with the row 2026-12-18) | per-field write census: `x`, `lambda_e/i`, `ev`, `delta`, the strategy mutators (the funnel state), `rejections_at_iterate`, `counted_run_at_iterate`, `qp_failures_in_a_row`, `retry_rungs_used`, every field of `rollback`, `fs` and `full_step_funnel`, every field of `st.resto`, `steps_accepted`, `seed`/`have_seed` have no write site in the dispatch S:10418-10907, the tier bodies S:6330-7027 or `solve_with_walk` S:7037-7082 (the last two added 2026-12-18: the aliases live there); the census sites are the row's anchors
- QP-9 | ASSERT @ S:10417 → S:10908, and S:10417 → S:10628 (the second added 2026-12-18: the dispatch's stop exit, before `abandon_stopped_qp`, never reaches S:10908) | snapshot of the QP-9 fields at S:10417 equals the fields at the compare site (runtime cross-check of the census)
- QP-10 | TRACE @ S:11292 | `row.region_limited`, `row.radius_binding`, `row.cap_binding`
- QP-12 | replay configuration @ S:10848-10858 | any replay asserting QP-3 or QP-4 runs with `perturb_restoration_walk_step == 0`
- QP-13 | UNIT @ S:1339-1364 | `choose_retry_rung`: the returned rung is never in `in.used`; each rung's own precondition (shrink: cuts; cold: warm non-empty; algebra/reg: walk-owned; reg: dependent-or-zero and a changed value)
- QP-14 | UNIT @ S:1241-1249 and `qn_lift_bridge.cpp:135-145` | `predicted_decrease` (both forms) returns a non-finite value for a `p` holding `inf`, `-inf` or NaN, including at an entry with `g_i = 0`
- QP-14 | ASSERT @ S:11568 | `!mj.qs.x.allFinite() → !std::isfinite(mj.ctx.pred_df)`
- QP-15 | ASSERT @ S:11558 | `mj.qs.x.size() == st.n && mj.qs.x.allFinite()` (follows E3, so it also checks the projected answer). ENFORCED BY CODE since `69dd2182c` ([R]): the answer guard `demote_unusable_optimal_answer` (S:10893; rungs S:2200, 2218; SOC S:11738) demotes such an answer to `numError` first, so this assert is a cross-check of the guard and is expected never to fire
- QP-10b | ASSERT @ S:11563 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | `row.region_limited == region_limited_after_pins(qs_before_release, st.step_limit_sides)`, the answer saved before S:11554
- QP-16 | TRACE @ S:11103 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | per optimal answer: the five conjuncts of `projection_zeroes_step` (S:7256-7272), the fallback exclusion (S:11085), the probe's verdict, the post-refusal status, `‖p'‖∞`, the `sqp.box_projection_refused_steps` delta; the replay recomputes the test and, on a refusal, `next_rung`'s inputs from the projected step
- QP-17 | TRACE @ S:11885 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | `step_changed`, the raw and projected norms, `projected_zero_commit`, and whether the step was zeroed (`x_trial == st.x`); the replay recomputes the zeroing guard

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
- EV-8 | ASSERT @ S:12365 | `constraint_violation_l1(st.ev) == mj.ctx.h_new` (bitwise). This site misses the SOC commit (S:12338); P4-EV-8 @ S:12381 below covers both branches and supersedes it (cross-reference added 2026-12-18)
- EV-10 | TRACE @ S:11885 and at the next major's S:10178 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | on a probe-route zero commit: the probe's `CT` verdict on the held bundle and the next major's verdict at the same `x` and the committed prices; a difference is a counterexample to EV-10 on that run (the row is a named hypothesis, not a code fact)

## linear-algebra.md

- LA-1 | static check @ S:9097-12596, comments stripped (exact regex since 2026-12-18; a literal `Factor` also matched `kFailureStepViolationFactor`, S:11388, and `kTrGrowFactor`, S:12318) | no match of the extended regex `\b(Dense)?(SymmetricFactor|FactorizeOutcome|Factorization|FactorEvidence|FactorSession|FactorArm)\b|\bInertia[A-Za-z]*\b|\bLinearStatus\b` (the `hven/linear` type names; it matches 0 code lines in the range and 4 elsewhere in S at the pin)
- LA-2 | UNIT @ S:10086-10116, 13435-13455 | a `dense_policy` forcing factorization failure: no adoption, `stationarity_polish_adoptions` unchanged
- LA-3 | UNIT @ SO2C:1213-1291, 1389-1395 (re-cited 2026-12-18; was SO2H:121, 180-183) | an injected decomposition failure yields `kLimited/kNumerical`, never `kRefuted`
- LA-5 | ASSERT @ S:1571, 1583, 1815, 2220, 6946, 7713, 8326, 10084, 10573, 10721, 11757, 13439 (S:1571, 1583, 1815, 2220, 6946 added 2026-12-18 at the review: the complete census of the solve's `factorizations` addends; QP-8's and POL-5's sites are subsets) | each `factorizations` addend `>= 0`

## kkt-measurement.md

- KM-1 | ASSERT @ S:9606 | a second `measure_kkt` on the same arguments is bitwise equal, and the evaluation counters do not move
- KM-2 | ASSERT @ S:9625 | `!mj.kkt.finite → isnan(stationarity) ∧ isnan(feasibility) ∧ isnan(complementarity)`, and `!st.ev.all_finite → !mj.kkt.finite`
- KM-2b | ASSERT after S:8486, before the S:8487 test (added 2026-12-18 at the review: the restoration read-back, measured at S:8205-8206 and consumed at S:8487, is not covered by the S:9625 site) | when `x_r.allFinite()`: `!kkt_r.finite → isnan(kkt_r.stationarity) ∧ isnan(kkt_r.feasibility) ∧ isnan(kkt_r.complementarity)`, and `!ev_r.all_finite → !kkt_r.finite` (with `x_r` not finite the read-back is the default `SqpKkt{}`, S:8208, and S:8487's first disjunct exits) *(2026-12-22, reviewed 2026-12-22 by an automated reader, which proposed most of the wording; the code AFTER a change that is decided and not merged yet, README item 42: the implication to NaN holds for all residuals if `rowsFin` is false. If only `objFin` is false, `feasibility` is measured from the constraints, and `stationarity` is NaN if the gradient is not finite. The last implication, `!ev_r.all_finite → !kkt_r.finite`, is then about `rowsFin ∧ objFin` in the place of `kkt_r.finite`.)*
- KM-3 | UNIT @ SI:630-652 | `FeasibilityGates`: NaN on each side, `caller_guard` both ways; `within → engine_within`
- KM-4 | TRACE @ S:10171, before the exit test (moved 2026-12-18 from S:10179, inside the exit branch) | `tested_stationarity/feasibility/complementarity`, `dual_sign` and `converged` on every major that reaches the test; the replay recomputes the four conjuncts
- KM-5 | TRACE @ every push | `row.violation_l1` and `row.tr_radius`; replay asserts `tr_radius >= trust_region_min` and judge `h_old == violation_l1`
- KM-6 | TRACE @ S:10171, before the exit test (moved 2026-12-18 from S:10179) | the tested readings equal the readings of the `kkt` the test read (re-taken after S:9796 and S:10097)
- KM-7 | TRACE @ S:11089, S:11365 and S:10178 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | the probe's verdict and the top-of-loop verdict before the polish, each with `measure_kkt`'s inputs, `mj.caller_row` and `caller_guard`; the replay recomputes both with one function and flags a B2 major (the probe's caller row is pre-B2)

## second-order-probe.md

- SO-2 | ASSERT @ S:8333 | `refuted → so.h_escape < so.h0 ∧ so.x_escape.size() == n`
- SO-3 | ASSERT @ S:8333 (pin `907091f84`; re-pinned 2026-12-17: S:8201 was the `ef0cc6796` line) | `refuted ∧ lb - ε <= x_r <= ub + ε → lb - ε <= x_escape <= ub + ε` componentwise at the run's tolerance `ε`, `x_r` the probe's base point (`check.x = reading.x`, S:8280; the ε-form of P3: the base point may itself be only `ε`-close, and the antecedent on it was added 2026-12-18). `lb`, `ub` the effective box `seam.lower()/upper()`; the checker itself reads `resto_base`'s DECLARED box (`check.model = &resto_base`, S:8279), which lies inside the effective one, so a point it keeps in the declared box is in the effective box
- SO-4 | UNIT @ SO2H:121-124; SO2C:204-221, 1357-1358, 1383-1384, 1400-1416 (restated 2026-12-18) | (a) an injected throw or non-finite value in the base-point or Jacobian evaluation yields `kLimited/kEvaluationFailed`; (b) in a probe value evaluation it never yields `kRefuted` with that point as `x_escape` (the value reads `+inf` and the candidate is dropped)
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
- SOC-6 | ASSERT @ S:11816 (pin `907091f84`; re-pinned and restated 2026-12-17: S:11652 was the `ef0cc6796` line) | on `kOptimal`: the relative reading of QP-3 for `qs_soc.x` against `soc_qp.lower/upper` (the major's step box), at `epsQP`
- SOC-7 | TRACE @ S:12074 | label `ACCEPT/SOC` iff `mj.soc_applied`
- SOC-8 | UNIT @ FC:42-44, 51-55, 67-118 | `judge(reject ctx)` then `retract_last_judgement()` leaves `width()` unchanged

## elastic-ladder.md

- EL-1 | TRACE @ S:11079, before the test (restated 2026-12-18) | each of the four `Eg` disjuncts and their inputs (`mj.qs.status`, the five diagnostic counters, `walk_owns_this_qp`, `stop_phase_on_qp_failure_`, `qp_failures_in_a_row`, `qp_failure_is_retryable(st.qp, …)`, `linearization_violated`, `next_rung()` with REC-rung-in's fields); the replay recomputes each predicate, not only the disjunction, and checks `row.ladder.entry` on the majors that enter (with REC-eg)
- EL-2 | TRACE @ S:11109 (restated 2026-12-18; the earlier check was near-tautological, `entry` being computed from the same `mj.fallback_report`, S:11083) | `mj.fallback_report` engaged at S:11098 and the `elastic_activations` delta across S:11098-11105; the replay asserts delta `== 0` iff the fallback's ladder result was consumed, `>= 1` otherwise (S:2126)
- EL-3 | ASSERT @ S:11110 | `report.usable == (report.qp_status == kOptimal && (closed || reduced || promises_f))`
- EL-4 | ASSERT @ S:11268 | `mj.qs.status == kOptimal`
- EL-5 | ASSERT @ S:11110 (pin `907091f84`; re-pinned and restated 2026-12-17: S:10959 was the `ef0cc6796` line) | on a usable ladder: the relative reading of QP-3 for `p_elastic` against the step box, at `epsQP`, with the elastic QP's own `‖x‖∞` (slacks included) as the magnitude; replay configuration `advanced.elastic_rung_engine = kWalk` (the default, the EL-5 scope; under `kTier` the row is not claimed, 2026-12-18)
- EL-6 | ASSERT @ S:11110 (moved 2026-12-18 from S:11268, on the usable branch, where it could never fail) | `report.weight_exhausted → report.qp_status == kOptimal`
- EL-7 | UNIT @ SER:232-258 | `elastic_project(…, carry_multipliers = false)`: `lambda_e`, `lambda_i`, `z` all zero
- EL-8 | TRACE @ S:11209, 11224, 11253 | labels `LADDER_RUNG`, `LADDER_FEASIBLE_EXIT`, `LADDER_RESTORATION/*`
- EL-9 | TRACE @ S:11107 | label `STOP/LADDER`
- EL-11 | TRACE @ S:11380 and S:11418 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | the gate (`ladder_usable`, `violation_l1 ≤ feasibility_tol`), the test's conjuncts on the projected elastic answer, the probe's verdict, `ladder_usable` after, and `have_p`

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
- RS-10 | TRACE @ S:8514 | reason `kRestorationNonFinite` and `moved_x == false`; after the change of README item 42 (decided, not merged yet; 2026-12-22, reviewed 2026-12-22 by an automated reader) also: a `kRestorationNonFinite` with finite constraint data never has a phase that claims infeasibility, and an `Infeasible` with a missing `f` always has one
- RS-11 | ASSERT @ S:8888 | `moved_x → (Infeasible ∧ certified) ∨ stopped_in_recovery ∨ gates_r.no_worse_than(entry_gates)`
- RS-12 | ASSERT @ S:8435 | `escapes_this_entry <= max_restoration_escapes`
- RS-13 | ASSERT @ S:7322 | a recursion-depth counter `<= 1`; and @ S:7370, `!continuation` when the budget refusal fires (correction 33)
- RS-14 | UNIT @ S:8121-8133 | a model throwing inside restoration: `kInterrupted` via `record_interrupted_solve`, `restoration_iters` includes the folded phase
- RS-15 | TRACE @ S:8902 | `interrupted`, `stopped_in_recovery`, `moved_x`
- RS-16 | TRACE @ S:11253, 11504, 12020, 12065 | one row per requester, `restoration_entered == (outcome != kRefused)`
- RS-17 | ASSERT @ S:7671 | `ropts` passes `validated` and `ropts.trust_region_min == opts_.trust_region_min`
- RS-19 | TRACE @ S:8633 and S:8902 (pin `907091f84`) | `box_violation_inf` of the entry point, the candidate and `x_r`; the replay asserts: entry and candidate within `runTol` → `x_r` within `runTol`, with `runTol = max(boxTol, εQP · S)` (`S` the run's largest certificate scale, from the QP-3 TRACE), the tolerance RS-19 and `box_reach_depth1` read (corrected 2026-12-18: it read `boxTol`)
- RS-20 | UNIT @ SER:345-432 (pin `907091f84`) | `RestorationModel`: `original_x(y) == y.head(nx)`, the bounds `[lower, upper]` on the x-block and `[0, +inf)` on the slacks, the start's slacks `>= 0`
- RS-20 | TRACE @ S:8122 (pin `907091f84`) | the sub-driver's `seam.lower()/upper()` on the x-block equal the parent's `seam.lower()/upper()` bitwise, and on the slacks equal `[0, +inf)` (the `HeadWrap` fields, [R] by reading since 2026-12-17; this trace confirms them per entry)
- RS-21 | static check @ S (whole file; pin `907091f84`; census completed 2026-12-17, the `out.x` writes 2026-12-18) | `finish(` is called only at S:12208 (`finish_best`, `st.mb.x`), 12277, 12432, 12495, 12534, 12578 (each `st.x`); the one exit that bypasses `finish`, the non-finite exit, sets `st.out.x = st.x` (S:9636-9637) and returns through `kFinishManual` (S:9693 → 12402-12412), which returns `st.mb.x` through `finish_best` when `best_applies` holds (S:12405-12406) and `st.out` otherwise (S:12408-12412); `record_interrupted_solve` (S:13491, exception unwinding, out of scope) also returns `st.x`. The other `out.x` writes, S:4279 (`map_column_scaled_answer`, via S:4640) and S:13540, run only with a column layer, which the sub-driver never has (`column_scaling = kOff`, S:7604)
- RS-21 | TRACE @ S:13108 and S:12412 (pin `907091f84`; S:12412 added 2026-12-18: the `kFinishManual` return when `best_applies` fails, S:12230-12236, bypasses `finish`) | the returned point equals `st.x`, the terminal state's `x` or `st.mb.x`
- **P3-SUB** | TRACE @ S:8122 (first solve), S:8173 (regularized restart), S:8440 (escape restart), and LBL-0 on the sub-driver's own push sites (pin `907091f84`) | per restoration entry, emit the chain: for each link, its start point (the wrapper start's x-block), its returned point (`run_phase`'s `x_r` before S:8516) and the sub-run's per-major leaves. The replay asserts: (i) the first link's start is `clamp(x_entry)` or `x_entry` or the accepted candidate (RS-20, EV-7); (ii) each later link starts at the previous link's returned point (restart) or at the probe's escape point (escape, SO-3); (iii) every sub-major matches its `Major` constructor under `subRunCfg` with the guard true on the recorded readings (LBL-0); (iv) the entry's `x_r` is the last link's returned point mapped by `original_x` (SER:430-432). A failure of (i)-(iv) is a counterexample to `SubRefines` on that entry.
- **P4-RG-B2** | *(UNREVIEWED (bounds re-pin statements, 2026-12-18): at `af040ad00` Rg-B2 is a theorem along every run from an in-box start, `rgB2_reach` with BX-4′, `notes/sqp-bounds-repin-statements.md` B.5; the trace stays the check for a start left off the box under `project_start_point = false`.)* TRACE @ S:10314-10330 (pin `907091f84`) | per major, whether the B2 bound projection fired (`!subproblem_data_finite(st.qp)` at S:10314 and the projected point; the BX-4 trace carries the points). The replay fixes `K₀` by the rule below BEFORE reading the checked span, then asserts **Rg-B2** on rows `K₀..N-1`: no B2 at any of them. A B2 there is a counterexample to Rg-B2 on that run (`RegimeU`, `SqpDriverSr2`). It also lists the last B2 index of each solve (informational).
- **P4-RG-Z** | TRACE @ S:11590-11592 and the `ACCEPT/ZERO·COMMIT` push (pin `907091f84`) | per major, `zero_step`, `mj.row.region_limited`, the step's inf-norm and `qp.feasibility_tol`, and the leaf. The replay fixes `K₀` by the rule below BEFORE reading the checked span, then asserts **Rg-Z** on rows `K₀..N-1`: no `ACCEPT/ZERO·COMMIT` at any of them. It also records, at each zero-step commit in the span, whether the next major's exit test finds convergence, and classifies the violation as NEAR-CONVERGENCE (the solve's next exit test converges) or FAR. **What a violation concludes about the theorems: nothing.** At positive tolerances a converging solve is outside the hypotheses of `sr2_unbounded` / `sr2_h_tendsto` (the zero-step test eventually fires on every convergent tail, `SqpDriverSr2`, "Convergent runs"), so a NEAR-CONVERGENCE violation is the expected end of such a solve and neither confirms nor refutes them; it refutes only the claim that the run satisfies Rg-Z. A FAR violation is a counterexample to Rg-Z on a run that had not converged, and is the case worth investigating.
- **P4-RG-RA** | TRACE @ S:8567-8585 (pin `907091f84`) | per resume, `feasible_resume`, `reduction_resume`, `h_r` (S:8516), `excursion_h_in` and `restoration_resume_reduction`; the counter `restoration_reduction_resumes` (S:8585). The replay fixes `K₀` by the rule below BEFORE reading the checked span, then asserts **Rg-RA** on rows `K₀..N-1`: every resume there satisfies `h_r <= restoration_resume_reduction * excursion_h_in` (the inequality `ReductionArm` reads; a feasibility-arm resume that also satisfies it qualifies). A tail resume that fails it is a counterexample to Rg-RA, and `reduction_theorem1` / `reduction_run_never_widens` are then not discharged on that run.
- **The regime index `K₀`, fixed before the replay** (shared by P4-RG-B2, P4-RG-Z, P4-RG-RA; review fix 2026-12-17). The trace emits, per major, `funnel_started` and whether the full-step watch is armed (`st.full_step_funnel != nullptr`, the model's `fs.isSome`) after the major. Rule: **`K₀` = 1 + the first major index `k` after which the solve is started and the watch is disarmed.** In the cold regime (warm full-step off) the watch is never armed, so `K₀ = 1` (the first major after the seed). The rule reads rows `0..K₀-1` only: the replay reads the rows in order, writes `K₀` to its output the moment the rule fires, and only then reads rows `≥ K₀`; `K₀` is never revised. It needs no knowledge of the rest of the solve, because the seed is the first major only (`started_after_first`) and "started and disarmed" is absorbing (`fs_disarm_absorbing`), so no watchdog revert can follow (`wd_needs_arming`); a revert in rows `≥ K₀` would contradict those theorems and is flagged as a model-conformance FAILURE, not absorbed by moving `K₀`. If the watch is never disarmed (warm full-step regime, Rg-FS failing), the solve is marked NOT IN SCOPE (Rg-FS) and the three checks assert nothing on it; such a solve is counted and listed, never counted as a pass.
- **P4-RS-22** | ASSERT right after S:8516 (pin `907091f84`; moved 2026-12-18 from S:8611, which only the resume reaches) | `h_r == constraint_violation_l1(ev_r)` (bitwise, recomputed) and `h_r >= 0` when finite: the RS-22 row `SqpDriverSr2` assumes. Every path that reads `h_r` passes the site: the resume (which installs that `ev_r` unchanged, `st.ev = std::move(ev_r)`, S:8597) and the general exit; the non-finite exit returns at S:8514, before `h_r` exists. Drafted in the P4 notes (§2.2); a row of `restoration-subsolve.md` since 2026-12-18 (RS-22, REVIEWED 2026-12-18).
- **P4-EV-8** | ASSERT @ S:12381 (pin `907091f84`; placed 2026-12-18 after the commit's branch closes at S:12380: the earlier "after S:12364" is inside the direct branch, and the SOC commit installs its bundle at S:12338) | the EV-8 assert re-anchored for P4's opened form (`RefConform.commitEv`, `.failEv`; row EV-8 (opened) of `model-evaluation.md` since 2026-12-18): `constraint_violation_l1(st.ev) == mj.ctx.h_new` and `st.ev.f == mj.ctx.f_new`, bitwise, on the direct, SOC and failure-step commits.
- **P4-EV-4** | UNIT @ S:678-692 (pin `907091f84`; added 2026-12-18) | the EV-4 unit test re-anchored for P4's opened form (`RefConform.hnn`; row EV-4 (opened) of `model-evaluation.md`): besides the EV-4 cases, every finite `constraint_violation_l1` result is `>= 0`. No ASSERT: nonnegativity holds by construction.
- **P4-ZS-READ** | TRACE @ S:11590-11592, S:11602-11618, the `ACCEPT/ZERO·COMMIT` push, and S:10017-10035 at the next major (pin `907091f84`; added 2026-12-17 with §2.12 of `sqp-driver-p3p5-statements.md`, then a statement draft, PROVED and REVIEWED 2026-12-18) | per zero-step leaf, the leaf (`EQB_HANDOFF_ZERO`, `RESTORE_VERDICT/ZERO_ELASTIC`, `ACCEPT/ZERO`); for `ACCEPT/ZERO·COMMIT`, the QP's own stationarity and row residuals at the step, then the next major's four convergence conjuncts (`kkt.stationarity`, `engine_within`, `kkt.complementarity`, `dual_sign_within`) and the caller-unit guard. Per `ACCEPT/F`/`ACCEPT/H` commit: `region_limited`, the step's inf-norm, the radius, the active trust-region pins, and `caller_step_limit` (`HonestRL` is scoped to `caller_step_limit ≤ 0`; added 2026-12-17). The replay asserts the `HonestRL` reading as D3 reads it (corrected 2026-12-18): `region_limited → ‖p‖∞ ≥ min(trust_region_min, qp.feasibility_tol)`, caller step limit off. It does NOT assert `‖p‖∞ = Δ` or `‖p‖∞ ≥ Δ`: IPQP and SSN centre the window at `clamp(0, lo, up)` (`src/qp/ipqp/ipqp_engine.cpp:465-468`; S:12855-12859) and the walk at the clamped warm seed (`src/qp/walk/walk_engine.cpp:779-780`, `:4347-4362`), so a pin can sit at `lo + Δ` or around a seed, and the engines flag a trust-region row active with a positive slack (`src/qp/ssn/ssn_engine.cpp:1366-1380`; `ipqp_engine.cpp:3086-3089, 3135-3138`), so `‖p‖∞` can sit a slack below `Δ`; the ratio `‖p‖∞/Δ` and the window's centre per flagged commit are recorded, informational. At `Δ = +inf` it records `qp.trust_region_radius` (with the default `+inf` no window is built and `region_limited` is false). It tabulates, per solve, whether the first `ACCEPT/ZERO·COMMIT` is followed by `FINISH_TEST/CONVERGED`, and if not which conjunct failed.
- **P5-RG5-CENSUS** | TRACE, every leaf push (pin `907091f84`; added 2026-12-17, §3.10 of `sqp-driver-p3p5-statements.md`; corrected 2026-12-18, §3.13) | per major, the leaf and the `Regime5` exclusion flags: B2 fired on a measured major, `ROLLBACK`, `FAILURE_STEP`, `elastic_applied`, `soc_applied`, slack reset admitted, a shrink rung (ladder or routed), a `REJECT_SHRINK` with a non-finite judged reading (`JudgedFin`, added 2026-12-17: any of `f_old`, `f_new`, `h_old`, `h_new`, `pred_df` of the judged context non-finite), an `ACCEPT/ZERO·COMMIT`, a commit with the full-step mode armed; and, per major, whether it reverts the watchdog (`WdRev`). Among the zero-step leaves only the `ACCEPT/ZERO·COMMIT` is an exclusion: `Regime5` admits `EQB_HANDOFF_ZERO` (a stay), and `RESTORE_VERDICT/ZERO_ELASTIC` already carries `elastic_applied`. With `e` the index of the last exclusion, the run's `Regime5` entry index is `K₀ = max(K₀(P4), 1 + e)` (`K₀ = K₀(P4)` if none fires), where `K₀(P4)` is the index the P4 rule above ("The regime index `K₀`, fixed before the replay") fixes: it gives `K₀ ≥ 1` and the no-watchdog-revert condition from `K₀` on (`extract_prefix`'s `hK` and `hwd`); a revert at or after `K₀(P4)` is that rule's model-conformance FAILURE, not absorbed here. `K₀` is defined AFTER the fact, from the whole trace: this is a census of where the regime holds, not a conformance check, and nothing it finds is a counterexample. The replay lists, per problem, which exclusions fire, `e`, `K₀` and the number of commits after `K₀`. This is the census the `Regime5` hypothesis of the P5 statements reads.
- **P5-LROWS** | TRACE @ S:11562-11569 (the judged context; corrected 2026-12-18: S:11411-11418 was the `ef0cc6796` line) and the judge call S:11618, with `row.tr_radius`, at every `REJECT_SHRINK` and every `ACCEPT/F`, `ACCEPT/H` commit from `K₀` on (pin `907091f84`; added 2026-12-18, §3.13 of `sqp-driver-p3p5-statements.md`) | per tried radius `Δ` (a rejected rung or the committed rung of a stretch): `Δ`, `pred_df`, `f_old`, `h_old`, `f_new`, `h_new`. Given the constants `ε`, `c₁`, `κH`, `μc`, `ν`, `n`, `m`, `M'` (inputs of the check, not code readings), the replay asserts at every tried `Δ` with `μc·h_old ≤ Δ ≤ ν`: (L3) `pred_df ≥ c₁·ε·min(ε/(1+κH), Δ)`; (L7f) `pred_df − n·M'·Δ² ≤ f_old − f_new`; (L7h) `h_new ≤ ½·n·m·M'·Δ²`; and at every tried `Δ > ν` with `μc·h_old ≤ ν` (L3 above `ν`): `pred_df ≥ c₁·ε·min(ε/(1+κH), ν)`. These are the L-rows of the P5 counts (`regime5_fStretch_count`, `regime5_combined_count`) at the only radii the proofs read them; with them a conforming trial map meeting the whole family exists (the criticality value set to `ε`, which the counts read only through `ε ≤ χ`, the certificate being monotone in `χ`; the values at untried radii chosen freely, `vals_realize`). Every reading is finite there (`JudgedFin` on the rejected rungs; a commit passed the judge's finite guard).
- RS-23 | ASSERT @ S:8343 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | `r.x` sized and finite → `r.x` in `[seam.lower(), seam.upper()]` exactly; the `sqp.box_projected_steps` delta when the clamp moved it

## box.md (pin `907091f84`, added 2026-12-17)

- BX-1 | ASSERT @ S:10412 | at FP-6's tolerance (2026-12-18; the exact comparison is expected to fail by ulps): `qp.lower(i) + x(i) >= seam.lower()(i) - 16*eps*max(1, |seam.lower()(i)|, ‖x‖∞)` and `qp.upper(i) + x(i) <= seam.upper()(i) + 16*eps*max(1, |seam.upper()(i)|, ‖x‖∞)` componentwise for finite bounds, `eps` the double epsilon
- BX-2 | UNIT @ S:1327-1331 | `qp_failure_is_retryable`'s box conjunct at exactly `± feasibility_tol` (the QP-5 unit test)
- BX-3 | ASSERT @ S:10318, 11160 | the clamped vector lies in `[seam.lower(), seam.upper()]` componentwise
- BX-4 | TRACE @ S:10325 | the pre-B2 and post-B2 points; the replay recomputes the clamp
- BX-5 | ASSERT after S:11888 | `x_trial` in the ε-box → `x_reset` in the ε-box, at the run's tolerance `ε` (sub-driver, `restoration_slack_reset` on)
- BOX-COMMIT | TRACE @ S:12337, 12359 (pin `907091f84`, added 2026-12-17) | `box_violation_inf` of the committed point in caller units, per accept commit, with `qp_mode` and the routing of the answer; the evidence channel of the box FINDING (`notes/sqp-driver-p3p5-statements.md` §1.12): a commit off the box beyond `common.feasibility_tol` reproduces it. The code side (reproduce on an engine, then clamp at commit) is registered for a later release
- BX-3′ | UNIT @ S:1400-1449 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | `project_step_onto_box`: each output coordinate of `x_trial` is the clamp of `x_i + p_i` onto `[lo_i, up_i]`, over a grid with bounds at `±inf`, `lo = up`, and points on and off the box; `step_changed` iff some coordinate was clamped
- BX-4′ | ASSERT @ S:10474 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | when B2 fires, some coordinate of `st.x` lies strictly outside `[seam.lower(), seam.upper()]`
- BX-6 | ASSERT @ S:11888, S:11662, S:12152 and at the commit S:12669, S:12691 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18), restated in its fix round) | the main, failure-step and SOC trial points formed from finite inputs, and every committed point, lie in `[seam.lower(), seam.upper()]` exactly (bitwise comparisons)
- BX-7 | TRACE @ S:11895, S:11661, S:11767 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18)) | the recorded `pred` and the step it was computed from; the replay recomputes `predicted_decrease` on the projected (or zeroed) step
- BX-8 | ASSERT @ S:11894 (pin `af040ad00`; UNREVIEWED (bounds re-pin statements, 2026-12-18), added in its fix round) | where `pred_df` is computed, `mj.qs.x` has size `n` and every entry is finite (the optimal-answer guard's postcondition), so the recorded `predT` is never computed without a step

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
- EQ-7 | ASSERT @ S:10263-10301, 10337, 11002-11006, 11602-11606 (S:10337, the B2 `refuse_equality_basis`, added 2026-12-18) | snapshot compare of the EQ-7 fields around each eqb call (runtime cross-check)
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
- ENV-2 | static check @ S (whole file; restated 2026-12-18) | the token's reads: `stop_requested()` occurs exactly at S:8301, 10157 and 12255 (S:8111-8112 hands the token to the sub-driver, a pass, not a read; the sub-driver runs this same code, so its reads are these lines), and the token's flag is armed at S:12129 (`arm_qp_stop`, S:12661-12675) and read through `stop_flag_set(` exactly at S:2493, 6456, 6791, 6857, 6862, 10414, 10627, 11106 and 12877; the engines' internal polls are outside S
- ENV-3 | TRACE @ S:10415, 10628, 11107 | labels `STOP/BUILD`, `STOP/DISPATCH`, `STOP/LADDER`
- ENV-4 | TRACE @ S:10179 | limit sub-label `/TIME`
- ENV-5 | UNIT @ S:9540-9548 | a callback answering `kStop` on every row: the terminal status is unchanged by the terminal row
- ENV-6 | TRACE @ S:12255-12286, 12413-12443, 12515-12594 | final status and the last label's suffix
- ENV-7 | UNIT @ S:8029-8096 | a callback stopping at depth 1: parent `interrupted` and `stopped_in_recovery`
- ENV-8 | TRACE @ S:11228, 11498, 12014, 12052 (re-anchored 2026-12-18 at the four requester call sites: S:7322/8902 missed the returns at S:7368, 7385, 8514 and 8634) | `interrupted` just before and just after each `enter_restoration` call

## floating-point.md

- FP-1 | ASSERT @ S:9584 | `st.delta >= opts_.trust_region_min`
- FP-1 | ASSERT @ S:10971 | `st.delta >= opts_.trust_region_min`
- FP-1 | ASSERT @ S:12035 | `st.delta >= opts_.trust_region_min`
- FP-1 | TRACE @ every push | `row.tr_radius`; replay asserts `>= trust_region_min` (with KM-5)
- FP-2 | ASSERT @ S:12319 | `old <= st.delta ∧ st.delta <= trust_region_max`
- FP-3 | ASSERT @ S:8616 | `st.delta >= trust_region_min`
- FP-4 | ASSERT @ S:6193 | `trust_region_min <= delta <= trust_region_initial` (before S:6194, the `sqp.trust_region_reset` write; the identity off the key)
- FP-5 | ASSERT @ S:6194, 8616, 9584, 10971, 12035, 12322 | `!std::isnan(st.delta)`
- FP-6 | TRACE @ every push | `box_violation_inf(x)`; replay asserts `<= 16·ε·scale` outside F1 commits and `<= feasibility_tol` after F1 *(UNREVIEWED (bounds re-pin statements, 2026-12-18), pin `af040ad00`, the trace bound that correction 40 flagged as stale, resolved: every committed, resumed and B2 point is a clamp or the point itself (BX-6, RS-23, BX-4), so the replay asserts `box_violation_inf(x) = 0` exactly at every push of a run from an in-box start, F1 commits included; from a start left off its bounds under `project_start_point = false` the start's own violation persists until a step moves it (CHANGELOG at `af040ad00`), and the replay asserts `= 0` from the first commit or resume that moves `x`)*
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

QP-11, EV-9, LA-4 (since 2026-12-18: a finite in-box garbage step is undetectable, and the counters
record only handled failures), LA-6, LA-7, SO-1 (a type fact; the compiler's `-Wswitch` covers the
driver's switch), SO-9, SOC-9, EL-10, RS-18, EQ-8, ENV-9, FP-9, FP-11 (added 2026-12-18: its sheet
marks it NOT ASSERTABLE; its TRACE above is a witness on runs, not a check of the row), FP-12.
That is 15 rows, the `README.md` total (reconciled 2026-12-18; the earlier list of 13 matched the
count only by coincidence, listing SO-1 and omitting FP-11).

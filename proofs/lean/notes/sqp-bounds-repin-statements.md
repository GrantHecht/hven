# SQP driver model: the bounds re-pin statements (statements-first)

Status (current, 2026-12-18): **Part A PROVED, its statements REVIEWED (statements) 2026-12-18 and
its proofs reviewed 2026-12-18; Part B PROVED at the commit that adds the Part B paragraph below,
its statements REVIEWED (statements) 2026-12-18 and its proofs reviewed 2026-12-18 (Linux build
green, proof review signed off, riders applied); Part C HELD (statements drafted, UNREVIEWED as
a Part C batch, expected to change within v0.2.2).** Code pin **`af040ad00`** (final; the bounds
change is `d172481b1`, followed by `c643734d2` and `af040ad00`, §0); previous pin **`907091f84`**
(the v0.2.1 tree). PROCESS rules 1-3 apply to everything below; no statement is a code fact. The
history of this note: its first two rounds were statements for review, with no `.lean` file
changed and nothing proved; the Lean files at `54f1caf19` described `907091f84`, and every OLD
statement below is quoted verbatim from them. The NEW signatures of Parts A and B were type-checked
by their landings (they are the proved statements, with the dated departures listed below).

**Fix round 2026-12-18 after statement review.** The statement review (2026-12-18) returned
SIGNOFF no with five blockers on Parts A and B (A1, A2, B1-B5), a quarantine note on Part C and
eight riders. This round applies all of them and makes the edit list of the Lean tree complete by
construction (§E, derived by grep and closed under consumers; Appendix E.A holds the commands and
every hit). Applied: **A1** (`resumeStep_reductionArm` and `_runLS` retired; the `F` forms,
`reductionArm_of_memberF` and `reduction_theorem1_floor` added; the three `sr2_tail_*` theorems
re-routed; §A.4); **A2** (`HvenCritRun.r_coh'` floored; `extract_hvenCritRun` changed in meaning,
its helpers listed; §A.1, §A.4); **B1** (`stepP_inStep` gains `hne`; §B.3); **B2** (the `.f1` arm
of `finish`; §B.1); **B3** (new row BX-8 as an `AnsOk` clause; the Cases lemmas, `p5_reject`,
`prefix_core.hrej`, `trialVal` and `predVal` on `predT`; §B.1, §B.2, §B.4); **B4** (`ConformAt`
on `xTrialB`; `vOut_zeroStep` and `plain_commit_step` restated in Part B; §B.1, §B.4); **B5** (the
F1 witness rebuilt on a partially clamped step; §B.7); the **Part C quarantine** note (§C.3);
**riders 1-8** (§A.4, §A.4, §A.4, §B.2, §B.5, §B.1, §D.4, §D.4); the floor's missing margin
(§A.3); a witness of an ACTIVE floor (§A.5); the independence re-check (§D.1); and the code pin
moved to the final commit `af040ad00` with the final anchor pass (§0, §0.1). Items the grep
found that the review did not list are marked "NOT in the review" in §E and collected in §D.3.
At the time of that round everything below was **UNREVIEWED**; the scoped re-review (2026-12-18)
then signed off the statements of Parts A and B (the status line above gives the current state).

**Part A: PROVED (Lean) at the commit that adds this paragraph (2026-12-18); statements REVIEWED
(statements) 2026-12-18 by the scoped re-review; proofs pending spot review** (since reviewed).
At the Part A landing Part B's statements were REVIEWED and not yet proved (Part B's paragraph
below gives its landing); Part C is held, see §D.1. Part A
lands with these dated departures from the approved text, each stated in place:
1. `member_of_commit_or_resume` gains `hm : Mirror s` (§A.4): **changed after statement review
   (2026-12-18), re-read pending.** Without it the statement is false (counterexample in §A.4).
2. `gate_floor_inactive` drops `hκr0 : 0 ≤ κr` and `reductionArm_of_memberF` drops
   `h_kr0 : 0 ≤ κr`, both as unused (2026-12-18, §A.3).
3. The retired `resumeStep_reductionArm` and `resumeStep_reductionArm_runLS` are DELETED (no
   alias, no historical copy; their 0.2.1 statements are in the history), and their audit entries
   are removed under the audit rule as amended 2026-12-18 (PROCESS.md, rule 10).
4. Placement (review rider R7): `floorRebase` and the `floorRebase_*` lemmas in `FunnelRate`; the
   `gate_*_floor` lemmas, `gate_floor_inactive`, `ReductionArmF`, `reductionArm_of_memberF` and
   `reduction_theorem1_floor` in `SqpResume`; `reduction_run_never_widens_floor` in
   `SqpResumeClamped` (it needs `refStep_klv_width_le`, which lives there, and `SqpResumeClamped`
   imports `SqpResume`), so `reduction_theorem1_floor` is proved by the stated alternative (the old
   proof of `reduction_theorem1` with `gate_contract_floor`), with no import cycle; `Member`,
   `resumeState_tau`, `resumeState_member` and the `resumeStep_*` forms in `SqpDriverSr2`;
   `member_of_commit_or_resume` in `SqpDriverP5Count` (it reads `Regime5`, beside its consumer
   `regime5_combined_count`); W-A1 in `SqpDriverSr2Model`, which now imports `SqpDriverP5Count` to
   apply `member_of_commit_or_resume`.
5. W-A1 is proved with fourteen helper lemmas (`cmF_prelude2`, `cmF_Q`, `cmF_S3`, `cmF_ansOk2`,
   `cmF_pqp2`, `cmF_resto`, `cmF_major2`, `rfF_ans2`, `rfF_conf`, `rfF_hnn`, `rfF_mirror`,
   `cmF_S3_ev`, `cmF_θ3`, `cmF_θ2`) and a companion `p4_floor_active_apply` (the arithmetic
   applications, §A.5).
6. The full-step gap of item 1 was checked against every other Part A and Part B statement whose
   argument could rely on "`Regime5` excludes full-step commits" (§A.4, "The full-step check").

**Part B: PROVED (Lean) at the commit that adds this paragraph (2026-12-18); statements REVIEWED
(statements) 2026-12-18 by the scoped re-review; proofs pending spot review** (since reviewed,
2026-12-18). Every Part B item of
§B and of the edit list (§E, Appendix E.A) is in the tree: `stepP`, `Chg`, `xTrialB`, `qsV` and the
four `Ans` fields (`zeroed`, `predT`, `predF1`, `predFl`) in `SqpDriver`; the changed `mainCtx`,
`F1gate`, `f1Ctx`, `verdictPipe` (signature kept), `AnsOk` (the restated F1 and main clauses, BX-8
last), `Major`, `finish`, `brNF`, the four `major_*_iff`; `ClampExact`, `RS_23`, `BoxConform`
(`b2out`, `sr` on `xTrialB`) and the box chain in `SqpDriverBox`; `ConformAt`, `trialVal`,
`predVal`, `HonestRL`, the interim [Hyp] `PlainProj` (in `SqpDriverP5Zero`) and every restated
lemma; the witnesses (W-B1 on `bxSig`, `ClampExact` on `bxSig` and `wSig`, RS-23 on the P2 run).
Part C is held: no Part C definition or theorem is in the tree. Part B lands with these dated
departures from the approved text, each stated in place:
1. **`hq : QP_14 O` dropped as unused (2026-12-18)** from `accept_has_step` (the note had it
   renamed `_hq`) and, since each in turn then carries it unused, from every statement that
   threaded it: 28 statements, including the Part A statement `regime5_combined_count` (hq dropped
   in Part B; its Part A proof review covered the version with hq) and the P2 statements
   `stay_run_bounded(_sharp)`. Appendix E.B lists them, each with its line at `e9b0c1f05` and at
   this commit; each differs from its `e9b0c1f05` text by exactly that binder (a mechanical check,
   whitespace-normalized), except `qsE_pred_none`, `p5_reject`, `sr2_zero_dichotomy` and
   `regime5_not_converge`, whose other changes are the §B.4 restatements.
2. **`runMajor_box` drops `hq : QpStepIn B η O` and `hηε : η ≤ ε` as unused (2026-12-18).** The
   commits are clamps or the post-dispatch point, so the engine rows no longer carry the box. The
   same two binders (and the implicit `η`) become unused in `box_step_of`, `box_term_of`,
   `box_reach_of` and are dropped there, and `hεq : εQP * S ≤ ε` becomes unused and is dropped in
   the ε-statements `box_step`, `box_term`, `box_reach`, `box_run_prefix`, `resume_inBox`,
   `hFull_le_reach` (`SqpDriverBox`) and `sub_box_reach`, `returned_inBox` (`SqpDriverDepth1`).
   §B.4 had kept these statements' text ("they stay as hypotheses so that the statements read as
   reviewed"); the drop follows the unused-hypothesis rule. Appendix E.B lists them. Still read but
   no longer NEEDED (disclosed, not changed): `QpBox` is read by the ε-statements only for its
   QP-15 component, and `hεt : boxTol cfg ≤ ε` only to discharge `ContBox`'s failure-step
   disjunct, which no major produces after the re-pin (`runMajor_boxInv`).
3. **`stepP_inStep` drops `hδ : 0 ≤ δ` as unused (2026-12-18).** For `δ < 0` the hypotheses force
   `stepP σ x v = v` (the step lies strictly inside the step box, so BX-1 keeps `x + v` strictly
   inside the box and nothing is clamped); the per-coordinate argument (`coord_step`) covers both
   signs without it.
4. **New helper (approved): `runMajor_boxInv`**, `runMajor_box` without the engine rows,
   concluding `BoxInv` for the continuing state (through the new definition `OutInv` and the
   helper `resto_inv`); `runMajor_box` is DERIVED from it, so the box step has one proof, and
   `box_reach_exact` is proved from it. Other helpers, each with an audit entry:
   `ereal_max_coe`, `ereal_min_coe`, `coord_step`, `coord_perturb` (the coordinate arithmetic of
   `stepP_inStep` and `stepP_perturb`), `resto_cont_inBox` (of `resume_inBox_exact`),
   `boxViol_sum_le` (the common core of `hFull_le_reach` and `h_eq_full_reach`), `bx8_of_isSome`
   (the witnesses' route to BX-8); the witness lemmas `bx_clampExact`, `bx_evTB`, `bx_xT_eq`,
   `bx_rs23`, `p3_exact_repin`, `f1_clamp`, `f1_branch`, `f1_C0`, `f1_majorAns`, `f1_projection`,
   `w_clampExact`, `w_clamp_trial`.
5. **Placement.** `stepP`, `Chg`, `xTrialB`, `qsV` in `SqpDriver`; `ClampExact`, `RS_23` and the
   §B.3/§B.4/§B.5 theorems in `SqpDriverBox`, except `commitPoint_shape`, which reads `MajorAns`
   and sits after it in `SqpDriverSr2`; `PlainProj` beside `HonestRL` in `SqpDriverP5Zero`.
   `SqpDriverBoxModel` now imports `SqpDriverSr2` to apply `commitPoint_shape` to W-B1.
6. **Witness statements.** `f1_judge` states the width with the verdict
   (`(f1J …).1 = .acceptH ∧ (f1J …).2.2.τ = 101/2`); `f1_inBoxTol_witness` kept its name at the
   landing and is restated as the non-vacuity of `failureStep_inBox_exact` on W-B1
   (`f1S1.x = bpt 1 ∧ InBoxε bxB 0 f1S1.x`); it is renamed `f1_inBox_exact_witness` 2026-12-18
   (item 7). `f1_projection` gathers W-B1's readings. `qsV`'s binders are written `_cfg`, `_s`
   (its Part B value reads neither; the convention of `RS_10`'s `_O`).
7. **Retired and renamed** (audit entries removed under PROCESS rule 10): `exact_box_refuted_at_F1`
   (DELETED; restated as the historical `exact_box_refuted_at_F1_v021`, RULE-LEVEL, on the old
   numbers) and `failureStep_inBoxTol` (renamed `failureStep_inBox_exact`, its entry appended).
   No declaration of either old name remains in the tree. **Renamed 2026-12-18, after the Part B
   proof review (rider R5):** the witness `f1_inBoxTol_witness` → `f1_inBox_exact_witness` (its
   old name had become historical; statement unchanged), old entry removed and new entry appended
   under PROCESS rule 10; no declaration of the old name remains in the tree.

Abbreviations (anchors at `af040ad00` unless marked otherwise; final anchor pass done in the fix
round, §0.1):

| Prefix | Path |
|---|---|
| S | `src/sqp/sqp_solver.cpp` |
| FC / FH | `src/sqp/globalization/funnel.cpp` / `include/hven/detail/sqp/globalization/funnel.h` |
| SO / SOH | `src/sqp/globalization/second_order_certificate.cpp` / `include/hven/detail/sqp/globalization/second_order_certificate.h` |
| EBC | `src/sqp/equality_basis.cpp` (the equality-basis sheet's EB is the header) |
| QIA | `src/sqp/qp_inexact_acceptance.cpp` |
| QPH | `include/hven/detail/qp/qp_problem.h` |
| ECR | `include/hven/detail/core/experimental_counter_registry.h` |
| SOPT | `include/hven/sqp/sqp_options.h` |
| L | `proofs/lean/GlobalizationProofs/SqpDriver.lean` at `54f1caf19`; other Lean files by name, also at `54f1caf19` |

**The three parts.** The sheet is split so that the stable parts can be reviewed and proved first:

- **Part A, the funnel floor** (§A): `admit`, `floorRebase`, `resumeState`, membership after
  every restoration resume, the stated cost of the floor, the `gate_*` facts carried over.
- **Part B, the exact box** (§B): the projected step, the driver box rows, the exact box at
  every commit without `EngineExactBox`, the failure step in the exact box, Rg-B2, the evaluation
  points of `AnsOk`.
- **Part C, the refusal, the probe and the zero step** (§C). **Every Part C statement is
  expected to change within v0.2.2**: the refusal's terminal routing (C1, C2) and the failure-step
  offer's raw gate (C3) are deferred to a later v0.2.2 termination item, with measurement. The
  refusal fired on 0 of 548 benchmark runs.

**Parts A and B do not depend on any Part C definition** (§D.1 states the check and its result).

Classes, used in every table below:

| Class | Meaning |
|---|---|
| **PROVED-later** | an unconditional model statement (definitional, arithmetic, or a consequence of the transcription and of [R] rows), to be proved after review |
| **[C]** | a conditional schema (PROCESS rule 3): its hypotheses are the hard part; never "proved for the solver" |
| **[R]** | a contract row read at its anchors (a transcription or a code fact) |
| **[I]** | a row inferred from code read but not traced end to end, pending a named test item |
| **[Hyp]** | a named hypothesis that is not a code fact; every theorem that reads it names it |

## 0. What changed in the code, `907091f84` → `af040ad00`

Six code commits, read with `git show <sha>:<path>` only:

| Commit | Change |
|---|---|
| `ea6f078b3` | every trial is formed on the variable box (the driver projection); the first form of the resume floor |
| `d9071da19` | the walk's face re-solves never move a free variable further out of its bounds |
| `3cc6256af` | projected zero steps are refused; the resume-only funnel floor (`admit_restored_point`); warm start and second-order-check points on the box |
| `d172481b1` | a projected zero step asks the convergence test first (the probe); the differenced second-order product holds coordinates |
| `c643734d2` | comments, counter text and a one-ulp test check only (no driver change) |
| `af040ad00` | a probe-pass counter `sqp.box_projection_converged_steps` (id 51) at both probe-pass sites; the large tier holds the strong AND held-weak coordinates under differences, and `box_differenced_hv` validates its argument sizes (throws `std::invalid_argument`); the refused certified fallback's ladder row is built unusable; the CHANGELOG states the off-box-start exception |

### 0.1 The code facts this note rests on (each anchor re-read at `af040ad00`)

| # | Fact | Anchor |
|---|---|---|
| F1 | `project_step_onto_box`: on a clamped coordinate `q := room = fl(bound − x_i)` and `p'_i := q` (the step is not recomputed as `x_trial − x`); `x_trial_i` is set to the bound when clamped, or snapped to it when `x_i + q` rounds past it; `step_changed` is set iff some coordinate was clamped (1436-1437); `point_changed` also records a snap (1441-1446); a size mismatch throws | S:1400-1449 |
| F2 | `qp_failure_is_retryable`: status in {numError, iterLimit, inexact}, sized and finite, and every coordinate within `common.feasibility_tol` of `[qp.lower, qp.upper]` | S:1314-1333 |
| F3 | `qp_no_motion_tol(t, w) = t · max(1, w)` | QPH:286-288 |
| F4 | `release_step_limit_pins` (mutating) and `region_limited_after_pins` (the same predicate, not mutating: any `tr_active`, or a bound state on a step-limit side) | S:7206-7226; S:7230-7249 |
| F5 | `projection_zeroes_step`: not region-limited, sized and finite, raw `> tol(raw)`, `step_changed`, projected `≤ tol(projected)` | S:7256-7272 |
| F6 | the main probe and refusal: test on an optimal answer, excluding the certified fallback above `feasibility_tol` (11084-11088); `converges_with_answer` passes → `projected_zero_commit := true` (11089-11090); fails → project, `refuse_broken_qp_answer`, `mj.qs.x := p'` (11094-11098), counted in `sqp.box_projection_refused_steps` (11100-11101); a pass is counted in `sqp.box_projection_converged_steps` (11091-11092); the answer guard runs just before (11061) | S:11082-11103 |
| F7 | `refuse_broken_qp_answer` = `take_back_qp_answer` (status `kNumericalError`; `x` kept; `λe, λi, z` zeroed; exported bound states back to free; `tr_active` and the counters kept) plus the inexact fields cleared | QIA:242-300 |
| F8 | the elastic entry tests read the post-refusal answer: `linearization_violated` 11126-11128, `e2_termination_to_elastic` 11129-11134, `bound_refusal_to_elastic` 11147-11155, `rungs_exhausted_to_elastic` 11222-11228, entry 11289-11290 | S:11126-11290 |
| F9 | `next_rung` reads `mj.qs` (after a refusal: the projected step): `window_active = any(tr_active)`, `step_inf = ‖q.x‖∞`, `shrunk_radius(Δ)`; `choose_retry_rung`: shrink iff unused and (`window_active ∨ step_inf > shrunk`), cold iff unused and a non-empty warm start, then `none` unless walk-owned, then algebra, then regularization (dependent or zero-motion termination and a changed value) | S:11158-11172; S:1339-1364 |
| F10 | the elastic probe and refusal, only at `ladder_usable ∧ ¬(violation_l1 > feasibility_tol)`: pass → `projected_zero_commit := true` (11365-11366), counted in `sqp.box_projection_converged_steps` (11367-11368); fail → project in place, `ladder_usable := false` (11374), counted; the refused answer's row reads the projected norm (11409-11410) and its restoration candidate is suppressed (11416-11418) | S:11342-11380, 11409-11418 |
| F11 | `row.region_limited` is any `tr_active` after `release_step_limit_pins` folded the caller step-limit pins in | S:11554, 11562-11563 |
| F12 | the failure-step offer: skips a refused answer (`!projected_zero_refused`, 11647); gates on retryable (11651) and on the RAW `‖mj.qs.x‖∞ > 0` (11652); projects (11656-11658, `x_trial` the clamp) and prices the projected step (11660-11661) | S:11647-11697 |
| F13 | the routing gate (retryable and the failure budget, 11717-11718); the floor exit prices the projected step (11762-11767) and ends `kStalled` (12803-12805); G2 `subproblem_failure_at_feasible_point` (11778; predicate 12944-12947) ends `kNumericalError` (12806-12809); restoration (11788) only otherwise; the budget-spent or not-retryable exit ends `numerical_error` at any `h` (11812-11819) | S:11717-11819; 12798-12809; 12944-12947 |
| F14 | the main projection block: project in place (11874); if `step_changed` (11876), re-read `step_norm` (11877) and zero the step, `x_trial := st.x`, `step_norm := 0` when `¬region_limited ∧ (projected_zero_commit ∨ raw ≤ tol(raw)) ∧ projected ≤ tol(projected)` (11878-11885); the trial is evaluated at `x_trial` (11888); `pred_df` of the projected (or zeroed) step (11894-11895) | S:11871-11895 |
| F15 | `zero_step` reads the post-block `step_norm` (11918-11920); Z0 on a zero step with `eqb.on ∧ eqb.suspect` (11930-11936), at most once per solve (the hand-off clears both bits, S:4859-4866; `eqb.on` is set only at the start, S:6379); zero-elastic exhaustion `zero_step ∧ elastic_applied ∧ h_old > feasibility_tol` (11942-11946); the unjudged-commit note (11992-11996) | S:11918-11996 |
| F16 | the SOC trial: `project_step_onto_box(st.x, …, qs_soc.x, x_soc)` (12147-12148); `ev_soc` at `x_soc` (12152); `soc_ctx.pred_df` is the main step's (12163) | S:12143-12163 |
| F17 | the stop poll before the commit (12587); the commit: SOC branch 12668-12678 (lift of `qs_soc.λe`), direct branch 12679-12712 (`st.x := x_trial` 12691, `refresh_derivatives_at` 12694, `λe := lift(qs.λe)`, `λi := qs.λi` unless a failure step, 12703-12709) | S:12587; S:12663-12732 |
| F18 | the top-of-loop test: `convergence_conjuncts` (10178), the caller-unit feasibility gate (10189-10194), the caller-stationarity guard (10215-10223), the multiplier polish (10231-10259), which can only turn a failing test into a pass; the next stop test (10315, 10329-10332) needs `¬converged` | S:10170-10276, 10315-10332 |
| F19 | `convergence_conjuncts` (13796-13802) and `converges_with_answer` (13804-13834): lift `qs.λe` on the current basis (13810), `measure_kkt(seam, st.ev, st.x, λe, qs.λi)` (13816), the caller gate on the major's own `mj.caller_row` (13817, 13821-13824), the stationarity guard (13825-13832); **no polish** | S:13796-13834 |
| F20 | `mj.caller_row` is measured in `measure_iterate` (9532-9550), called at 9758, before B2; B2 (10464-10498) does not re-measure | S:9410-9551, 9758 |
| F21 | `measure_kkt` is a const function of its arguments (KM-1) | S:1289-1312 |
| F22 | `EqualityBasis::lift`: a copy with no dropped rows, else a `K` solve; a failed solve leaves λ_B on the retained rows and 0 on the dropped ones; throws on a size mismatch | EBC:1236-1272; `solve_k` EBC:651-684 |
| F23 | the restoration hand-back: `r.x := original_x(rs.x)`, clamped onto the parent box when sized, finite and off it, counted in `sqp.box_projected_steps` | S:8333-8343 |
| F24 | the restoration resume: `resume_from_restoration(h_r)` (8756) then, under `dynamic_cast<FunnelStrategy*>`, `admit_restored_point(h_r)` (8761-8763) | S:8728-8775 |
| F25 | `resume_from_restoration`: the Eq. (13) blend, no floor (133), `width_at_last_judge := width` (134), judgement and full-step cleared (135-136), throws on a non-finite or negative `h` (126-132); `admit_restored_point`: throws before `reset` (140-143) or on a non-finite or negative `h` (144-149), `width := max(width, h)` (152), `width_at_last_judge := width` (153) | FC:121-154; FH:398-428 |
| F26 | the warm ingest (9878) and the watchdog revert (9998-9999, argument `min(violation_l1, width)`) call `resume_from_restoration` only | S:9875-9878, 9998-9999 |
| F27 | the start point: `x0` clamped under `project_start_point` (4536-4539, block 4510-4540); the warm `x` clamped under `project_start_point` when off the box (6161-6169, not counted); `project_start_point` defaults to `true` | S:4510-4540, 6161-6169; SOPT:883 |
| F28 | B2: `!subproblem_data_finite(st.qp) ∧ outside_box_by_rounding(st.x, …)` (10472-10473); `outside_box_by_rounding` needs a coordinate STRICTLY outside, and at most `16·ε·max(…)` outside everywhere | S:10464-10498; S:3125-3144 |
| F29 | the second-order check: every evaluation point is `on_box` (SO:222; uses 608, 711, 727, 736, 878, 1486); `box_differenced_hv` zeroes the coordinates its `held` argument names, runs the `t`-loop, takes a forward difference on a coordinate iff it fits; the large tier passes `held_all` = the strong-bound coordinates OR the held-weak ones (`held_bound`, SO:1054-1064; union SO:1136-1144; call SO:1156-1162); `box_differenced_hv` throws `std::invalid_argument` unless `x`, `lower`, `upper`, `v`, `g0` and `held` have one length (SO:1432-1438) | SO:1136-1170, 1424-1501; SOH:192-212 |
| F30 | counters: `sqp.box_projected_steps` (ECR:268-276; also the hand-back), `sqp.box_projection_refused_steps` (ECR:283-293), `sqp.box_projection_converged_steps` (id 51, ECR:294-297; the probe-pass route, F6, F10) | ECR:268-297 |
| F31 | the refused certified fallback's ladder row is built unusable (`make_ladder_row(…, !projected_zero_refused)`, S:11286-11287); the row's flag is `lr.exhausted = !usable` (S:11244), which no code reads to decide (checked: `git grep` over `src/` and `include/` at `af040ad00` finds the write S:11244 only; the row is copied to the history and the trace, S:2882, 11396, 11538, and to the exhaustion message, S:11390) | S:11232-11248, 11284-11288 |

**The pin is final.** `c643734d2` (comments, counter text, one test check) and `af040ad00` follow
`d172481b1`; nothing else in the driver moved, so every model fact above stands. The final anchor
pass was done in the fix round (2026-12-18): `git diff d172481b1 af040ad00` changes
`sqp_solver.cpp` in four hunks (five comment lines inserted after S:11076 of `d172481b1`; two
counter lines after its S:11085 and after its S:11359; one line replaced at its S:11280) and
`second_order_certificate.cpp` in three (nine lines after its SO:1135; three lines replaced in
place; seven lines after its SO:1422); `experimental_counter_registry.h` rewords its ECR:291-292
(the two lines become three: the probe-pass sentence now reads "ordinarily ends the solve
converged (exceptions: an equality-basis hand-off, a warm-start watchdog restore, an interrupt)")
and adds the four lines of counter 51 after them, a net five lines after its ECR:290 (corrected
2026-12-18; this sentence first said the file only gained five lines). So an `S:` anchor `n` of `d172481b1` is `n` for `n ≤ 11076`, `n + 5` for
`11077 ≤ n ≤ 11085`, `n + 7` for `11086 ≤ n ≤ 11359` and `n + 9` from `11360`; an `SO:` anchor is
`n` to 1135, `n + 9` to 1422 and `n + 16` after. **Verified line by line**: every line of each
file at `d172481b1` equals its image at `af040ad00` under the map, except the four changed lines
(S:11280 → S:11287, the ladder row; SO:1144, 1148, 1149 → the comment and the call, now
SO:1153, 1157-1158). Every anchor in this note was moved by the map; F6, F10, F29, F30 are
restated with the new facts and F31 is added. `FC`, `FH`, `EBC`, `QIA`, `QPH`, `SOPT`, `SOH`,
`walk_engine.cpp` and `trust_region.h` are unchanged between the two commits.

### 0.2 The facts of the independent code review (2026-12-18), as this note uses them

1. After a refusal the retry ladder reads the projected step. Its `window_active` is false (the
   refusal needs `¬region_limited_after_pins`), and its `step_inf` is `‖p'‖∞ ≤ qp.feasibility_tol`
   (F3, with `qp.feasibility_tol < 1`). So the shrink rung is not offered **provided
   `Δ/2 ≥ ‖p'‖∞`**, in particular whenever `trust_region_min ≥ 2 · qp.feasibility_tol`
   (`refused_no_shrink`, C.4; refinement recorded in §D.3). The rungs that can be offered are cold (only with
   a non-empty warm start), algebra and regularization (walk-owned subproblems; F9). At a feasible
   point, when the elastic route is not entered (it can be, at any `h`, through a certificate row
   refusal on the kept counters, S:11147-11155; part of C2), the route then ends at the floor
   exit (`kStalled`) or at the feasible-point failure exit G2 (`kNumericalError`); with the failure budget spent it ends at the failure exit
   (`numerical_error`, F13). Restoration happens only when infeasible.
2. A probe pass is ordinarily followed by the converged exit at the next major, except: a zero
   step with a suspect equality basis takes the hand-off and returns without committing (once per
   solve); in warm full-step mode the watchdog can restore an earlier point before the test; a
   stop request at the commit's poll ends the solve interrupted (F17; **there is no stop check
   between the commit and the next test, and a converged major wins the next stop test**, F18);
   the commit re-evaluates `x`, so the probe's evaluation must be repeatable (EV-10); the
   caller-unit gate reads a row measured before a B2 move (off-box start only; F20).
3. The probe skips the multiplier polish; the polish can only add passes, so a probe pass is a
   test pass on the same evaluation.
4. The funnel floor is a design decision of this code series, formalized in Part A with its cost.
5. The warm ingest and the watchdog revert are bit-identical to 0.2.1 and get no floor (F26).
6. `SqpResumeClamped`'s candidate is not what shipped; `exact_box_refuted_at_F1` survives only as
   a historical refutation of the 0.2.1 rule.

### 0.3 Open decisions (flagged; not resolved here)

- **C1.** A refusal at a feasible, non-stationary point ends a solve that 0.2.1 continued (the
  floor exit `kStalled`, G2 `numerical_error`, or the failure exit). A quasi-Newton reset before
  the rungs may be added in the code.
- **C2.** The two elastic refusal routes disagree below `feasibility_tol`: the main refusal at a
  feasible point ends at the floor exit or G2, while an elastic refusal there marks the ladder
  unusable, and the exhaustion route's rung check reads the MAIN answer (S:11451-11456); with a
  main `kInfeasible` status G2 does not apply (S:11484), so restoration is entered at a feasible
  point (S:11490-11491). A refused main answer can also enter the elastic route at a feasible
  point, through the any-`h` certificate row-refusal test on its kept counters (S:11147-11155).
- **C3.** The failure-step offer still gates on the raw `‖qs.x‖∞ > 0` (F12), with no no-motion
  test on the projected step, so a micro-commit route remains for genuine walk failures.

C1, C2 and C3 are not changed in this code series; they are deferred to a later v0.2.2
termination item, with measurement. The Part C statements are drafted against the code as it
stands at `af040ad00` and are **expected to change within v0.2.2**. The engine-side cure, an
answer that never leaves its box, is an acceptance criterion of a future QP kernel; nothing here
assumes it.

---

## A. Part A: the funnel floor

Part A reads `FunnelSt`, `FunnelParams`, `resumeState`, `RS_22`, `Regime5`, `RefConform` and the
P5 statements. It names no Part B or Part C definition.

### A.1 Definitions (new or changed)

```lean
namespace FunnelSt
/-- NEW. `admit_restored_point(h)` (FC:139-154): `width := max(width, h)`,
`width_at_last_judge := width`; `judged`/`full` untouched (`resume` cleared them, FC:135-136).
The throws (FC:140-149) are unreachable at the resume: `h_r` is finite by the resume gate and
`≥ 0` by RS-22, and the funnel was reset at the first measured major. -/
def admit (h : ℝ) (F : FunnelSt) : FunnelSt := { F with τ := max F.τ h, τLast := max F.τ h }
end FunnelSt

-- `FunnelSt.resume` (L:292-294) is UNCHANGED: `resume_from_restoration` is still the bare
-- Eq. (13) blend (FC:121-137).

namespace FunnelParams
/-- NEW, in `FunnelRate.lean` beside `rebase` (FunnelRate:102). The SQP restoration resume at
af040ad00: Eq. (13), floored at the resumed point. `rebase` itself is NOT edited: the
interior-point conformance (`IpmConformed`) reads it, and the interior-point resume did not
change. -/
def floorRebase (τ hr : ℝ) : ℝ := max (P.rebase τ hr) hr
end FunnelParams
```

`resumeState` (L:1390-1395), OLD:

```lean
def resumeState (cfg : Cfg) (s : DState σ) (o : SubOut σ) (xr : Vec σ.n) : DState σ :=
  { s with x := xr, ev := o.evr, atStart := false, lamE := 0, lamI := 0,
           funnel := FunnelSt.resume cfg.K o.hR.toR s.funnel,
           resto := { s.resto with accAtResume := s.stepsAccepted },
           fs := none, Δ := restartRadius cfg, rej := 0, counted := 0, qpFail := 0, rungs := ∅,
           pending := none, fp := none, stale := true, haveSeed := false, latch := o.latch }
```

NEW (only the funnel field changes; RS-8, S:8756, 8761-8763):

```lean
           funnel := FunnelSt.admit o.hR.toR (FunnelSt.resume cfg.K o.hR.toR s.funnel),
```

Why: every restoration resume (both arms, and the all-rows continuation, which re-enters the same
block) calls `admit_restored_point(h_r)` right after `resume_from_restoration(h_r)` (F24). The
model is FunnelStrategy-only already, matching the `dynamic_cast`. `seedState` (L:1008) and
`watchState` (L:1034) are UNCHANGED (F26).

The projections that re-base through `rebase` change to `floorRebase`:

| Object | OLD (verbatim) | NEW |
|---|---|---|
| `SqpDriverSr2.ResumeStep` (Sr2:184-189), both arms | `ResumeStep P κr st ⟨y, P.rebase st.s (measV y.2).θ⟩` | `ResumeStep P κr st ⟨y, P.floorRebase st.s (measV y.2).θ⟩` |
| `SqpResume.HvenResume` (Resume:126-137), both arms | `HvenResume P O εf κr D st ⟨y, P.rebase st.s (D.meas y).θ⟩` | `HvenResume P O εf κr D st ⟨y, P.floorRebase st.s (D.meas y).θ⟩` |
| `SqpDriverP5.CritPrefix.r_coh'` (P5:161-162) | `seq (k + 1) = ⟨y, P.rebase (seq k).s (D.toLS.meas y).θ⟩` | `seq (k + 1) = ⟨y, P.floorRebase (seq k).s (D.toLS.meas y).θ⟩` |
| `SqpDriverP5Inf.HvenCritRun.r_coh'` (P5Inf:91-92; review A2) | `seq (k + 1) = ⟨((seq k).x.1 + 1, y), P.rebase (seq k).s (measV y.2).θ⟩` | `seq (k + 1) = ⟨((seq k).x.1 + 1, y), P.floorRebase (seq k).s (measV y.2).θ⟩` |
| `SqpDriverSr2.ResW` (Sr2:530-534; NOT in the review) | `s'.funnel.τ = (1 - cfg.K.κ) * o.hR.toR + cfg.K.κ * q.funnel.τ` | `s'.funnel.τ = max ((1 - cfg.K.κ) * o.hR.toR + cfg.K.κ * q.funnel.τ) o.hR.toR` |
| `SqpDriverSr2.resto_shape` (Sr2:561-568; NOT in the review), the same conjunct | `s'.funnel.τ = (1 - cfg.K.κ) * o.hR.toR + cfg.K.κ * q.funnel.τ` | `s'.funnel.τ = max ((1 - cfg.K.κ) * o.hR.toR + cfg.K.κ * q.funnel.τ) o.hR.toR` |

`ResW` and `resto_shape` state the resumed width as Eq. (13) in the driver's own terms (no
`FunnelParams`); with `admit` that conjunct is false whenever `τ < h_r`, so both are restated with
the floor. `cont_shape` (which reads `ResW`) and `sr2_major_post` (whose proof turns the conjunct
into `ResumeStep`, Sr2:1019-1024) change in meaning and in proof only (§E).

`HvenResume`'s anchors are re-pinned with its re-base (review rider 3). At `af040ad00` (these lines did not move from `d172481b1`): the
feasibility arm `feasible_resume` S:8712; the reduction arm S:8718-8724 (gate S:8721; the
certifies-nothing conjuncts S:8722-8724, `optimal_claims` S:8715-8717; box S:8711, 8720); the
stopped-phase refusal S:8728; `excursion_h_in` S:7613; the re-base S:8756 → FC:133 and the floor
S:8761-8763 → FC:152. The old text's `funnel.cpp:129 via :8479` and `:8434-8502` were read at
`f651ed1f8` and are stale. `ResumeObs` and `ResumeEligible` carry the same arm anchors (S:8711,
8712, 8715-8717, 8722-8724, 8728) and move with them. NEW, the two constructors:

```lean
  /-- The feasibility arm: `feasible_resume = kkt_r.feasibility <= feas_tol` (S:8712), not
  stopped (S:8728); re-base S:8756 → FC:133, then the floor S:8761-8763 → FC:152. -/
  | feasibility (st : St X ℝ) (y : X) (hf : O.feas y ≤ εf) (hu : O.unstopped y) :
      HvenResume P O εf κr D st ⟨y, P.floorRebase st.s (D.meas y).θ⟩
  /-- The reduction arm: `restoration_resume_reduction > 0` (S:8719), `ResumeEligible`
  (S:8719-8724, S:8728), and `h_r <= restoration_resume_reduction * excursion_h_in` (S:8721) with
  `excursion_h_in` the REQUESTING iterate's violation (S:7613); re-base and floor as above. -/
  | reduction (st : St X ℝ) (y : X) (hκ : 0 < κr) (he : ResumeEligible O εf y)
      (hred : (D.meas y).θ ≤ κr * (curM D st).θ) :
      HvenResume P O εf κr D st ⟨y, P.floorRebase st.s (D.meas y).θ⟩
```

The relation's docstring anchor `sqp_solver.cpp:8434-8502` becomes S:8711-8775 at `af040ad00`.
`FunnelVariants`'s section (d) docstring (FunnelVariants:101-112; rider 3) is re-anchored the same
way (the requesting-iterate measure S:7613; the start rule S:7615-7673) and its last sentence
becomes: "Under hven's actual gate the shipped floored re-base (`gate_contract_floor`; the floor is
inactive from inside, `gate_floor_inactive`), the bare Eq. (13) re-base, the clamp and FL02's cut
all contract from a point inside the funnel (`SqpResume`)."

New beside `SqpResume.ReductionArm` (Resume:142-143), which stays for the historical statements:

```lean
/-- NEW. The reduction arm with the shipped floored re-base. -/
def ReductionArmF (P : FunnelParams) (κr : ℝ) (D : LSData X) (st st' : St X ℝ) : Prop :=
  ∃ y, (D.meas y).θ ≤ κr * (curM D st).θ ∧ st' = ⟨y, P.floorRebase st.s (D.meas y).θ⟩

/-- NEW (SqpDriverSr2). Membership of a driver state in its funnel. -/
def Member (s : DState σ) : Prop := (measV s.ev).θ ≤ s.funnel.τ
```

### A.2 Contract rows

| Row | Change | Anchors | Class |
|---|---|---|---|
| RS-8 | the funnel write is `admit h_r ∘ resume h_r` (FunnelStrategy only) | S:8728-8775 (calls 8756, 8761-8763); FC:121-154 | [R] |
| RS-22 | unchanged; consumed by `resumeState_member` | as at `907091f84` | [R] |

### A.3 The floor: arithmetic and the stated cost (all new)

```lean
theorem floorRebase_of_le (h : hr ≤ τ) : P.floorRebase τ hr = P.rebase τ hr
theorem floorRebase_of_gt (h : τ < hr) : P.floorRebase τ hr = hr
theorem floorRebase_member (τ hr : ℝ) : hr ≤ P.floorRebase τ hr
theorem floorRebase_le_iff (τ hr : ℝ) : P.floorRebase τ hr ≤ τ ↔ hr ≤ τ
theorem floorRebase_widen_iff (τ hr : ℝ) : τ < P.floorRebase τ hr ↔ τ < hr

/-- **The cost of the floor, exactly.** At a widening resume (`τ < h_r`) the shipped width
exceeds `τ` by `h_r − τ`, where Eq. (13) alone exceeded it by `(1−κ)(h_r − τ)`; the extra
widening is `κ(h_r − τ)`, exactly the amount by which Eq. (13) left the point outside
(`rebase_widens`). At `κ = ½` the widening doubles. -/
theorem floorRebase_widens (h : τ < hr) :
    P.floorRebase τ hr - τ = hr - τ ∧
      P.floorRebase τ hr - P.rebase τ hr = P.κ * (hr - τ) ∧
      P.floorRebase τ hr - τ = (P.rebase τ hr - τ) / (1 - P.κ)

/-- **From inside the funnel the floor never acts**: a gated resume from a requester inside its
funnel is Eq. (13) bit for bit. (`hκr0 : 0 ≤ κr` dropped as unused, 2026-12-18.) -/
theorem gate_floor_inactive (hκr1 : κr ≤ 1) (he0 : 0 ≤ he) (hin : he ≤ τ)
    (hg : hr ≤ κr * he) : P.floorRebase τ hr = P.rebase τ hr
```

The `gate_*` facts, carried over to the shipped re-base (all new; the `rebase` forms stay,
unchanged, as facts about Eq. (13) alone):

```lean
theorem gate_floorRebase_bound (τ he hr κr : ℝ) (hg : hr ≤ κr * he) :
    P.floorRebase τ hr ≤ max ((1 - P.κ) * (κr * he) + P.κ * τ) (κr * he) ∧
      P.floorRebase τ hr - τ ≤ max ((1 - P.κ) * (κr * he - τ)) (κr * he - τ)
theorem gate_contract_floor (τ he hr κr : ℝ) (hκr0 : 0 ≤ κr) (hκr1 : κr < 1) (he0 : 0 ≤ he)
    (hin : he ≤ τ) (hg : hr ≤ κr * he) :
    hr ≤ P.floorRebase τ hr ∧ P.floorRebase τ hr ≤ ρr P κr * τ
theorem gate_widen_iff_floor (τ he κr : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he) :
    (∃ hr, 0 ≤ hr ∧ hr ≤ κr * he ∧ τ < P.floorRebase τ hr) ↔ τ < κr * he
/-- The uniform-contraction iff holds for the floored re-base only for `c ≤ 1` and `0 ≤ τ`
(for `c > 1` an admissible `h_r = c·τ` exceeds `(κ + (1−κ)c)·τ`). -/
theorem gate_uniform_iff_floor (τ he κr c : ℝ) (hκr0 : 0 ≤ κr) (he0 : 0 ≤ he)
    (hc1 : c ≤ 1) (hτ : 0 ≤ τ) :
    (∀ hr, 0 ≤ hr → hr ≤ κr * he → P.floorRebase τ hr ≤ (P.κ + (1 - P.κ) * c) * τ) ↔
      κr * he ≤ c * τ
/-- The shipped reduction arm keeps membership and never widens along reference steps and gated
resumes started inside the funnel (the floor is inactive there, `gate_floor_inactive`). -/
theorem reduction_run_never_widens_floor (η : ℝ) (D : LSData X) {κr : ℝ} (hκr0 : 0 ≤ κr)
    (hκr1 : κr < 1) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ReductionArmF P κr D (seq k) (seq (k + 1)))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) :
    ∀ k, (curM D (seq k)).θ ≤ (seq k).s ∧ (seq (k + 1)).s ≤ (seq k).s
/-- NEW (review A1). **A floored reduction step from inside the funnel is an Eq. (13) step**: the
floor is inactive there (`gate_floor_inactive`), so the historical statements about `ReductionArm`
apply to it. -/
theorem reductionArm_of_memberF (D : LSData X) {κr : ℝ} {st st' : St X ℝ}
    (h_kr1 : κr ≤ 1) (hin : (curM D st).θ ≤ st.s)
    (h : ReductionArmF P κr D st st') : ReductionArm P κr D st st'
/-- NEW (review A1). `reduction_theorem1` for the shipped floored re-base: reference steps and
floored reduction-arm resumes, started inside the funnel, `f` bounded below: `h → 0`. -/
theorem reduction_theorem1_floor (η : ℝ) (D : LSData X) (hη : 0 < η) {κr : ℝ} (hκr0 : 0 ≤ κr)
    (hκr1 : κr < 1) {seq : ℕ → St X ℝ}
    (hstep : ∀ k, RefStep (P.strategy P.klvUpdate) η D (seq k) (seq (k + 1)) ∨
      ReductionArmF P κr D (seq k) (seq (k + 1)))
    (h0 : (curM D (seq 0)).θ ≤ (seq 0).s) (hbdd : ∃ L, ∀ k, L ≤ (curM D (seq k)).φ) :
    Tendsto (hSeq D seq) atTop (𝓝 0)
```

`reductionArm_of_memberF` is `gate_floor_inactive` with `he := (curM D st).θ` (`θ ≥ 0`) and
`hg := ` the arm's inequality; `h_kr1 : κr ≤ 1` is what `gate_floor_inactive` needs (the run
theorems carry the stronger `κr < 1`). **Dropped as unused (2026-12-18):** `gate_floor_inactive`'s
`hκr0 : 0 ≤ κr` and `reductionArm_of_memberF`'s `h_kr0 : 0 ≤ κr`. The derivation
`h_r ≤ κr·h_e ≤ h_e ≤ τ` reads only `0 ≤ h_e` (`θ ≥ 0`) and `κr ≤ 1`, and nothing else in
`reductionArm_of_memberF` reads `0 ≤ κr` (checked: the proof is the arm's own `y` and inequality,
then `gate_floor_inactive`). `reduction_theorem1_floor` is proved by the stated alternative: the
old proof of `reduction_theorem1` with `gate_contract_floor` (review rider R7: the run lemma
`reduction_run_never_widens_floor` lives in `SqpResumeClamped`, which imports `SqpResume`, so
using it in `SqpResume` would be circular). `reductionArm_of_memberF` and
`reduction_theorem1_floor` live in `SqpResume` beside `reduction_theorem1`;
`reduction_run_never_widens_floor` lives in `SqpResumeClamped` beside
`reduction_run_never_widens`.

`SqpResume`'s module header (items 4 and 5, SqpResume:28-37) takes the anchors above and reads the
floored re-base; `ReductionArm`'s docstring says it is the 0.2.1 (Eq. (13)) arm, kept for the
historical statements.

**What the floor costs, and what it buys** (the design decision, stated):

- **Not lost.** `τ⁺ ≤ τ ↔ h_r ≤ τ` (`floorRebase_le_iff`, as `rebase_le_iff`); contraction by
  `ρr = κ + (1−κ)κr` from inside the funnel (`gate_contract_floor`); `gate_widen_iff_floor`;
  `reduction_run_never_widens_floor`.
- **Lost (magnitude).** Width monotonicity is given up at a widening resume, as at 0.2.1, but the
  widening is now `h_r − τ`, not `(1−κ)(h_r − τ)` (`floorRebase_widens`); the gate bound becomes
  `max((1−κ)κr·h_e + κτ, κr·h_e)` (`gate_floorRebase_bound`).
- **Lost (scope).** `gate_uniform_iff`'s `c > 1` half has no floored counterpart.
- **Lost (margin).** A floored point sits ON the boundary: when the floor acts, `τ⁺ = h_r`
  exactly (`floorRebase_of_gt`), so the resumed point has no interior margin (`h_r = τ⁺`), where
  KLV's exit test leaves `κ(1−β)τ ≤ τ⁺ − h_r` (`klvExit`). The next f-type trial must not raise
  `h` at all (Eq. (8): `h_trial ≤ τ⁺ = h_r`), and the next h-type trial needs
  `h_trial ≤ β·h_r`. Membership is gained; slack is not.
- **Not new.** Run-level width monotonicity across widening resumes was already lost at 0.2.1
  (`rebase_widens`); no transition that was monotone becomes non-monotone.
- **Gained.** Membership `h_r ≤ τ⁺` after every restoration resume (A.4). Eq. (13) alone left
  the point outside by `κ(h_r − τ)`.
- **The floor never acts from inside the funnel** (`gate_floor_inactive`, and
  `floorRebase_of_le` for any `h_r ≤ τ`).
- **Untouched.** The warm ingest and the watchdog revert keep the bare `resume` (F26). The revert's
  argument is `min(h_best, τ) ≤ τ`, so even a floor there would be inactive.

| Statement | New/changed | Class |
|---|---|---|
| `floorRebase_of_le`, `floorRebase_of_gt`, `floorRebase_member`, `floorRebase_le_iff`, `floorRebase_widen_iff` | new | PROVED (ℝ arithmetic; `_of_gt` from `rebase_widens`' fourth conjunct) |
| `floorRebase_widens` | new | PROVED (needs `P.hκ1 : κ < 1`) |
| `gate_floor_inactive`, `gate_floorRebase_bound`, `gate_contract_floor`, `gate_widen_iff_floor`, `gate_uniform_iff_floor` | new (`gate_floor_inactive`: `hκr0` dropped as unused, 2026-12-18) | PROVED (Part A landing) |
| `reduction_run_never_widens_floor` | new | PROVED (the old proof with `gate_contract_floor`) |
| `reductionArm_of_memberF`, `reduction_theorem1_floor` | new (review A1; `reductionArm_of_memberF`: `h_kr0` dropped as unused, 2026-12-18) | PROVED (`gate_floor_inactive`; the old proof of `reduction_theorem1` with `gate_contract_floor`) |

### A.4 Membership after every restoration resume

```lean
/-- The resumed width is the floored re-base (a transcription identity). -/
theorem resumeState_tau (hPK : PK P cfg.K) :
    (resumeState cfg s o xr).funnel.τ = P.floorRebase s.funnel.τ o.hR.toR

/-- **Membership after every restoration resume** (both arms and the all-rows continuation
reach S:8756-8763). `measV` reads `max 0 h.toR`; RS-22 gives `evr.h = hR` and `hR ≥ 0` when
finite, and `toR` of a non-finite reading is `0`, so `θ = hR.toR ≤ max _ hR.toR`. -/
theorem resumeState_member (hr22 : RS_22 O) (hsub : O.sub i o) :
    Member (resumeState cfg s o xr)

/-- **Membership after a commit in `Regime5`, or after a resume.** A commit that `Regime5`
admits is an f- or h-type judged `ACCEPT·COMMIT` (it excludes failure steps, SOC and slack-reset
commits, zero-step and full-step commits); its committed `h` is the judged `ctx.hNew`
(`RefConform.commitEv`, EV-8 opened); the judge tests Eq. (8), `hNew ≤ τ`, before either
acceptance (L:324-337: outside full-step mode every accepting branch lies under `hn ≤ F.τ`), so an
f-accept leaves `τ` unchanged above `hNew`, and an h-accept has
`τ' = (1−κ)hNew + κτ = hNew + κ(τ − hNew) ≥ hNew` for `κ ≥ 0`. No pre-state membership is needed. -/
theorem member_of_commit_or_resume (hκ : 0 ≤ cfg.K.κ)
    (hr22 : RS_22 O) (hm : Mirror s) (h : MajorRef cfg O c s (.cont s') a)
    (hcr : c.commits = true ∨ c.resumes = true)
    (hreg : c.commits = true → Regime5 cfg c s a) (hnn : HNN s') : Member s'
```

**Changed after statement review (2026-12-18), re-read pending: `hm : Mirror s` added.** The
approved form (without `hm`) is FALSE. Counterexample, **rule-level, unreachable pre-state**: P2
major 1 (the f-type commit `0 → ½`, answers `cmA1`, oracles with RS-22) replayed from a started
pre-state with `τ = 1/100`, `funnel.full = true`, `fs = none`. `Regime5` holds: no B2, not the zero
leaf, `ExcAt .fullStep` reads `(preludeState …).fs.isSome`, which is false, and none of the other
exclusions applies. The judge takes its full-step bypass (`F.full`) and accepts with `τ`
unchanged; `acceptKind` reads `fs`, so the leaf is `.accept .f .commit`. The committed point has
`h = ½ > 1/100 = τ`, so `Member s'` fails, while `hκ`, RS-22 and `HNN s'` hold. `Mirror`
(`fs.isSome ↔ funnel.full`) is the invariant that excludes this pre-state: it holds on every
reachable state (`mirror_step`), and `regime5_combined_count` supplies it along its run from
`p5_run_inv`, so that statement is unchanged.

Rider 1 (fix round): the draft's `hK : 0 < β ∧ β ≤ 1 ∧ 0 ≤ κ ∧ κ ≤ 1` is trimmed to `hκ : 0 ≤ κ`.
Checked against the model's judge (L:320-337): the full-step branch (`F.full`) accepts without
Eq. (8); every other accept lies in the else-branch of `if ¬ hn ≤ F.τ` (L:325-327). Neither `β`
nor `κ ≤ 1` is read. **The trim's argument was wrong (corrected 2026-12-18)** where it said
"`Regime5` excludes full-step commits": `Regime5` excludes commits with the WATCH armed
(`fs.isSome`, through `RegimeU`'s `ExcAt .fullStep`), while the judge's bypass reads the funnel's
mode (`funnel.full`); the two agree only under `Mirror`. The trim of `hK` to `hκ` stands; the
missing hypothesis was `Mirror s`.

**The full-step check (2026-12-18).** Every other Part A and Part B statement whose argument could
rely on "`Regime5` excludes full-step commits" was checked for the same gap:
- `regime5_combined_count` (A): supplies `hm` from `p5_run_inv` (`Init` and the run); unchanged.
- `resumeState_member`, `resumeState_tau` (A): no commit, no `Regime5`; no gap.
- `p4_floor_active` (A): a resume from a pre-state with `full = false`, `fs = none` (`Mirror`
  holds, `rfF_mirror`); no gap.
- `sr2_major`, `sr2_major_post` (A, in meaning): carry `hm : Mirror s` since 2026-12-17; no gap.
- `p5_reject`, `prefix_core`'s `hrej` (B): about a REJECTED trial; with `full = true` the judge
  accepts every finite trial, so a `JudgedFin` reject in `Regime5` cannot occur there; the Part B
  restatement changes only the `pred` readings (`predT`); no reliance on the bypass.
- `plain_commit_step_floor_core`, `plain_commit_step_floor`, `plain_commit_move` (B): about the
  commit's move (`xTrialB`, `PlainProj`), not its acceptance test; no reliance.
- `sr2_zero_dichotomy`, `zero_dichotomy_not_converge`, `regime5_not_converge` (B): from `Init`
  (the mirror along the run); their Part B change is `PlainProj`; no reliance.
- The box chain (`accept_inBox_exact`, `failureStep_inBox_exact`, `box_reach_exact`, `xT_inBox`,
  `accept_inBox_of`, `commitPoint_shape`) (B): reads the trial point's form, for every verdict;
  no reliance.
Outcome: no other statement has the gap.

**Retired (review A1): `SqpDriverSr2.resumeStep_reductionArm`** (Sr2:1114-1116) and
**`resumeStep_reductionArm_runLS`** (Sr2:2024-2027). OLD:

```lean
theorem resumeStep_reductionArm {P : FunnelParams} {κr : ℝ} {st st' : St (Pt σ) ℝ}
    (h : ResumeStep P κr st st') (hred : ∃ y, st'.x = y ∧ (measV y.2).θ ≤ κr * (measV st.x.2).θ) :
    ReductionArm P κr (stepLS st'.x 0) st st'
theorem resumeStep_reductionArm_runLS {P : FunnelParams} {κr : ℝ} {E : ℕ → Pt σ} {pr : ℕ → ℝ}
    {st st' : St (Pt σ) ℝ} (h : ResumeStep P κr st st')
    (hred : (measV st'.x.2).θ ≤ κr * (measV st.x.2).θ) :
    ReductionArm P κr (runLS E pr) st st'
```

**Deleted at the Part A landing (2026-12-18)**: no alias and no historical copy; their 0.2.1
statements live in the history, and their entries are removed from `GlobalizationAxioms.lean` and
`globalization-axioms.txt` (the audit rule as amended 2026-12-18, PROCESS.md rule 10). Both are
FALSE at `af040ad00`: `ResumeStep` now gives `st'.s = floorRebase st.s h_r`, and
`ReductionArm` asks for `rebase st.s h_r`. Counterexample (the statement review's): `κ = ½`,
`κr = 0.1`, `st.s = 1`, `θ(st.x) = 100`, `θ(y) = 10`; then `st'.s = max(5.5, 10) = 10`, while
`rebase 1 10 = 5.5`. RULE-LEVEL. NEW in their place:

```lean
theorem resumeStep_reductionArmF {P : FunnelParams} {κr : ℝ} {st st' : St (Pt σ) ℝ}
    (h : ResumeStep P κr st st') (hred : ∃ y, st'.x = y ∧ (measV y.2).θ ≤ κr * (measV st.x.2).θ) :
    ReductionArmF P κr (stepLS st'.x 0) st st'
theorem resumeStep_reductionArmF_runLS {P : FunnelParams} {κr : ℝ} {E : ℕ → Pt σ} {pr : ℕ → ℝ}
    {st st' : St (Pt σ) ℝ} (h : ResumeStep P κr st st')
    (hred : (measV st'.x.2).θ ≤ κr * (measV st.x.2).θ) :
    ReductionArmF P κr (runLS E pr) st st'
```

**Re-routed (statement text unchanged, meaning changed through `ResumeStep`):**
`sr2_tail_never_widens` (Sr2:2038-2056) and `sr2_tail_never_widens_of_ref` (Sr2:2059-2071) through
`resumeStep_reductionArmF_runLS` and `reduction_run_never_widens_floor`; `sr2_tail_theorem1`
(Sr2:2073-2091) through `resumeStep_reductionArmF_runLS` and `reduction_theorem1_floor` (it rested
on `reduction_theorem1`, rebase form). Their hypotheses already give what the floored forms need
(`0 ≤ κr < 1`, membership at `K`). `SqpDriverSr2Model.p4_prefix_run` (Sr2Model:488-517; NOT in
the review) applies the retired `resumeStep_reductionArm`; its statement is kept (its conclusion
`SqpResume.ReductionArm … (proj cmS2) (proj cmS3)` stays true: the floor is inactive at
`h_r = ¼ ≤ τ`) and its proof goes through `resumeStep_reductionArmF`, then
`reductionArm_of_memberF` with `hin` the P2 requester's membership (`θ = ½ ≤ 100`), which makes
that lemma non-vacuous on the driver.

**Changed (NOT in the review): `SqpResume.hvenResume_cases`** (Resume:146-152). OLD:

```lean
theorem hvenResume_cases {P : FunnelParams} {O : ResumeObs X} {εf κr : ℝ} {D : LSData X}
    {st st' : St X ℝ} (h : HvenResume P O εf κr D st st') :
    ReductionArm P κr D st st' ∨ ∃ y, O.feas y ≤ εf ∧ st' = ⟨y, P.rebase st.s (D.meas y).θ⟩
```

NEW:

```lean
theorem hvenResume_cases {P : FunnelParams} {O : ResumeObs X} {εf κr : ℝ} {D : LSData X}
    {st st' : St X ℝ} (h : HvenResume P O εf κr D st st') :
    ReductionArmF P κr D st st' ∨ ∃ y, O.feas y ≤ εf ∧ st' = ⟨y, P.floorRebase st.s (D.meas y).θ⟩
```

Why: both disjuncts quote the re-base of `HvenResume`, which is floored. The capped outcomes
`sqp_capped_resume_outcome_of_reference_steps` and `…_of_eventual_reference_steps` quantify over
`HvenResume` steps; their text and proofs are unchanged (`resume_finite_theorem1` reads no
re-base), and their meaning moves with `HvenResume`.

**Changed in meaning (review A2): `SqpDriverP5Inf.extract_hvenCritRun`** (P5Inf:539-…). Its
statement text is unchanged; it now produces an `HvenCritRun` whose `r_coh'` is the floored
re-base. What changes in its proof and its helpers: the internal `hRS` of `prefix_core`
(P5Inf:359-361) and of `extract_prefix` (P5:1011-1013) unfold `ResumeStep` to `P.rebase`, and
become `P.floorRebase`; the `r_coh'` transfer inside `extract_hvenCritRun` (P5Inf:732-739)
type-checks unchanged (both fields are floored); `d2Z_kind`'s proof (Witness2DApply:701-711) and
`p5_w2_zero_tol`'s proof (Witness2DApply:786-793; the review attributed these lines to
`d2Z_kind`) unfold `FunnelParams.rebase` on `r_coh'` and must unfold `floorRebase` (a `max`) as
well. The `hrej` copies (B3) are listed in §B.4.

**Changed: `SqpDriverSr2.resumeStep_widens`** (Sr2:2009-2011). OLD:

```lean
theorem resumeStep_widens {P : FunnelParams} {κr : ℝ} {st st' : St (Pt σ) ℝ}
    (h : ResumeStep P κr st st') (hgt : st.s < (measV st'.x.2).θ) :
    st.s < st'.s ∧ st'.s < (measV st'.x.2).θ
```

NEW:

```lean
theorem resumeStep_widens {P : FunnelParams} {κr : ℝ} {st st' : St (Pt σ) ℝ}
    (h : ResumeStep P κr st st') (hgt : st.s < (measV st'.x.2).θ) :
    st.s < st'.s ∧ st'.s = (measV st'.x.2).θ
```

Why: `ResumeStep` re-bases by `floorRebase`; for `τ < h_r`, `floorRebase τ h_r = h_r`
(`floorRebase_of_gt`). The old second conjunct (the resumed point lies outside) is FALSE at
`af040ad00`. RULE-LEVEL, as before.

**Changed: `SqpDriverP5Count.regime5_combined_count`** (P5Count:1097-…). (**hq dropped in Part B; its Part A proof review covered the version
with hq**: `hq : QP_14 O` dropped as unused at the Part B landing, 2026-12-18, Appendix E.B.) The hypothesis at
P5Count:1130, OLD (verbatim):

```lean
        (measV (seq (ι a)).ev).θ ≤ (seq (ι a)).funnel.τ →
```

NEW:

```lean
        (a = 0 → (measV (seq (ι 0)).ev).θ ≤ (seq (ι 0)).funnel.τ) →
```

Why: for `a ≥ 1`, `seq (ι a)` is the state right after the major that ends stretch `a − 1`,
which commits or resumes (the theorem's own export), so membership holds by
`member_of_commit_or_resume` (the run hypotheses already include `MajorRef`, `Regime5` on
`[K₀, N)`, `RS_22` and `HNN (seq 0)`, from which `HNN` along the run follows, `hnn_step`). For
`a = 0` the stretch starts at `K₀`, and membership there stays a hypothesis: before `K₀` the run is
unrestricted (a watchdog revert can leave the point outside, a B2 move, a full-step commit, or a
zero commit with a nondeterministic re-evaluation, EV-9, can too).

**Unchanged in text, changed in meaning through `CritPrefix.r_coh'`:** `sq1_combined_count`
(P5Count:631) and `sq1_combined_bound` (P5Count:863). `hmem` stays a hypothesis of these abstract
statements. Their docstrings change: "`hmem` FAILS after a feasibility-arm resume that lands
outside its funnel" becomes "`hmem` holds after every restoration resume at `af040ad00`
(`resumeState_member`); it can fail after a watchdog revert (warm full-step only, at most once),
a B2 move, a full-step commit, a zero-step commit from a point outside its funnel (the unjudged
commit keeps `τ` and moves to `x` or `x + v`, A.4's `a = 0` case), or a rollback (N1, N2: the
restored snapshot's membership is not re-established)" (review rider 2).

**Relabelled (review rider 3; docstrings only).** `clamp_gate`, `flCut_gate`, `flCut_gate_eq` and
`gate_implies_klvExit` (SqpResume:220-273) are facts of Eq. (13) alone, as `gate_rebase_bound`,
`gate_contract`, `gate_widen_iff`, `gate_uniform_iff` already are (D.4): each docstring says "a
fact about the bare Eq. (13) re-base; the shipped SQP resume is floored, and the floor is inactive
under the gate from inside the funnel (`gate_floor_inactive`), so the fact transfers there".
`HvenResume` and its constructors are re-anchored (§A.1).

| Statement | New/changed | Class |
|---|---|---|
| `resumeState_tau` | new | PROVED (needs `PK`) |
| `resumeState_member` | new | PROVED, reads RS-22 [R] |
| `member_of_commit_or_resume` | new (`hκ` trimmed, rider 1); **changed after statement review (2026-12-18), re-read pending**: `hm : Mirror s` added | PROVED, reads `RefConform` (EV-4, EV-8 opened, [R]), RS-22 [R] and `Mirror` |
| `resumeStep_widens` | changed | PROVED (RULE-LEVEL) |
| `resumeStep_reductionArmF`, `resumeStep_reductionArmF_runLS` | new (A1) | PROVED (RULE-LEVEL; definitional) |
| `resumeStep_reductionArm`, `resumeStep_reductionArm_runLS` | retired (A1); DELETED 2026-12-18, audit entries removed (PROCESS.md rule 10) | — |
| `hvenResume_cases` | changed | PROVED (definitional) |
| `regime5_combined_count` | changed (one hypothesis weakened) | [C], as before |
| `sq1_combined_count`, `sq1_combined_bound` | docstring and meaning | [C], as before |
| `sr2_tail_never_widens`, `sr2_tail_never_widens_of_ref`, `sr2_tail_theorem1` | meaning; proofs re-routed (A1) | RULE-LEVEL, as before |
| `extract_hvenCritRun` | meaning (A2) | [C], as before |

**`hmem` after the watchdog revert is NOT a fact** (F26; the pinned test
`WatchdogRebaseNeverWidensTheFunnel` has `h = 330` against `τ = 65.6`). The revert is warm
full-step only and fires at most once per solve. Every docstring that claims membership "after
every resume" says "after every restoration resume".

### A.5 Witnesses (rules 5, 6) for Part A

- The P2 run (`SqpDriverModel`/`SqpDriverP2Model`/`SqpDriverSr2Model`, five majors) has two
  reduction-arm resumes at `x_r = ¾` (`h_r = ¼`) and `x_r = 19/20` (`h_r = 1/20`). The width there
  is at least the seeded `max(τbar, κbar·h₀) ≥ 100` re-based once, so `h_r ≤ τ` at both, the floor
  is inactive (`floorRebase_of_le`), and **every recorded width is unchanged**. These resumes
  exercise `resumeState_member` and `resumeState_tau` non-vacuously, but only on the inactive
  branch.
- `floorRebase_widens`, `floorRebase_of_gt`, `resumeStep_widens` (new): the hypothesis `τ < h_r`
  is satisfiable (an arithmetic instance `τ = 1`, `h_r = 2`, `κ = ½` gives `τ⁺ = 2`,
  `rebase = 3/2`). On the driver it is exercised by the next witness.
- **W-A1, the floor ACTIVE on the driver (required; lands with the Part A proofs).** One major
  from a hand-built state: the P2 run's E2 major 2 (`ladderRestoration .resumed false`, the
  reduction-arm resume to `x_r = ¾`) replayed with the width lowered. In `SqpDriverSr2Model`:
  `cmS2F := { cmS2 with funnel := ⟨1/100, 1/100, false, true, false⟩ }` (the requester at `x = ½`,
  `f = 0`, `h_e = ½`, started, `fs = none`), the same answers `cmA2` and sub-solve answers as
  `cm_major2`, and `cmS3F := { cmS3 with funnel := ⟨1/4, 1/4, false, true, false⟩ }` (`x_r = ¾`,
  `f = ¼`, `h_r = ¼`). Constants `cmK` (`κ = ½`) and `cmCfg.rrr = κr = ½`: the reduction gate
  holds with equality (`h_r = ¼ = κr·h_e`), Eq. (13) gives `rebase (1/100) (1/4) = 1/8 + 1/200 =
  13/100 < ¼`, so the floor acts and `τ⁺ = max(13/100, ¼) = ¼`. The width widens by
  `¼ − 1/100 = 6/25 = h_r − τ`, of which `3/25 = κ(h_r − τ)` is the floor's extra
  (`floorRebase_widens`, all three conjuncts with these numbers). The resumed point sits on the
  boundary, `θ = τ⁺ = ¼` (A.3, "Lost (margin)").

  ```lean
  /-- **The floor acting on the driver.** RULE-LEVEL in its pre-state: `τ = 1/100` with the
  requester at `h = ½` is not claimed reachable from `Init` here (it needs a transition that leaves
  the point outside its funnel, A.4). The route of major 2 reads no width before the restoration
  shell (no judge call on the E2 route; the entry rule reads counters, the resume gate reads
  `h_e` and the answer), so the leaf and every recorded reading are `cm_major2`'s. -/
  theorem p4_floor_active :
      Major cmCfg cmO (.ladderRestoration .resumed false) cmS2F (.cont cmS3F) ∧
      cmS2F.funnel.τ < (measV cmS3F.ev).θ ∧ cmS3F.funnel.τ = 1 / 4 ∧
      cmS3F.funnel.τ = cmP.floorRebase cmS2F.funnel.τ (measV cmS3F.ev).θ ∧
      Member cmS3F ∧ (measV cmS3F.ev).θ = cmS3F.funnel.τ ∧
      ResumeStep cmP cmCfg.rrr (proj cmS2F) (proj cmS3F) ∧
      ReductionArmF cmP cmCfg.rrr (stepLS (proj cmS3F).x 0) (proj cmS2F) (proj cmS3F) ∧
      ¬ SqpResume.ReductionArm cmP cmCfg.rrr (stepLS (proj cmS3F).x 0) (proj cmS2F) (proj cmS3F)
  ```

  Landed (2026-12-18) as stated, with `open SqpResume in` (so `ReductionArmF` resolves as written),
  fourteen helper lemmas (`cmS2F`, `cmS3F` are the two `def`s; the route of major 2 replayed:
  `cmF_prelude2`, `cmF_Q` (the requester is `cmQ` with the lowered width), `cmF_S3` (the resume
  writes: `max(13/100, ¼) = ¼`), `cmF_ansOk2`, `cmF_pqp2`, `cmF_resto`, `cmF_major2`; for `rfO`:
  `rfF_ans2`, `rfF_conf`, `rfF_hnn`, `rfF_mirror`; readings `cmF_S3_ev`, `cmF_θ3`, `cmF_θ2`), and
  the companion `p4_floor_active_apply`, which states the numbers through `floorRebase_of_gt`,
  Eq. (13)'s `13/100`, the three conjuncts of `floorRebase_widens` (`6/25`, `3/25`, and the ratio),
  `floorRebase_widen_iff`, the `∃` direction of `gate_widen_iff_floor`, `gate_floorRebase_bound`
  ATTAINED, and `Member cmS3F` through `member_of_commit_or_resume` (its resume half, with `hm`
  from `rfF_mirror`). `p4_floor_active` itself goes through `resumeState_tau`,
  `resumeState_member`, `sr2_major_post`'s resume conjunct, `resumeStep_widens` and
  `resumeStep_reductionArmF`.

  It makes non-vacuous, on the ACTIVE branch: `resumeState_tau` (`τ⁺ = floorRebase (1/100) (¼) =
  ¼`), `floorRebase_of_gt`, `floorRebase_widens`, `floorRebase_widen_iff`, `resumeState_member`
  and the resume half of `member_of_commit_or_resume` (with equality), `resumeStep_widens` (new
  form: `1/100 < ¼` and `τ⁺ = θ`), `resumeStep_reductionArmF`, `gate_widen_iff_floor` (its `∃`
  direction: `τ = 1/100 < κr·h_e = ¼`), `gate_floorRebase_bound` (attained:
  `max((1−κ)κr·h_e + κτ, κr·h_e) = max(13/100, ¼) = ¼ = τ⁺`) and `sr2_major_post`'s resume
  conjunct. Its last conjunct is the statement review's A1 counterexample on the driver: the
  retired `resumeStep_reductionArm`'s conclusion is false here (RULE-LEVEL). It does not exercise
  `gate_floor_inactive` or `reductionArm_of_memberF` (the requester is outside, `h_e = ½ > τ`):
  those are exercised on the P2 run's own resumes (`p4_prefix_run`, inactive branch).
- `regime5_combined_count` (changed): re-applied on the 1-D tolerance-zero witness
  (`SqpDriverZeroTolWitness`) and the 2-D content witness (`SqpDriverP5Witness2DApply`).
  **Corrected 2026-12-18 (Part A proof review, rider R3):** this bullet said both witnesses supply
  `hmem`; the 1-D witness does not exercise the count: `p5b_zero_tol` and `p5b_zero_tol_reach`
  (`SqpDriverZeroTolWitness.lean:771-773`, `807-809` at the Part A landing) discard its count
  conjunct. Only the 2-D witness (`p5_w2_regime5_combined_reach`, stretches `a ≤ b ≤ 3`) exercises
  the count, and it also exercises the derived branch of `member_of_commit_or_resume` for
  `a = 1..3`. Neither run has a resume, so the `c.resumes` half of `member_of_commit_or_resume` is
  exercised only through the P2 run. (`hq : QP_14 O` was dropped from `regime5_combined_count` in
  Part B, Appendix E.B; its Part A proof review covered the version with `hq`.)
- New hypothesis `hκ : 0 ≤ κ` (trimmed, rider 1): the shipped `κ = 0.5` (FH) satisfies it;
  `cmK` does (`κ = ½`).
- **Part A proof review, rider R6 (a Lean witness of the `Mirror` counterexample): DECLINED
  (2026-12-18).** The counterexample to `member_of_commit_or_resume` without `hm` (§A.4) has a
  pre-state that is unreachable from `Init` (`Mirror` holds on every reachable state,
  `mirror_step`), so it is rule-level only. A Lean witness would need a hand-built state with
  `funnel.full = true` and `fs = none` threaded through `runMajor`'s whole prelude, for a statement
  that no reachable run can exhibit. The prose counterexample, with its numbers (`τ = 1/100`, the
  committed `h = ½`), is in §A.4 and in the theorem's docstring.

---

## B. Part B: the exact box

**Status: PROVED (Lean), 2026-12-18; statements REVIEWED (statements) 2026-12-18; proofs pending
spot review.** The statements below are the reviewed text; the landing's dated departures (the
unused hypotheses dropped, the helpers, the placement) are listed in the Part B paragraph at the
head of this note and in Appendix E.B.

Part B reads the P1 model, `BoxSig`, `BoxConform`, `MajorBox`, `ClampSpec` and two **interface
names** that Part C instantiates (§D.1): `qsV cfg s a`, the answer the verdict pipeline routes on,
and the RECORDED bit `Ans.zeroed`. It names no other Part C definition.

### B.1 Definitions (new or changed)

```lean
/-- NEW (BX-6, F1). The step the driver judges: the clamp of the trial, minus `x`. Over ℝ,
`x + stepP σ x v = σ.clamp (x + v)`. In IEEE the code's `p'_i = fl(bound − x_i)` on a clamped
coordinate, so `x_trial − x = p'` holds only up to half an ulp of `bound − x_i` (gap B-G1). -/
def stepP (σ : Sig) (x v : Vec σ.n) : Vec σ.n := σ.clamp (x + v) - x

/-- NEW. `step_changed` (S:1436-1437) over ℝ: the clamp moved the trial. In IEEE a snap of an
unclamped coordinate sets `point_changed`, not `step_changed` (gap B-G2). -/
def Chg (σ : Sig) (x v : Vec σ.n) : Prop := σ.clamp (x + v) ≠ x + v

/-- NEW (BX-3′). The clamp is the coordinatewise clamp onto `[lb, ub]`
(`cwiseMax(lower).cwiseMin(upper)`), not only a map into the box (`ClampSpec`, BX-3). -/
def ClampExact (B : BoxSig σ) : Prop :=
  ∀ y i, ((σ.clamp y i : ℝ) : EReal) = max (B.lb i) (min ((y i : ℝ) : EReal) (B.ub i))

/-- NEW. The main trial point: `x` itself when the projection block zeroed the step, else the
clamp (S:11871-11885). `z` is the RECORDED bit `Ans.zeroed`; Part C ties it to the code's guard
(QP-17). -/
def xTrialB (σ : Sig) (z : Bool) (x v : Vec σ.n) : Vec σ.n := if z then x else σ.clamp (x + v)

/-- INTERFACE (instantiated by Part C). The answer the verdict pipeline routes on. At
`907091f84` it is `qsE a` (L:1183); Part C sets it to `qsE' cfg s a`. Part B reads only its
`p`, `regionLimited` and `seed`. -/
def qsV (cfg : Cfg) (s : DState σ) (a : Ans σ) : QpOut σ := qsE a      -- Part C: qsE' cfg s a
```

New `Ans` fields (RECORDED; Part B):

```lean
  /-- RECORDED: the projection block zeroed the main step (S:11878-11885; QP-17 in Part C) -/
  zeroed : Bool
  /-- RECORDED predicted decreases (BX-7): the main or E3 trial (S:11894-11895), the
  failure-step offer (S:11660-11661), the routed floor exit (S:11766-11767), each of the
  PROJECTED (or zeroed) step -/
  predT : Rd
  predF1 : Rd
  predFl : Rd
```

The model edits (OLD text quoted from L at `54f1caf19`):

| Site | OLD (verbatim) | NEW |
|---|---|---|
| `mainCtx` (L:1217-1218) | `⟨s₂.ev.f, a.evT.f, s₁.ev.h, a.evT.h, (qsE a).pred, s₂.rej⟩` | `⟨s₂.ev.f, a.evT.f, s₁.ev.h, a.evT.h, a.predT, s₂.rej⟩` |
| `F1gate` (L:1198-1200) | `a.qs.pred.gtR 0 ∨ …` | `a.predF1.gtR 0 ∨ …` |
| `f1Ctx` (L:1203-1204) | `⟨s₂.ev.f, a.evF1.f, hOld, a.evF1.h, a.qs.pred, s₂.rej⟩` | `⟨s₂.ev.f, a.evF1.f, hOld, a.evF1.h, a.predF1, s₂.rej⟩` |
| `verdictPipe.xT` (L:1283-1284) | `… else if socApplied then a.socA.p.map (fun v => sO.x + v)` / `else (qsE a).p.map (fun v => sO.x + v)` | `… else if socApplied then a.socA.p.map (fun v => σ.clamp (sO.x + v))` / `else (qsE a).p.map (xTrialB σ a.zeroed sO.x)` (signature unchanged; see below) |
| `Major.failureStep` commit (L:1783) | `commitState cfg sF a ((dispS cfg s a).x + v) a.qs.seed true` | `commitState cfg sF a (σ.clamp ((dispS cfg s a).x + v)) a.qs.seed true` |
| `SqpDriverRun.finish`, `.f1 v` arm (Run:242; review B2) | `else .cont (commitState cfg sF a ((dispS cfg s a).x + v) a.qs.seed true` | `else .cont (commitState cfg sF a (σ.clamp ((dispS cfg s a).x + v)) a.qs.seed true` |
| `SqpDriverTranscription.major_failureStep_iff` (Transcription:231; NOT in the review) | `else .cont (commitState cfg sF a ((dispS cfg s a).x + w) a.qs.seed true` | `else .cont (commitState cfg sF a (σ.clamp ((dispS cfg s a).x + w)) a.qs.seed true` |
| `floorExitRouted`, `feasibleFailureExit`, `routedRestoration` (L:1792-1793, 1799-1801, 1810-1812) | `(if a.qs.p.isSome then a.qs.pred else .nan)` | `(if a.qs.p.isSome then a.predFl else .nan)` |
| `SqpDriverRun.brNF` (Run:94; NOT in the review) | `if FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.qs.pred else .nan) then` | `if FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.predFl else .nan) then` |
| `major_floorExitRouted_iff`, `major_feasibleFailureExit_iff`, `major_routedRestoration_iff` (Transcription:247, 259, 274; NOT in the review) | `FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.qs.pred else .nan)` | `FloorExit cfg a.within (dispS cfg s a).ev.f (if a.qs.p.isSome then a.predFl else .nan)` |
| `AnsOk` F1 clause (L:1623) | `(Pfail cfg s a ∧ F1pre cfg sD a → ∀ v, a.qs.p = some v → O.ev .values (sD.x + v) a.evF1)` | `(Pfail cfg s a ∧ F1pre cfg sD a → ∀ v, a.qs.p = some v → O.ev .values (σ.clamp (sD.x + v)) a.evF1)` |
| `AnsOk` main clause (L:1624) | `(Popt0 cfg s a → ∀ v, (qsE a).p = some v → O.ev .values (sD.x + v) a.evT)` | `(Popt0 cfg s a → ∀ v, (qsV cfg s a).p = some v → O.ev .values (xTrialB σ a.zeroed sD.x v) a.evT)` |
| `AnsOk`, a new LAST conjunct (after the SOC clause, L:1625; review B3) | — | `(Popt0 cfg s a → (qsV cfg s a).p = none → a.predT.fin = none)` (BX-8) |
| `SocAns.ev` (docstring, L:534) | "the trial values at `x + p_soc`" | "the trial values at `σ.clamp (x + p_soc)`" (SOC-5, F16); the relation `O.soc` is unchanged |

The F1 clause keeps `a.qs`: the failure-step offer skips a refused answer (F12), so wherever
`F1pre` holds the routed answer is the dispatch answer. `ladderRestoration`'s candidate
(L:1757-1760) already clamps; Part C adds its suppression.

**The three copies of the failure-step commit change together** (review B2): `Major.failureStep`
(L:1783), `finish`'s `.f1` arm (Run:242) and `major_failureStep_iff` (Transcription:231). `MajorBox`
is defined through `runMajor`, so with only L:1783 edited `failureStep_inBox_exact` would be false
and `runMajor_cases` would not hold. Likewise the routed floor exit's `pred` changes in `Major`
(L:1792-1812), in `brNF` (Run:94) and in the three `iff` lemmas (Transcription:247, 259, 274); the
proofs of `sound_nf` (Cases:169), `sound_route`, `brRoute_nf`, `runMajor_complete`, `path_nf` and
`q_nf` re-run.

**`verdictPipe` keeps its signature** (a correction to the draft's "the pipeline gains the `cfg s`
it needs"). The pipeline takes `cfg s₁ sO a`, not the major-start state `s`, so `qsV cfg s a`
cannot be written inside it without a new argument, and a new argument would change the text of
every statement that names `verdictPipe` (52 lines, §E). In Part B `qsV cfg s a` is `qsE a` by
definition, so the main arm reads `(qsE a)`; the statements at the boundary (`AnsOk`, `BoxConform`,
`ConformAt`, `HonestRL`, `commitPoint_shape`, `p5_reject`, `prefix_core`) read `qsV`. Part C, which
re-points every routed read of the pipeline (`firstV`, `F1v`, `acceptKind` and `xT`) to `qsE'`,
either threads `s` through the pipeline or states `qsE'` on `s₁, sO`; that choice is a Part C
item. **Correction (2026-12-18, review rider R1):** it DOES change Part B statements: every Part B
statement that names `qsE a` as the pipeline's answer or `ZeroStep cfg (qsE a)` is restated by
Part C, with no new interface name: `pipe_xT`, `vOut_plain`, `vOut_plainS`, `vOut_zero`,
`v1_accepts_step`, `verdictPipe_xT`, `vOut_zeroStep`, `plain_commit_step` and
`major_eqbHandoffZero_iff` (§D.1, §D.4). Part C is held and will be restated against the later
no-progress code.

**BX-8 is an `AnsOk` clause, not a `BoxConform` field** (review B3 offered either). Its consumers
(`qsE_pred_none` → `accept_has_step` → `runMajor_sound`, `MajorAns.major`, and through them the P4
and P5 statements) hold `AnsOk` and not `BoxConform`; a `BoxConform` field would put the box
conformance into the transcription theorems, which are box-agnostic. It is placed LAST, so the
six existing clauses keep their positions; one projection changes (`hok.2.2.2.2.2`, the SOC
clause, in `xT_inBox`, which is restated anyway). `AnsOk`'s docstring ("recorded readings carry no
constraint here") gains: "except BX-8, a recording convention for `predT` when the routed answer
has no step".

`BoxConform` (SqpDriverBox:337-342), OLD:

```lean
structure BoxConform (B : BoxSig σ) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  build : BuildBox B a.qctx (buildState (preludeState cfg s a) a).x
  inBoxTol : a.inBoxTol = true → ∀ v, a.qs.p = some v → InStep B a.qctx cfg.feasTol v
  b2 : ∀ x ev, a.b2 = some (x, ev) → x = σ.clamp (preludeState cfg s a).x
  sr : ∀ ε v, 0 ≤ ε → (qsE a).p = some v → InBoxε B ε ((dispS cfg s a).x + v) →
    InBoxε B ε a.srX
```

NEW (one field added, one restated):

```lean
structure BoxConform (B : BoxSig σ) (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  build : BuildBox B a.qctx (buildState (preludeState cfg s a) a).x                     -- BX-1
  inBoxTol : a.inBoxTol = true → ∀ v, a.qs.p = some v → InStep B a.qctx cfg.feasTol v     -- BX-2
  b2 : ∀ x ev, a.b2 = some (x, ev) → x = σ.clamp (preludeState cfg s a).x                 -- BX-4
  b2out : ∀ x ev, a.b2 = some (x, ev) → ¬ InBoxε B 0 (preludeState cfg s a).x            -- BX-4′
  sr : ∀ ε v, 0 ≤ ε → (qsV cfg s a).p = some v →
    InBoxε B ε (xTrialB σ a.zeroed (dispS cfg s a).x v) → InBoxε B ε a.srX              -- BX-5
```

`RS_23` (NEW, beside `RS_19`):

```lean
/-- RS-23 [R] (S:8333-8343): the point a sub-solve hands back is the clamp of `original_x(rs.x)`
when sized, finite and off the box, so every point the resume or the kept exit installs is in
the box EXACTLY, whatever the sub-solve did. The ℝ model cannot represent a non-finite `xr`; the
code's non-finite read-back never resumes (RS-10). -/
def RS_23 (B : BoxSig σ) (O : Oracles σ) : Prop :=
  ∀ i o xr, O.sub i o → o.xr = some xr → InBoxε B 0 xr
```

The P5 trial map, `ConformAt` (P5:128-135), REJECT_SHRINK clause, OLD:

```lean
    ((leaf k).label = .REJECT_SHRINK → ∃ v, (qsE (ans k)).p = some v ∧
        T.trial j r = ((seq k).x + v, (ans k).evT) ∧ T.pred j r = (qsE (ans k)).pred.toR) ∧
```

NEW:

```lean
    ((leaf k).label = .REJECT_SHRINK → ∃ v, (qsV cfg (seq k) (ans k)).p = some v ∧
        T.trial j r = (xTrialB σ (ans k).zeroed (seq k).x v, (ans k).evT) ∧
        T.pred j r = (ans k).predT.toR) ∧
```

The commit clause is unchanged. **Correction (review B4).** The draft wrote `σ.clamp ((seq k).x + v)`
here, justified by "a rejected trial is never zeroed". That is true of the code (a zeroing sets
`step_norm := 0` with `!region_limited`, so `zero_step` holds and nothing is judged: S:11878-11885,
11918-11920, verified at `af040ad00`), but in Part B `Ans.zeroed` is a free RECORDED bit, and only
Part C's QP-17 makes it false at a judged major: the draft's form read Part C. The clause now reads
the main trial point `xTrialB` as recorded, which holds for every value of the bit; under QP-17
(Part C) `zeroed = false` at every `REJECT_SHRINK` major and the trial is the clamp. The
alternative the review offered, a Part B [R] row tying `zeroed` to the zero-step verdict, is not
taken: it would have to name the zero-step test, whose definition Part C changes. The trial map is
now the PROJECTED radius-Δ step: P5-LROWS reads the L-rows on `p'` and `pred(p')`, and a reading
justified from the QP's solution picks up the projection's perturbation (QP-3 re-purposed, B.2).
`(seq k).x = (dispS …).x` on tails, because B2 never fires along a run from an in-box start
(B.5; from a start left off the box it can fire, rider 5).

**The run's own trial map, on the same terms** (review B3). `SqpDriverP5Inf.trialVal` and
`predVal` (P5Inf:136-144), OLD:

```lean
def trialVal (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ) (k : ℕ) : Pt σ :=
  if (leaf k).label = .REJECT_SHRINK then ((seq k).x + (qsE (ans k)).p.getD 0, (ans k).evT)
  else (proj (seq (k + 1))).x
def predVal (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ) (k : ℕ) : ℝ :=
  if (leaf k).label = .REJECT_SHRINK then (qsE (ans k)).pred.toR
  else (vOut cfg (seq k) (ans k)).ctx.pred.toR
```

NEW (`trialVal` gains `cfg`, for `qsV`; `confMap` passes it):

```lean
def trialVal (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ) (k : ℕ) :
    Pt σ :=
  if (leaf k).label = .REJECT_SHRINK then
    (xTrialB σ (ans k).zeroed (seq k).x ((qsV cfg (seq k) (ans k)).p.getD 0), (ans k).evT)
  else (proj (seq (k + 1))).x
def predVal (cfg : Cfg) (seq : ℕ → DState σ) (leaf : ℕ → Leaf) (ans : ℕ → Ans σ) (k : ℕ) : ℝ :=
  if (leaf k).label = .REJECT_SHRINK then (ans k).predT.toR
  else (vOut cfg (seq k) (ans k)).ctx.pred.toR
```

The `let` copies inside `extract_prefix` (P5:918-924) change the same way (proof text only).

`HonestRL` (P5Zero:121-122), OLD:

```lean
def HonestRL (cfg : Cfg) (_s : DState σ) (a : Ans σ) : Prop :=
  (qsE a).regionLimited = true → ∀ v, (qsE a).p = some v → min cfg.Δmin cfg.qpFeasTol ≤ ‖v‖
```

NEW:

```lean
def HonestRL (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  (qsV cfg s a).regionLimited = true → ∀ v, (qsV cfg s a).p = some v →
    min cfg.Δmin cfg.qpFeasTol ≤ ‖stepP σ (dispS cfg s a).x v‖
```

Why: the committed displacement is the projected step. For the walk from an in-box `x` the
projection never clamps a trust-region-pinned coordinate: it is pinned at the window bound, which
is strictly inside the variable box (`tr_problem.lower(i) > qp.lower(i)`,
`src/qp/walk/walk_engine.cpp:4237-4239`; rider 6: re-read at `d172481b1` and `af040ad00`, byte-identical to
`d9071da19` at the same lines, note closed), so `stepP` equals `v` there. SSN and IPQP stay [I],
pending P4-ZS-READ, which now reads the projected `row.step_norm` (S:11877). The new `HonestRL`
reads `dispS cfg s a`; where a run theorem applies `hon k` at the budget-lifted configuration
`{ cfg with maxIter := Mb k }` (D4 and its consumers), the transfer is definitional, since
`dispS` does not read `maxIter` (`regimeU_regime`'s note); a type-check item (§D.4).

```lean
/-- NEW, an INTERIM [Hyp] of the Part B landing only (NOT in the review; §B.4): at a plain
commit the main trial was not zeroed, and a projection that changed the step left it above the
zero-step tolerance. Part C discharges it from QP-17 and its restated `ZeroStep`
(`plainProj_of_qp17`, C.3) and removes it from every statement. -/
def PlainProj (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.zeroed = false ∧ ∀ v, (qsV cfg s a).p = some v → (qsV cfg s a).regionLimited = false →
    Chg σ (dispS cfg s a).x v →
      cfg.qpFeasTol * max 1 ‖stepP σ (dispS cfg s a).x v‖ < ‖stepP σ (dispS cfg s a).x v‖
```

`EngineExactBox`, `QpStepIn`, `boxTol`, `runTol` (SqpDriverBox:150, 261-307) keep their
definitions. `EngineExactBox` stays documented as NOT a code fact of the engines and is read by
no Part B theorem; `boxTol`/`runTol` are read only by the unchanged ε-statements (B.4).

### B.2 Contract rows (Part B)

| Row | Sheet | Change | Anchors at `af040ad00` | Class |
|---|---|---|---|---|
| BX-1 | `box.md` | unchanged; consumed by `stepP_inStep` (B.3, C.4; with `hne`) and the build; no longer by the commits | build anchors in AES, unchanged; no `S:` anchor of BX-1 is read by this note | [R] |
| BX-2 | `box.md` | no longer consumed by the box chain (the failure-step commit is a clamp); restated on the post-refusal answer in Part C | S:1314-1333, 11651, 11717-11718 | [R] |
| BX-3 | `box.md` | also the clamps of `project_step_onto_box` (over ℝ), the hand-back (S:8340) and the start points (S:4536-4539, 6168) | S:1400-1449, 8338-8340, 4536-4539, 6161-6169, 10475 | [R] |
| **BX-3′** (new) | `box.md` | `ClampExact`: the clamp is coordinatewise | S:4537, 6168, 8340, 10475 (`cwiseMax(lower).cwiseMin(upper)`); S:1417-1434 per coordinate | [R] |
| BX-4 | `box.md` | anchor only | S:10472-10498 | [R] |
| **BX-4′** (new) | `box.md` | `BoxConform.b2out`: B2 fires only when the post-prelude `x` is strictly outside the box | S:10472-10473; S:3125-3144 | [R] |
| BX-5 | `box.md` | restated on the main trial point `xTrialB` | S:12218-12252 (`x_reset := x_trial` S:12218, `reset_restoration_trial` S:12220, installed S:12252); SER:453-476 | [R] |
| **BX-6** (new; restated, rider 4) | `box.md` | every driver-formed trial point is `σ.clamp (x + v)`, or `x` itself on a zeroing: main and E3 (S:11874, 11883), SOC (S:12147-12148), failure step (S:11657-11658). **Every committed point lies in `[lb, ub]` EXACTLY in IEEE**, and so does every trial point formed from a finite `x` and a finite step (clamped coordinates are set to the bound, snapped ones too). Every step the projection receives is finite: the main and elastic answers pass the optimal-answer guard (S:11061; S:2269, 2287), the SOC answer passes it too before its status check (S:12066; the statement review read the SOC step as status-checked only), the failure step is `retryable`, hence sized and finite (S:1314-1333); a trial formed from non-finite input is never committed (the judge's finite guard rejects it) | S:1400-1449; 11061, 2269, 2287, 12066; 11657-11658, 11871-11885, 12147-12148 | [R] |
| **BX-7** (new) | `box.md` | the recorded `predT`, `predF1`, `predFl` are `predicted_decrease(qp, ·)` of the projected (or zeroed) step; the raw `QpOut.pred` is read on no decision path | S:11660-11661, 11766-11767, 11894-11895 | [R] |
| **BX-8** (new; review B3) | `box.md` | `AnsOk`'s last clause: on the optimal branch, when the routed answer has no step the recorded `predT` is not finite, `(qsV cfg s a).p = none → a.predT.fin = none`. A recording convention: `pred_df` at S:11894-11895 is computed only on a sized, finite step (verified: the block runs on the optimal branch, after the optimal-answer guard S:11061 for the main answer and S:2269, 2287 for the elastic one, which demote a missized or non-finite optimal answer to a failure), so the code never computes `predT` without a step. It replaces QP-14 (raw `pred`) as the premise of `accept_has_step` | S:11061, 2269, 2287, 11871-11895 | [R] |
| QP-3, EL-5, SOC-6 | own sheets | no longer consumed by the box invariant; kept as engine facts about the RAW answer, re-purposed: with BX-1 and `StepScale`, `‖v − stepP x v‖∞ ≤ εQP·S` (the projection moves a coordinate only back to its bound), feeding the L-rows' `pred` perturbation and P4-ZS-READ | consumers S:11871-11895, 11657-11661, 12147-12148 | [R]/[I] as before |
| SOC-5 | `soc-subproblem.md` | `x_soc := σ.clamp (x + p_soc)`; `ev_soc` there; `pred_df` the main step's (projected) | S:12143-12163 | [R] |
| RS-19 | `restoration-subsolve.md` | no longer needed for the parent box (RS-23 gives the exact box); the P3b discharge stays proved, unconsumed by the parent | S:8728-8775 (resume; install S:8741), the non-resume exit's install S:8813 | [R] |
| **RS-23** (new) | `restoration-subsolve.md` | the hand-back clamp | S:8333-8343 | [R] |
| EV rows (points) | `model-evaluation.md` | the F1 trial at `σ.clamp (x + v)` (S:11662), the main trial at `xTrialB` (S:11888), the SOC trial at `σ.clamp (x + p_soc)` (S:12152) | as listed | [R] |
| Rg-B2 | `LINUX-WORKLIST.md` (P4-RG-B2) | [I] → [C] on `hx` along every run from an in-box start (`rgB2_reach`, B.5; rider 5: the class now agrees with B.5), needs BX-4′ | S:10472-10498 | — |

### B.3 New elementary statements

```lean
theorem add_stepP (x v : Vec σ.n) : x + stepP σ x v = σ.clamp (x + v)
theorem stepP_of_not_chg {x v : Vec σ.n} (h : ¬ Chg σ x v) : stepP σ x v = v
theorem clamp_of_inBox (hce : ClampExact B) (hy : InBoxε B 0 y) : σ.clamp y = y
theorem xTrialB_inBox (hcl : ClampSpec B) (hx : InBoxε B 0 x) (z : Bool) (v : Vec σ.n) :
    InBoxε B 0 (xTrialB σ z x v)
/-- The projection keeps the step box at every tolerance, when the step box contains `0`: a
clamped coordinate moves from `v_i` to the box bound minus `x_i`, which lies between the step-box
bound on its side and `v_i` (BX-1 and `hne`). -/
theorem stepP_inStep (hce : ClampExact B) (hb : BuildBox B ctx x) (hδ : 0 ≤ δ)
    (hne : ∀ i, B.lo ctx i ≤ 0 ∧ 0 ≤ B.up ctx i)
    (hv : InStep B ctx δ v) : InStep B ctx δ (stepP σ x v)
/-- The projection's perturbation is the engine's crossing (QP-3 re-purposed). -/
theorem stepP_perturb (hce : ClampExact B) (hb : BuildBox B ctx x) (hε : 0 ≤ ε) (h1 : 1 ≤ S)
    (hs : ScaleLe B ctx m S) (hv : InStepRel B ctx ε m v) : ‖v - stepP σ x v‖ ≤ ε * S
/-- Every continuing commit installs one of four points (a transcription lemma; the only fact
about the commit arm the Part B proofs read): the main or E3 trial (A1, A2, A4, A5), the SOC
point (A3), the slack reset (A6), the failure step (F1). -/
theorem commitPoint_shape (h : MajorAns cfg O c s (.cont s') a) (hc : c.commits = true) :
    (∃ v, (qsV cfg s a).p = some v ∧ s'.x = xTrialB σ a.zeroed (dispS cfg s a).x v) ∨
      (∃ v, a.socA.p = some v ∧ s'.x = σ.clamp ((dispS cfg s a).x + v)) ∨
      s'.x = a.srX ∨
      (∃ v, a.qs.p = some v ∧ s'.x = σ.clamp ((dispS cfg s a).x + v))
```

| Statement | Class |
|---|---|
| `add_stepP`, `stepP_of_not_chg`, `clamp_of_inBox`, `xTrialB_inBox` | PROVED-later |
| `stepP_inStep`, `stepP_perturb` | PROVED-later (ℝ/EReal arithmetic, reads BX-1, BX-3′) |
| `commitPoint_shape` | PROVED-later (transcription) |

**`stepP_inStep` (review B1).** (At the Part B landing, 2026-12-18, `hδ : 0 ≤ δ` is **dropped as
unused**: for `δ < 0` the hypotheses force `stepP σ x v = v`, since `v` lies strictly inside the step
box, BX-1 keeps `x + v` strictly inside the box and nothing is clamped; Appendix E.B.) As drafted
(without `hne`) it is FALSE at `δ > 0`. The statement
review's counterexample: one coordinate, `lb = −10`, `ub = 0`, `x = 0`, step box `lo = 1.5δ`,
`up = 0` (the model admits an empty step box; BX-1 holds since `lb ≤ x + lo` and `x + up ≤ ub`);
`v = 0.75δ` lies in `[lo − δ, up + δ]`, `x + v > ub`, so the clamp gives `stepP = 0 < lo − δ =
0.5δ`. **Choice: `hne` is added; the `δ = 0`-only form is not taken.** Reasons: (i) the theorem's
non-vacuous use is at `δ = feasTol`, the tolerance at which the failure-step gate admits a step
off its step box (BX-2), which is exactly the B5 witness (its `v` is outside the step box by
`feasTol/2`); at `δ = 0` the hypothesis `hv` puts `v` in the exact step box, where BX-1 already
keeps `x + v` in the box and the clamp does nothing (`stepP = v`), so a `δ = 0`-only form says
nothing new. (ii) `hne` holds wherever the theorem is used: when `x` is in the box, BX-1 with the
code's step box gives `lo ≤ 0 ≤ up` (the review's reading of the build), and every run from an
in-box start keeps `x` in the box (`box_reach_exact`). (iii) Part C's use (`refused_retryable`,
C.4) is at `δ = 0` and satisfies `hne` the same way. The weaker `lo ≤ up` suffices for the proof;
`hne` is kept in the review's form because it is what the build gives and what a reader checks.
Proof sketch: per coordinate, unclamped `stepP_i = v_i`; clamped above, `stepP_i = ub − x_i` with
`up ≤ ub − x_i < v_i ≤ up + δ` (BX-1, `hv`) and `ub − x_i ≥ up ≥ 0 ≥ lo > lo − δ` (`hne`); below,
symmetric.

### B.4 The box chain

**Changed (NOT in the review): the internal helpers `xT_inBox` and `accept_inBox_of`**
(SqpDriverBox:744-771, 1022-1038). The sheet listed them as "proofs change"; their statements are
FALSE at `af040ad00`, for the same reason as `accept_inBox`'s "from any pre-state": a zeroing
commits `(dispS cfg s a).x` itself, and `Ans.zeroed` is a free bit in Part B. OLD:

```lean
theorem xT_inBox {η ε : ℝ} (hq : QpStepIn B η O) (h15 : QP_15 O) (hε : 0 ≤ ε) (hηε : η ≤ ε)
    (hok : AnsOk cfg O s a) (hbc : BoxConform B cfg s a)
    (hP : Popt cfg s a) {xC : Vec σ.n} (hx : (vOut cfg s a).xT = some xC) : InBoxε B ε xC
theorem accept_inBox_of {η : ℝ} {k : AcceptKind} {s s' : DState σ} (hq : QpStepIn B η O)
    (h15 : QP_15 O) (hη : 0 ≤ η)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B η s'.x
```

NEW:

```lean
theorem xT_inBox {ε : ℝ} (hε : 0 ≤ ε) (hcl : ClampSpec B) (h15 : QP_15 O)
    (hok : AnsOk cfg O s a) (hbc : BoxConform B cfg s a) (hD : InBoxε B ε (dispS cfg s a).x)
    (hP : Popt cfg s a) {xC : Vec σ.n} (hx : (vOut cfg s a).xT = some xC) : InBoxε B ε xC
theorem accept_inBox_of {ε : ℝ} {k : AcceptKind} {s s' : DState σ} (hε : 0 ≤ ε)
    (hcl : ClampSpec B) (h15 : QP_15 O) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B ε s'.x
```

`xT_inBox`: the slack reset by BX-5 on `xTrialB` (a clamp, or `hD`), the SOC point a clamp, the
main point `xTrialB` (a clamp, or `hD`); QP-15 and `hok` give the routed step `v` that BX-5 reads.
The engine rows (`QpStepIn`, `η`) leave it. `accept_inBox_of` gets `hD` from `hs` through the
prelude and the build (`prelude_box`, `build_inv`, which read `hcl` and BX-4). `runMajor_box`
keeps its statement (its `hq`, `hηε` stay, unused after the re-pin; **dropped as unused
(2026-12-18)** at the Part B landing instead, and `runMajor_box` is derived from the approved helper
`runMajor_boxInv`; Appendix E.B) and passes `hD := hD.1`; its
`.f1` case uses the clamp (`ClampSpec` and `inBoxε_mono hε`) in place of `f1_inBoxTol`, which
stays true of `x + v` and is no longer consumed.
**Changed: `accept_inBox`** (SqpDriverBox:1053-1055). OLD:

```lean
theorem accept_inBox {εQP S : ℝ} {k : AcceptKind} {s s' : DState σ} (hq : QpBox B εQP S O)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B (εQP * S) s'.x
```

NEW:

```lean
theorem accept_inBox {ε : ℝ} {k : AcceptKind} {s s' : DState σ} (hε : 0 ≤ ε)
    (hcl : ClampSpec B) (h15 : QP_15 O) (hs : BoxInv B ε s)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B ε s'.x
```

Why: the commit point is a clamp, the SOC clamp, the slack reset (BX-5 on the clamped base point)
or, on a zeroing, `x` itself. The old form's "no pre-state hypothesis" is FALSE at `af040ad00`:
the zeroing commits the pre-state's `x` (reached through the prelude and B2, which `BoxInv` and
BX-4 cover). The engine rows leave the statement.

**Changed: `accept_inBox_exact`** (SqpDriverBox:1060-1062). OLD:

```lean
theorem accept_inBox_exact {k : AcceptKind} {s s' : DState σ} (he : EngineExactBox B O)
    (h15 : QP_15 O) (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B 0 s'.x
```

NEW:

```lean
theorem accept_inBox_exact {k : AcceptKind} {s s' : DState σ} (hcl : ClampSpec B)
    (h15 : QP_15 O) (hs : BoxInv B 0 s)
    (hb : MajorBox B cfg O (.accept k .commit) s (.cont s')) : InBoxε B 0 s'.x
```

Why: `EngineExactBox` (a named NON-fact) is no longer needed. `hs` is needed for the zeroing
case only, and is NOT derivable at major 0 from a start left off the box under
`project_start_point = false` (gap B-G4).

**Changed (renamed): `failureStep_inBoxTol` → `failureStep_inBox_exact`** (SqpDriverBox:1069-1071).
OLD:

```lean
theorem failureStep_inBoxTol {v : Verdict} {s s' : DState σ}
    (hb : MajorBox B cfg O (.failureStep v .commit) s (.cont s')) :
    InBoxε B cfg.feasTol s'.x
```

NEW:

```lean
theorem failureStep_inBox_exact {v : Verdict} {s s' : DState σ} (hcl : ClampSpec B)
    (hb : MajorBox B cfg O (.failureStep v .commit) s (.cont s')) : InBoxε B 0 s'.x
```

Why: the failure-step commit is `σ.clamp (x + v)` (F12, S:11657-11658), from any pre-state.

**Changed: `box_reach_exact`** (SqpDriverBox:1222-1225). OLD:

```lean
theorem box_reach_exact {ε : ℝ} {s₀ s : DState σ} (hε : 0 ≤ ε) (hεt : boxTol cfg ≤ ε)
    (hcl : ClampSpec B) (he : EngineExactBox B O) (h15 : QP_15 O) (hr : RS_19 B ε O)
    (h0 : Init cfg s₀) (hx : InBoxε B ε s₀.x) (hreach : ReachBox B cfg O s₀ s) : BoxInv B ε s
```

NEW:

```lean
/-- **The exact box along every run from an in-box start** (CONDITIONAL SCHEMA on `hx`). Every
`x`-writer is in the box exactly: the commits (`commitPoint_shape` with BX-3, BX-5, BX-6), the
resume and the kept exit (RS-23), B2 (a clamp, BX-4), the rollback and the watchdog revert
(earlier iterates, `BoxInv`'s snapshots). `hx` holds under `project_start_point` (the default,
SOPT:883) for cold and warm starts (F27). Gaps B-G1, B-G2, B-G3. -/
theorem box_reach_exact {s₀ s : DState σ} (hcl : ClampSpec B) (h15 : QP_15 O) (hr : RS_23 B O)
    (h0 : Init cfg s₀) (hx : InBoxε B 0 s₀.x) (hreach : ReachBox B cfg O s₀ s) : BoxInv B 0 s
```

**New: the exact resume and the measure identity along runs.**

```lean
theorem resume_inBox_exact {c : Leaf} {s s' : DState σ} (hr : RS_23 B O)
    (hb : MajorBox B cfg O c s (.cont s')) (hres : c.resumes = true) : InBoxε B 0 s'.x
/-- SF-5 exactly along runs: `hFull = h` at every reachable state of a finite box. -/
theorem h_eq_full_reach {s₀ s : DState σ} (hcl : ClampSpec B) (h15 : QP_15 O) (hr : RS_23 B O)
    (h0 : Init cfg s₀) (hx : InBoxε B 0 s₀.x) (hreach : ReachBox B cfg O s₀ s)
    (l u : Fin σ.n → ℝ) (hl : ∀ j, B.lb j = (l j : EReal)) (hu : ∀ j, B.ub j = (u j : EReal)) :
    ∑ j, boxViol1 (l j) (u j) (s.x j) = 0
```

**Unchanged in text, still true, proofs re-routed** (the commits are clamps, so the engine rows
are no longer what carries the box; they stay as hypotheses so that the statements read as
reviewed; at the Part B landing `hεq : εQP * S ≤ ε`, unused once `runMajor_box` dropped its engine
rows, is **dropped as unused (2026-12-18)** from `resume_inBox`, `box_step`, `box_term`,
`box_reach`, `box_run_prefix`, `hFull_le_reach`, `sub_box_reach` and `returned_inBox`, Appendix
E.B; the rest of their text is kept): `resume_inBox`, `rollback_inBox`, `box_step`, `box_term`, `box_reach`,
`box_reach_boxTol`, `box_run_prefix`, `hFull_le_reach` (SqpDriverBox), and in P3b `sub_box_reach`,
`returned_inBox`, `subChain_inBox`, `rs19_of_subRefines`, `box_reach_depth1`,
`box_reach_depth1_head` (SqpDriverDepth1). The internal helpers `runMajor_box`, `box_step_of`,
`box_reach_of` change their proofs; `xT_inBox` and `accept_inBox_of` change their statements
(above); `qsE_step` is unchanged and no longer consumed by them. `box_reach_boxTol` and
`hFull_le_reach` are superseded by `box_reach_exact` and `h_eq_full_reach` and are relabelled so.

**The pipeline's trial point in the transcription lemmas (NOT in the review).** Four lemmas state
the old `xT` verbatim and are restated with it. `SqpDriverModel.pipe_xT` (Model:282-285, an `rfl`
lemma), OLD:

```lean
theorem pipe_xT {s₁ sO : DState σ} : (verdictPipe cfg s₁ sO a).xT =
    if srAdmP cfg s₁ sO a then some a.srX
    else if socAppP cfg s₁ sO a then a.socA.p.map (fun v => sO.x + v)
    else (qsE a).p.map (fun v => sO.x + v) := rfl
```

NEW:

```lean
theorem pipe_xT {s₁ sO : DState σ} : (verdictPipe cfg s₁ sO a).xT =
    if srAdmP cfg s₁ sO a then some a.srX
    else if socAppP cfg s₁ sO a then a.socA.p.map (fun v => σ.clamp (sO.x + v))
    else (qsE a).p.map (xTrialB σ a.zeroed sO.x) := rfl
```

`SqpDriverModel.vOut_plain` (Model:290-299), `SqpDriverDepth1Model.vOut_plainS` (Depth1Model:71-78)
and `SqpDriverP2Model.vOut_zero` (P2Model:197-201) each carry the conjunct, OLD:

```lean
      (vOut cfg s a).xT = (qsE a).p.map (fun v => (optS cfg s a).x + v)
```

NEW (the rest of each statement unchanged):

```lean
      (vOut cfg s a).xT = (qsE a).p.map (xTrialB σ a.zeroed (optS cfg s a).x)
```

On the witnesses' `cmSig`/`d2Sig` (`clamp = id`) with `zeroed := false`, `xTrialB σ false x v`
is `x + v` by `rfl`; on `bxSig` and `wSig` the run's steps lie in their step boxes, so it is `x + v`
by `clamp_of_inBox`. Every consumer (§E) is proof-only.

**Review B3: the lemmas that read the raw `pred` of the routed answer, restated on `predT`.**
`SqpDriverCases` (Cases:49-90), OLD:

```lean
theorem v1_accepts_step {s₁ sO : DState σ} (hq : (qsE a).p = none → (qsE a).pred.fin = none)
    (h : accepts (v1 cfg s₁ sO a) = true) : (qsE a).p.isSome = true
theorem verdictPipe_xT {s₁ sO : DState σ} (hq : (qsE a).p = none → (qsE a).pred.fin = none)
    (hv : accepts (verdictPipe cfg s₁ sO a).v = true) :
    (verdictPipe cfg s₁ sO a).xT.isSome = true
theorem qsE_pred_none (hq : QP_14 O) (hok : AnsOk cfg O s a) (hP : Popt0 cfg s a) :
    (qsE a).p = none → (qsE a).pred.fin = none
```

NEW:

```lean
theorem v1_accepts_step {s₁ sO : DState σ} (hq : (qsE a).p = none → a.predT.fin = none)
    (h : accepts (v1 cfg s₁ sO a) = true) : (qsE a).p.isSome = true
theorem verdictPipe_xT {s₁ sO : DState σ} (hq : (qsE a).p = none → a.predT.fin = none)
    (hv : accepts (verdictPipe cfg s₁ sO a).v = true) :
    (verdictPipe cfg s₁ sO a).xT.isSome = true
theorem qsE_pred_none (hok : AnsOk cfg O s a) (hP : Popt0 cfg s a) :
    (qsV cfg s a).p = none → a.predT.fin = none
```

`v1_accepts_step` and `verdictPipe_xT` are generic in the pipeline's two states, so they read
`qsE a` (= `qsV cfg s a` in Part B; `verdictPipe` keeps its signature, B.1). `qsE_pred_none` is
BX-8 read off `AnsOk` and drops `hq : QP_14 O`. `accept_has_step` (Cases:109-111): its
`hq : QP_14 O` becomes unused (QP-14 is then read by no theorem, Part C's QP-14 row). This note
first renamed it `_hq` so that no consumer's statement changed; **dropped as unused (2026-12-18)**
instead, at the Part B landing, and with it `hq : QP_14 O` from every statement that threaded it
(`runMajor_sound`, `MajorAns.major`, `MajorBox.major`, `MajorEqb.major` and their consumers; the
full list, with the mechanical binder-only check, is Appendix E.B).

`SqpDriverP5.p5_reject` (P5:418-430), OLD (conclusion):

```lean
    (∃ v, (qsE a).p = some v) ∧
    ¬ ((measV a.evT).θ ≤ s.funnel.τ ∧
      ((P.δ * (measV s.ev).θ ^ 2 ≤ (qsE a).pred.toR ∧
          (measV a.evT).φ ≤ (measV s.ev).φ + cfg.K.σA * -(qsE a).pred.toR) ∨
        (¬ P.δ * (measV s.ev).θ ^ 2 ≤ (qsE a).pred.toR ∧
          (measV a.evT).θ ≤ P.β * s.funnel.τ))) ∧
    proj s' = proj s ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧ ¬ shrinkHitsFloor cfg.Δmin s.Δ
```

NEW (hypotheses unchanged):

```lean
    (∃ v, (qsV cfg s a).p = some v) ∧
    ¬ ((measV a.evT).θ ≤ s.funnel.τ ∧
      ((P.δ * (measV s.ev).θ ^ 2 ≤ a.predT.toR ∧
          (measV a.evT).φ ≤ (measV s.ev).φ + cfg.K.σA * -a.predT.toR) ∨
        (¬ P.δ * (measV s.ev).θ ^ 2 ≤ a.predT.toR ∧
          (measV a.evT).θ ≤ P.β * s.funnel.τ))) ∧
    proj s' = proj s ∧ s'.Δ = shrunk cfg.Δmax s.Δ ∧ ¬ shrinkHitsFloor cfg.Δmin s.Δ
```

Why: the judge reads `mainCtx`'s `pred`, which is `predT`; the OLD conclusion on the raw `pred` is
not derivable (false for an adversarial raw value). `prefix_core`'s hypothesis `hrej`
(P5Inf:185-193) changes in exactly the same places (`qsE (ans k)` → `qsV cfg (seq k) (ans k)` in the
step conjunct, `(qsE (ans k)).pred.toR` → `(ans k).predT.toR` three times); so do the internal
`hrej` of `extract_prefix` (P5:813-828) and of `extract_hvenCritRun` (P5Inf:620-631), proof text
only.

**Review B4: the zero-step lemmas restated IN Part B** (otherwise they are false between the B and
C landings). `SqpDriverP5Zero.vOut_zeroStep` (P5Zero:144-147), conjunct OLD
`(vOut cfg s a).xT = (qsE a).p.map (fun v => (optS cfg s a).x + v)`, NEW
`(vOut cfg s a).xT = (qsE a).p.map (xTrialB σ a.zeroed (optS cfg s a).x)`; its hypothesis
`hZ : ZeroStep cfg (qsE a)` is the pin's `ZeroStep`, unchanged in Part B.
`SqpDriverP5Zero.plain_commit_step` (P5Zero:238-240), OLD:

```lean
theorem plain_commit_step {k : AcceptKind} {s' : DState σ}
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h) :
    ∃ v, (qsE a).p = some v ∧ s'.x = (optS cfg s a).x + v ∧ ¬ ZeroStep cfg (qsE a)
```

NEW:

```lean
theorem plain_commit_step {k : AcceptKind} {s' : DState σ}
    (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h) :
    ∃ v, (qsV cfg s a).p = some v ∧ s'.x = xTrialB σ a.zeroed (optS cfg s a).x v ∧
      ¬ ZeroStep cfg (qsE a)
```

`SqpDriverP5Zero.zero_step_leaf` (D1, P5Zero:176-183; **NOT in the review** as a Part B item: its
third disjunct states the commit point `s'.x = (optS cfg s a).x + v`, false once Part B changes
`xT`). INTERIM Part B form: the third disjunct's commit conjunct becomes
`s'.x = xTrialB σ a.zeroed (optS cfg s a).x v`, everything else as at the pin. Part C then restates
it as in C.3 (`zeroPt`, with QP-17).

**D3 and its consumers in the Part B tree (NOT in the review).** With `xT = xTrialB`, a plain
commit with `zeroed = true` moves by `0`, and one whose projection shrank a raw step above the
tolerance to a step at or below it moves by less than `min(Δmin, qpFeasTol)`; the pin's `ZeroStep`
(raw) excludes neither. So `plain_commit_step_floor_core` and `plain_commit_step_floor`
(P5Zero:280-315) are FALSE in the Part B tree as stated (at `0 < min(Δmin, qpFeasTol)`), and
everything that applies them loses its proof.
Each gains the interim [Hyp] `PlainProj` (B.1), at the major or on the tail's plain commits:

| Statement (P5Zero) | Added hypothesis (Part B) | Part C replaces it by |
|---|---|---|
| `plain_commit_step_floor_core`, `plain_commit_step_floor` (D3) | `(hpp : PlainProj cfg s a)` | `(h17 : QP_17 cfg s a)` (the statement review's quarantine note) |
| `plain_commit_move` | `(hpp : PlainProj cfg s a)` | `(h17 : QP_17 cfg s a)` |
| `sr2_zero_dichotomy` (D4) | `(hpp : ∀ k, K₀ ≤ k → (leaf k = .accept .f .commit ∨ leaf k = .accept .h .commit) → PlainProj cfg (seq k) (ans k))` | `(h17 : ∀ k, K₀ ≤ k → QP_17 cfg (seq k) (ans k))` (the review's "QP-17 along the run") |
| `zero_dichotomy_not_converge`, `regime5_not_converge` | as D4 | as D4 |

The proof of D3 in Part B: `plain_commit_step` gives `s'.x = xTrialB σ a.zeroed x v`;
`hpp.1` makes it `σ.clamp (x + v)`, so `s'.x − x = stepP σ x v` (`add_stepP`). Region-limited:
`HonestRL` (restated on `stepP`). Not region-limited: if `¬ Chg`, `stepP = v` and the failed raw
`ZeroStep` gives the bound as at the pin; if `Chg`, `hpp.2` gives it. `PlainProj` is satisfiable
on every existing witness (`zeroed := false`, no step changed by its projection) and on the B5
witness vacuously (no plain commit). **Rider R2 (2026-12-18):** in the Part B tree the docstrings
of `plain_commit_step_floor_core`, `plain_commit_step_floor` and `plain_commit_move` say they carry
the interim [Hyp] `PlainProj` (undischarged until Part C); D.4 counts them separately (conditional
for the interim).

| Statement | New/changed | Class |
|---|---|---|
| `accept_inBox` | changed | PROVED-later (reads BX-3, BX-4, BX-5, BX-6, QP-15, all [R]) |
| `accept_inBox_exact` | changed | PROVED-later (as above) |
| `xT_inBox`, `accept_inBox_of` | changed (NOT in the review) | PROVED-later (as above) |
| `failureStep_inBox_exact` | changed (renamed) | PROVED-later (BX-3) |
| `box_reach_exact` | changed | [C] on `hx` |
| `resume_inBox_exact` | new | PROVED-later (RS-23 [R]) |
| `h_eq_full_reach` | new | [C] on `hx` |
| the ε-statements listed | unchanged text | as before (PROVED 2026-12-17; proofs to be re-run) |
| `pipe_xT`, `vOut_plain`, `vOut_plainS`, `vOut_zero` | changed (NOT in the review) | PROVED-later (transcription) |
| `v1_accepts_step`, `verdictPipe_xT`, `qsE_pred_none` | changed (B3) | PROVED-later (`qsE_pred_none` reads BX-8 [R]) |
| `p5_reject`, `prefix_core` | changed (B3) | PROVED-later (MODEL statements, as before) |
| `vOut_zeroStep`, `plain_commit_step` | changed in Part B (B4) | PROVED-later (transcription) |
| `zero_step_leaf` | interim Part B form (NOT in the review) | PROVED-later (transcription); Part C restates |
| `plain_commit_step_floor_core`, `plain_commit_step_floor`, `plain_commit_move` | gain `PlainProj` (NOT in the review) | as before, plus the interim [Hyp] `PlainProj` |
| `sr2_zero_dichotomy`, `zero_dichotomy_not_converge`, `regime5_not_converge` | gain `PlainProj` on the tail (NOT in the review) | [C], as before, plus `PlainProj` |
| `major_failureStep_iff`, `major_floorExitRouted_iff`, `major_feasibleFailureExit_iff`, `major_routedRestoration_iff` | changed (NOT in the review) | PROVED-later (transcription) |

### B.5 Rg-B2

```lean
/-- B2 never fires from an in-box state (BX-4′). -/
theorem b2_none_of_boxInv (hbc : BoxConform B cfg s a) (hs : BoxInv B 0 s) : a.b2 = none
/-- **Rg-B2 along every run from an in-box start** (was [I], pending P4-RG-B2). -/
theorem rgB2_reach {s₀ s : DState σ} (hcl : ClampSpec B) (h15 : QP_15 O) (hr : RS_23 B O)
    (h0 : Init cfg s₀) (hx : InBoxε B 0 s₀.x) (hreach : ReachBox B cfg O s₀ s) :
    ∀ a, BoxConform B cfg s a → a.b2 = none
```

Rider 5 (fix round): the draft's `(hb : MajorBox B cfg O c s r)` was unused (the conclusion
quantifies over every box-conforming answer at `s`) and is dropped; Rg-B2 is [C] on `hx` in both
B.2 and here.

`b2_none_of_boxInv`: the prelude's `x` is `s.x` or the watchdog's `w.bx`, both in the box under
`BoxInv B 0 s`. In IEEE the claim is exact: B2's `outside_box_by_rounding` needs a coordinate
strictly outside (F28), and every iterate is exactly inside (BX-6).

| Statement | Class |
|---|---|
| `b2_none_of_boxInv` | PROVED-later (BX-4′ [R]) |
| `rgB2_reach` | [C] on `hx` |

Consequence: `RegimeU`'s B2 clause and `Regime`'s `boxProject` clause hold along every run from an
in-box start, so P4's Rg-B2 hypothesis is discharged there. B2 can fire only from a start left
off the box (under `project_start_point = false`); this note does not show at which majors it can
then fire (rider 5: the draft's "major 0 only" is not established for an off-box start).

### B.6 Retired and relabelled (Part B)

- **`exact_box_refuted_at_F1`** (SqpDriverBoxModel:458-462). Its conclusion `¬ InBoxε B 0 s'.x` is
  FALSE of the re-pinned model for every `ClampSpec` signature: the failure-step commit is a
  clamp. It is RESTATED as a refutation of the 0.2.1 rule, outside the driver model, and labelled
  **historical: refutes the v0.2.1 failure-step rule (pin `907091f84`); the rule changed at
  `ea6f078b3`**. Class RULE-LEVEL (PROCESS rule 4). OLD:

  ```lean
  theorem exact_box_refuted_at_F1 :
      ∃ (σ : Sig) (B : BoxSig σ) (cfg : Cfg) (O : Oracles σ) (v : Verdict) (s s' : DState σ),
        0 ≤ cfg.feasTol ∧ ClampSpec B ∧ (EngineExactBox B O ∧ QP_15 O) ∧ RS_19 B 0 O ∧
        BoxInv B 0 s ∧ MajorBox B cfg O (.failureStep v .commit) s (.cont s') ∧
        ¬ InBoxε B 0 s'.x
  ```

  NEW (the rule's content: an in-box `x`, a step admitted by `retryable`'s `feasTol` box, and the
  0.2.1 commit point `x + v`):

  ```lean
  theorem exact_box_refuted_at_F1_v021 :
      ∃ (σ : Sig) (B : BoxSig σ) (feasTol : ℝ) (ctx : σ.QpCtx) (x v : Vec σ.n),
        0 ≤ feasTol ∧ ClampSpec B ∧ BuildBox B ctx x ∧ InBoxε B 0 x ∧
        InStep B ctx feasTol v ∧ ¬ InBoxε B 0 (x + v)
  ```

  Witness: the same numbers (`bxSig`, `x = 1`, `v = feasTol/2`). PROVED-later.
- **`EngineExactBox`**: kept, documented as a NON-fact of the engines (`d9071da19` forbids only
  growth of a free variable's violation; the ratio-test crossings remain); read by no theorem
  after the re-pin except the unchanged `qpBox_of_exact`.
- **`boxTol`, `runTol`**: kept, relabelled "the 0.2.1 tolerances": at `af040ad00` the exact box
  holds, and they are upper bounds read only by the unchanged ε-statements.
- **`failureStep_inBoxTol`**: renamed (B.4).
- **`f1_inBoxTol_witness`**: renamed `f1_inBox_exact_witness` (2026-12-18, Part B proof review
  rider R5; statement unchanged, B.7), audit entry moved under PROCESS rule 10.
- **The P3 "box FINDING"** (notes `sqp-driver-p3p5-statements.md` §1.12) stays true of the
  engines and is now irrelevant to the commits.

### B.7 Witnesses (rules 5, 6) for Part B

- **`SqpDriverBoxModel` (`bxSig`, box `[0, 1]`).** The P2 run in the box: every QP step lies
  inside its step box, so `Chg` is false at every trial and `stepP = v`: the commits, widths and
  readings are UNCHANGED. New fields: `zeroed := false`, `predT/predF1/predFl :=` the recorded
  `pred` of the same answer. `RS_23` holds on the run's `Sub` answers (`xr ∈ [0, 1]`). `ClampExact`
  holds (the clamp is `min (max · 0) 1`). Applied: `accept_inBox_exact`, `box_reach_exact`,
  `h_eq_full_reach`, `resume_inBox_exact`, `b2_none_of_boxInv`, `rgB2_reach`.
- **W-B1, the F1 projection witness: a partially clamped step from an interior point (review
  B5).** The draft planned the old F1 major (`x = 1`, `v = feasTol/2`) as the projection witness.
  That contradicts BX-7 and the code: the projected step is `0`, `pred(0) = 0`, the trial is `x`,
  `h_trial = h_old`, so the F1 gate (`pred > 0`, or `h_old > feasTol` and
  `h_trial ≤ 0.5·h_old`; S:11666-11667, the factor `kFailureStepViolationFactor` at
  `trust_region.h:66`) fails and the code never commits it; it would type-check only with
  `predF1 :=` the raw `1/2000`, which BX-7 forbids. Its numbers are kept ONLY for
  `exact_box_refuted_at_F1_v021` (B.6). The new witness, on `bxSig` (box `[0, 1]`) with the F1
  problem `f(x) = −x`, `c(x) = 2 − x`, `h = |2 − x|` (`f1Eval`), `cfgF` (`feasTol = 1/1000`,
  `qpFailureStep` on) and `t = ½`:
  - the state `x = 1 − t = ½` (`f = −½`, `h_old = 3/2`), fresh (`started = false`, so the prelude
    seeds `τ = max(τbar, κbar·h₀) = max(100, 15/8) = 100`);
  - the failed answer: `iterLimit`, walk-owned, step `v = t + feasTol/2 = 1001/2000`, the recorded
    `inBoxTol = true` (the step box at `x = ½` is `[−½, ½]`, and `v` exceeds it by
    `1/2000 ≤ feasTol`, so `retryable` admits it, BX-2), raw `‖v‖ = 1001/2000 > 0` (`F1pre`);
  - the projection: `x + v = 2001/2000 > 1`, so `Chg` holds and the trial is `σ.clamp (x + v) = 1`;
    `stepP σ x v = ½ = t > 0`;
  - `predF1 := rv (1/2)`, `−g·p′` with `g = −1` (BX-7: the predicted decrease of the PROJECTED
    step; the raw answer's recorded `pred` is `1001/2000` and is read nowhere);
  - the gate: `predF1 = ½ > 0` (F1gate's first disjunct; `h_trial = 1 ≤ 0.5·3/2` fails, so the
    second would not hold);
  - the judge (`f1Ctx`, `cmK`: `δ = 999/1000`, `β = 99/100`, `κ = ½`): finite; Eq. (8)
    `h = 1 ≤ 100`; switching `δ·h_old² = 999/1000·9/4 > ½`, so not f-type; h-type `1 ≤ 99`:
    `ACCEPT_H`, `τ⁺ = ½·1 + ½·100 = 101/2`;
  - the commit: `FAILURE_STEP/ACCEPT_H·COMMIT` at `σ.clamp (½ + 1001/2000) = 1`, in `[0, 1]`
    EXACTLY, with `evF1 = evC = f1Eval 1`.

  Applied: `failureStep_inBox_exact`, `stepP_inStep` at `δ = feasTol` (non-vacuous: `v` is off
  its step box, `Chg` holds; `hne` holds, `−½ ≤ 0 ≤ ½`), `add_stepP`, `commitPoint_shape` (its
  fourth disjunct); added 2026-12-18 (Part B proof review, rider R7), `stepP_perturb` at
  `ε = feasTol`, `S = 1` (`f1_stepP_perturb`: the projection moves the off-box step by
  `1/2000 ≤ feasTol`) and `xTrialB_inBox` on its clamp branch (`f1_xTrialB_inBox`). The witness
  lemmas `f1S0`, `f1Qs`, `f1A`, `f1S1`, `f1_prelude`, `f1_disp`, `f1_judge`, `f1_pfail`, `f1_g`,
  `f1_ansOk`, `f1_major`, `f1_inBoxTol_witness` (restated as the non-vacuity of
  `failureStep_inBox_exact`; renamed `f1_inBox_exact_witness` 2026-12-18) are rebuilt on these
  numbers (§E). Non-degenerate in
  its projection reading and its gate; DEGENERATE in its QP reading (the `iterLimit` answer with
  that step is admitted by the relation, not produced by an engine).
- **`SqpDriverDepth1Model` (`wSig`, `[0, 1] × [0, +∞)`).** The sub-major's step lies inside the
  box: unchanged readings; `ClampExact` holds.
- **`SqpDriverModel`, `SqpDriverP2Model`, `SqpDriverSr2Model`, `SqpDriverZeroTolWitness`,
  `SqpDriverP5Witness2D(Apply)`** (`cmSig`, `d2Sig`: `clamp := id`, no box). Every `Ans` literal
  gains the four Part B fields (`zeroed := false`, the preds copied); `stepP = v` by
  `stepP_of_not_chg` (`id` never changes the trial). No box theorem is applied to them.
- **New hypotheses, satisfiable:** `ClampExact` ([R], `bxSig`, `wSig`), `RS_23` ([R], the P2
  run), `hx` exact ([R] under `project_start_point`, F27; the witnesses start in the box), BX-4′
  ([R]).
- **New hypotheses of the fix round, satisfiable:** BX-8 (every witness answer on the optimal
  branch has a step, so the clause holds vacuously there; the B5 witness is a failure answer);
  `hne` (B5 witness, above); `PlainProj` (every existing witness: `zeroed := false`, and no
  optimal step is changed by its projection).
- **Unexercised (rule 5):** `PlainProj`'s `Chg` branch (a plain commit whose step the projection
  changed; no witness has one; added 2026-12-18, rider R2); a B2 move (no witness starts off the
  box; BX-4′ is read vacuously); a zeroing (`zeroed = true`, exercised in Part C); BX-8 with a stepless routed answer on the
  optimal branch (the code never produces one); an SOC commit with a clamped SOC step; the slack
  reset (BX-5); a box with an infinite bound; the caller step limit (a step box tighter than
  `box − x`); `hessian_mode = kLbfgsDamped`, `qp_mode = kSsn/kIpqp` (the witnesses are
  mode-agnostic); a start left off the box under `project_start_point = false`.

---

## C. Part C: the refusal, the probe, the zero step

**Every statement of Part C is expected to change within v0.2.2** (C1, C2, C3, §0.3). The refusal
and failure-step statements are drafted against `af040ad00` as it stands.

### C.1 Definitions

```lean
/-- The no-motion test `‖w‖ ≤ qpFeasTol · max 1 ‖w‖` (`qp_no_motion_tol`, QPH:286-288; FP-7). -/
def Zt (cfg : Cfg) (w : Vec n) : Prop := ‖w‖ ≤ cfg.qpFeasTol * max 1 ‖w‖

/-- `projection_zeroes_step` (S:7256-7272). `regionLimited` is QP-10's flag; the code reads
`region_limited_after_pins`, the same predicate on the same answer (QP-10b). -/
def ProjZero (cfg : Cfg) (x : Vec σ.n) (q : QpOut σ) : Prop :=
  q.regionLimited = false ∧ ∃ v, q.p = some v ∧ ¬ Zt cfg v ∧ Chg σ x v ∧ Zt cfg (stepP σ x v)
```

**Changed: `ZeroStep`** (L:1212-1213). OLD:

```lean
def ZeroStep (cfg : Cfg) (q : QpOut σ) : Prop :=
  q.regionLimited = false ∧ ∃ v, q.p = some v ∧ ‖v‖ ≤ cfg.qpFeasTol * max 1 ‖v‖
```

NEW:

```lean
/-- The zero-step test at af040ad00 (S:11918-11920): it reads the post-block `step_norm`, which
is `‖p'‖`, or `0` after a zeroing; both give the same truth value (`Zt 0` holds). -/
def ZeroStep (cfg : Cfg) (x : Vec σ.n) (q : QpOut σ) : Prop :=
  q.regionLimited = false ∧ ∃ v, q.p = some v ∧ Zt cfg (stepP σ x v)
```

Every reader passes `(optS cfg s a).x` (`optState` writes no `x`, so it is `(dispS cfg s a).x`):
`firstV` (L:1236-1240), `F1v` (L:1248-1251), `acceptKind` (L:1292), `Popt` (L:1587-1588),
`eqbHandoffZero`'s guard (L:1841), `restoreVerdict`'s `why` (L:1878-1880), D1.

The zeroing guard and the zero commit point:

```lean
/-- The code's zeroing guard (S:11876-11885): changed, not region-limited, raw within tolerance
or the probe passed, projected within tolerance. `pz` is `projected_zero_commit`. -/
def ZeroesTrial (cfg : Cfg) (x : Vec σ.n) (q : QpOut σ) (pz : Bool) : Prop :=
  q.regionLimited = false ∧ ∃ v, q.p = some v ∧ Chg σ x v ∧
    (Zt cfg v ∨ pz = true) ∧ Zt cfg (stepP σ x v)

/-- The point a zero-step COMMIT installs: `x` if the projection changed the step, else `x + v`
(which is then its own clamp). -/
def zeroPt (σ : Sig) (x v : Vec σ.n) : Vec σ.n := if Chg σ x v then x else x + v
```

The probe, as recorded bits tied to one shared test:

```lean
-- New `Sig` fields (beside `clamp`):
  /-- the convergence test before the polish (S:10178-10223, F18): `convergence_conjuncts` on
  `measure_kkt(x, ev, λ)` (KM-1), the caller-unit feasibility gate, the caller-stationarity
  guard. Uninterpreted; KM-7 ties it to `converged` and to the probe. -/
  CT : Vec n → Bundle → Vec me → Vec mi → Bool
  /-- `eqb.basis.lift` (EBC:1236-1272): deterministic on a basis (a refused lift is the
  zero-scatter lift, F22) -/
  lift : Eqb → Vec me → Vec me

-- New `Ans` fields (RECORDED):
  probe : Bool      -- `converges_with_answer(…, mj.qs)` (S:11089), read when the main test fired
  probeE : Bool     -- `converges_with_answer(…, *elastic_answer)` (S:11365)
  cutsR : Bool      -- `next_rung`'s `window_active ∨ step_inf > shrunk_radius(Δ)` on the
                    -- REFUSED (projected) answer (S:11162-11165)
  fpR : σ.FP        -- the refused answer's `RetryFingerprint` (projected `x`, status numError)
  seedR : σ.Seed    -- the seed `take_rung` keeps from the refused answer
```

The refusal:

```lean
def PZmain (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.qs.status = .optimal ∧ ¬ (a.qs.fallback = true ∧ (preludeState cfg s a).ev.h.gtR cfg.feasTol) ∧
    ProjZero cfg (dispS cfg s a).x a.qs
def RefMain (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop := PZmain cfg s a ∧ a.probe = false
def PassMain (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop := PZmain cfg s a ∧ a.probe = true

/-- The dispatch answer after the refusal (S:11094-11098; QIA:242-300): status numError, prices
cleared, the step replaced by the projected step; `regionLimited`, `walkOwns`, `fallback`,
`certRefusals`, `depOrZero` kept (F7); `cuts`, `fp`, `seed` the refused answer's readings. -/
noncomputable def qsD (cfg : Cfg) (s : DState σ) (a : Ans σ) : QpOut σ :=
  by classical exact
  if RefMain cfg s a then
    { a.qs with status := .numError, lamE := 0, lamI := 0,
                p := a.qs.p.map (stepP σ (dispS cfg s a).x),
                cuts := a.cutsR, fp := a.fpR, seed := a.seedR }
  else a.qs

def RefEl (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.lad.usable = true ∧ ¬ (preludeState cfg s a).ev.h.gtR cfg.feasTol ∧
    ProjZero cfg (dispS cfg s a).x a.lad.proj ∧ a.probeE = false
def PassEl (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.lad.usable = true ∧ ¬ (preludeState cfg s a).ev.h.gtR cfg.feasTol ∧
    ProjZero cfg (dispS cfg s a).x a.lad.proj ∧ a.probeE = true
/-- `ladder_usable` after the elastic refusal (S:11374). -/
noncomputable def ladU (cfg : Cfg) (s : DState σ) (a : Ans σ) : Bool :=
  by classical exact a.lad.usable && !(decide (RefEl cfg s a))
/-- `projected_zero_commit` (one flag for both tiers, S:11090, 11366). -/
noncomputable def pzFlag (cfg : Cfg) (s : DState σ) (a : Ans σ) : Bool :=
  by classical exact decide (PassMain cfg s a ∨ (a.eg = true ∧ PassEl cfg s a))
```

**Changed: `qsE`** (L:1183). OLD:
`def qsE (a : Ans σ) : QpOut σ := if a.eg = true ∧ a.lad.usable = true then a.lad.proj else a.qs`.
NEW (and Part B's interface `qsV cfg s a := qsE' cfg s a`):

```lean
noncomputable def qsE' (cfg : Cfg) (s : DState σ) (a : Ans σ) : QpOut σ :=
  if a.eg = true ∧ ladU cfg s a = true then a.lad.proj else qsD cfg s a
```

Every read of `a.qs` after S:11103 reads `qsD cfg s a`: `Pfail`/`Popt0`'s status
(L:1527-1532, through `qsE'`), `RO` (L:1556-1557), `NFat` and `nextRung` (L:1561, 1823), the
replay check and `fp` of `routedState` (L:1569-1572), `FF` (L:1802, 1813), `LT`/`E1g`
(L:1172-1179), `takeRung`'s seed (L:1733, 1829), the floor exit's `p.isSome` (L:1793). The
`elasticApplied` and `weightExh` readings use `ladU` in place of `a.lad.usable`. `a.eg` (EL-1)
stays RECORDED; its row now reads the post-refusal status (F8). `PastElastic` (L:1524) reads
`ladU`.

**Changed: `F1pre`** (L:1192-1194). OLD:

```lean
def F1pre (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  cfg.qpFailureStep = true ∧ a.qs.walkOwns = true ∧ s.fs = none ∧ a.qs.certRefusals = false ∧
    retryable a.qs a.inBoxTol ∧ ∃ v, a.qs.p = some v ∧ 0 < ‖v‖
```

NEW (the refusal skip, S:11647; the rest reads `a.qs`, which equals `qsD` when not refused; the
`0 < ‖v‖` conjunct is the RAW step, C3):

```lean
def F1pre (cfg : Cfg) (s sD : DState σ) (a : Ans σ) : Prop :=
  cfg.qpFailureStep = true ∧ a.qs.walkOwns = true ∧ ¬ RefMain cfg s a ∧ sD.fs = none ∧
    a.qs.certRefusals = false ∧ retryable a.qs a.inBoxTol ∧ ∃ v, a.qs.p = some v ∧ 0 < ‖v‖
```

(`F1pre` was called at `dispS`; its `RefMain` reads the major's start state, so the signature
gains it: every call `F1pre cfg sD a` becomes `F1pre cfg s sD a`, including Part B's `AnsOk`
clause, whose only Part B change is the evaluation point.)

**Changed: E2's candidate** (L:1757-1760): gated by `cfg.elasticSeed = true ∧ ¬ RefEl cfg s a`
(S:11416-11418). **Second copy (review rider R9, 2026-12-18):** `SqpDriverRun.candE`
(Run:184-188) transcribes the same candidate and changes with it (Appendix E.A classed it
unchanged).

The rows that tie the recorded bits:

```lean
/-- KM-7 [R] (S:10170-10276, 13796-13834). (a) the recorded `converged` is at least the test
before the polish at the post-watchdog state (the polish only adds passes, F18); (b) a passing
test implies a finite measurement (KM-2); (c) the probe is the same test at the dispatch state's
`x, ev` with the answer's lifted prices. The caller-unit gate in (c) reads `mj.caller_row`,
measured before B2 (F20): (c) is exact when no B2 fired. `CT` is a function of `(x, bundle, λ)`
because `measure_kkt` is (KM-1) and the caller row is a function of `x` and the bundle at the
solve's fixed scaling. A per-major conformance of the RECORDED bits, like `BoxConform` and
`RefConform`: quantified over every `Ans` it would be unsatisfiable (an answer record with
`converged = false` where `CT` passes) except at `CT ≡ false`. -/
structure KM_7 (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop where
  conv : let s₀ := watchState cfg a.resid (seedState cfg s)
    σ.CT s₀.x s₀.ev.bundle s₀.lamE s₀.lamI = true → a.converged = true
  fin : let s₀ := watchState cfg a.resid (seedState cfg s)
    σ.CT s₀.x s₀.ev.bundle s₀.lamE s₀.lamI = true → a.kf = true
  probe : a.b2 = none →
    a.probe = σ.CT (dispS cfg s a).x (dispS cfg s a).ev.bundle
                   (σ.lift (dispS cfg s a).eqb a.qs.lamE) a.qs.lamI
  probeE : a.b2 = none →
    a.probeE = σ.CT (dispS cfg s a).x (dispS cfg s a).ev.bundle
                    (σ.lift (dispS cfg s a).eqb a.lad.proj.lamE) a.lad.proj.lamI

/-- EQ-5 sharpened [R] (S:12703-12709 vs S:13810): the commit's lifted prices are `σ.lift` of the
routed answer's on the dispatch basis. -/
def EQ_5L (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.lamC = (σ.lift (dispS cfg s a).eqb (qsE' cfg s a).lamE, (qsE' cfg s a).lamI)

/-- EV-10 [Hyp] (NEW; EV-9 admits nondeterminism, so this is NOT a code fact): two evaluations
at the same point give bundles the convergence test reads alike. Needed because the zero commit
re-evaluates `x` (S:11888) and refreshes it (S:12694), while the probe read the bundle held. -/
def EvRep (σ : Sig) (x : Vec σ.n) (e e' : Vals σ) : Prop :=
  ∀ le li, σ.CT x e.bundle le li = σ.CT x e'.bundle le li

/-- QP-17 [R] (S:11876-11885): the recorded `zeroed` bit is the zeroing guard. -/
def QP_17 (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.zeroed = decide (ZeroesTrial cfg (dispS cfg s a).x (qsE' cfg s a) (pzFlag cfg s a))

/-- QP-16 [R] (S:11082-11103, 11158-11172; QIA:242-300): the refused answer's readings. On a
refusal, `cutsR` is `‖stepP‖∞ > shrunk Δ` (`window_active` is false: the refusal needs no
`tr_active` and no cap pin), `fpR` is the fingerprint of the projected answer, `seedR` its seed. -/
def QP_16 (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  RefMain cfg s a → ∀ v, a.qs.p = some v →
    (a.cutsR = true ↔
      shrunk cfg.Δmax (dispS cfg s a).Δ < ((‖stepP σ (dispS cfg s a).x v‖ : ℝ) : Radius))
```

(On `Radius = WithTop ℝ` an infinite shrunk radius is never below a real norm, which is the
code's `step_inf > shrunk_radius` with `shrunk_radius = +inf`.)

**BX-2 restated on the post-refusal answer** (Part C, since it reads `qsD`): `inBoxTol` is the box
conjunct of `qp_failure_is_retryable` on the answer the routing reads, both ways:

```lean
  inBoxTol' : a.inBoxTol = true ↔ ∀ v, (qsD cfg s a).p = some v → InStep B a.qctx cfg.feasTol v
```

### C.2 Contract rows (Part C)

| Row | Sheet | Statement | Anchors | Class |
|---|---|---|---|---|
| **QP-10b** (new) | `qp-subproblem.md` | `region_limited_after_pins` on an answer equals QP-10's `regionLimited` of the same answer | S:7230-7249 vs S:7206-7226, 11554, 11562-11563 | [R] |
| **QP-16** (new) | `qp-subproblem.md` | the refusal transform `qsD` and the refused answer's readings `cutsR`, `fpR`, `seedR` | S:11082-11103, 11158-11172; QIA:242-300 | [R] |
| **QP-17** (new) | `qp-subproblem.md` | the zeroing guard ties `zeroed` | S:11871-11885 | [R] |
| QP-5 | `qp-subproblem.md` | `retryable` and `inBoxTol` read the POST-REFUSAL answer (projected step on a refusal); BX-2 as an iff on it | S:1314-1333; 11651, 11717-11718 | [R] |
| QP-14 | `qp-subproblem.md` | the raw `QpOut.pred` is read on no decision path (BX-7) | S:11660-11661, 11766-11767, 11894-11895 | [R] |
| EL-1 | `elastic-ladder.md` | `Eg` reads the post-refusal status and the kept counters | S:11126-11155, 11222-11228, 11289-11290 | [R] |
| **EL-11** (new) | `elastic-ladder.md` | the elastic probe and refusal at `h ≤ feasTol`: `ladU`; the candidate suppressed; the refused row's norm projected | S:11342-11380, 11409-11418 | [R] |
| **KM-7** (new) | `kkt-measurement.md` | `CT` shared by the top-of-loop test and the probe | S:10170-10276; 13796-13834; 9532-9550 | [R] |
| EQ-5 | `equality-basis.md` | sharpened to `EQ_5L` (`σ.lift` on the dispatch basis, shared with the probe); a reduced basis's lift runs a `K` solve | S:12703-12709; S:13810; EBC:1236-1272, 651-684 | [R] |
| **EV-10** (new) | `model-evaluation.md` | repeatability of the convergence test's reading at a re-evaluated point | S:11888, 12694 vs S:13816 | [Hyp] |
| EV-8 | `model-evaluation.md` | on a zeroing the trial is `x` itself, evaluated afresh and refreshed | S:11888, 12691-12694 | [R] |
| SO rows | `second-order-probe.md` | every evaluation point `on_box`; `box_differenced_hv` zeroes the coordinates passed as held, which the large tier passes as the strong-bound OR held-weak ones (`held_all`, SO:1136-1144; call SO:1156-1162); a size mismatch throws `std::invalid_argument` (SO:1432-1438) | SO:222, 608, 711, 727, 736, 857-883, 1136-1170, 1424-1501; SOH:192-212 | [R] |

### C.3 The zero step

**Changed: D1 `zero_step_leaf`** (P5Zero:176-183). OLD:

```lean
theorem zero_step_leaf {c : Leaf} {r : Outcome σ} (h : MajorAns cfg O c s r a)
    (hP : Popt0 cfg s a) (hZ : ZeroStep cfg (qsE a)) :
    (c = .eqbHandoffZero ∧ a.eqbOn = true ∧ a.eqbSuspect = true ∧
        ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x ∧ s'.Δ = (optS cfg s a).Δ) ∨
      (∃ o, c = .restoreVerdict .zeroElastic o ∧ elasticApplied a = true ∧
        (preludeState cfg s a).ev.h.gtR cfg.feasTol) ∨
      (∃ v sfx, (qsE a).p = some v ∧ ‖v‖ ≤ cfg.qpFeasTol * max 1 ‖v‖ ∧ c = .accept .zero sfx ∧
        (sfx = .commit → ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x + v ∧
          s'.Δ = (optS cfg s a).Δ ∧ s'.lamE = a.lamC.1 ∧ s'.lamI = a.lamC.2))
```

NEW:

```lean
theorem zero_step_leaf {c : Leaf} {r : Outcome σ} (h : MajorAns cfg O c s r a)
    (hP : Popt0 cfg s a) (h17 : QP_17 cfg s a)
    (hZ : ZeroStep cfg (optS cfg s a).x (qsE' cfg s a)) :
    (c = .eqbHandoffZero ∧ a.eqbOn = true ∧ a.eqbSuspect = true ∧
        ∃ s', r = .cont s' ∧ s'.x = (optS cfg s a).x ∧ s'.Δ = (optS cfg s a).Δ) ∨
      (∃ o, c = .restoreVerdict .zeroElastic o ∧ elasticApplied a = true ∧
        (preludeState cfg s a).ev.h.gtR cfg.feasTol) ∨
      (∃ v sfx, (qsE' cfg s a).p = some v ∧ Zt cfg (stepP σ (optS cfg s a).x v) ∧
        (Zt cfg v ∨ pzFlag cfg s a = true) ∧ c = .accept .zero sfx ∧
        (sfx = .commit → ∃ s', r = .cont s' ∧ s'.x = zeroPt σ (optS cfg s a).x v ∧
          s'.Δ = (optS cfg s a).Δ ∧ s'.lamE = a.lamC.1 ∧ s'.lamI = a.lamC.2))
```

Why: the test reads the projected step; the commit point has two cases; a raw step above the
tolerance reaches the zero commit ONLY through the probe. Check of the conjunct
`Zt v ∨ pzFlag`: if `¬Chg`, `stepP = v`. If `Chg ∧ ¬Zt v`, then `ProjZero` holds on the routed
answer: on the main answer the refusal makes it numError unless the probe passed (`pzFlag`) or
the certified fallback is above `feasTol` (then `elasticApplied ∧ h > feasTol` gives zero-elastic
exhaustion, the second disjunct); on the ladder's answer at `h ≤ feasTol` the elastic refusal
makes the ladder unusable unless `probeE` passed (`pzFlag`), and above `feasTol` the second
disjunct applies. The commit point: under `Chg` the guard `ZeroesTrial` holds, so `xT = x`;
under `¬Chg`, `σ.clamp (x + v) = x + v`.

- **D2 `finish_of_converged`**: unchanged.
- **D3 `plain_commit_step_floor`** (P5Zero:310-315) and `plain_commit_step_floor_core`: conclusion
  unchanged (`min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - (optS cfg s a).x‖`); **the Part B interim
  hypothesis `hpp : PlainProj cfg s a` (§B.4) is replaced by `h17 : QP_17 cfg s a`** (the statement
  review's quarantine note: the draft's "statement text unchanged" was false, since without QP-17
  a recorded `zeroed = true` on a judged commit is admissible and the bound fails). It reads the
  restated `HonestRL` (Part B) and the restated `ZeroStep`. New lemma
  `plainProj_of_qp17 (h : MajorAns cfg O (.accept k .commit) s (.cont s') a) (hk : k = .f ∨ k = .h)
  (h17 : QP_17 cfg s a) : PlainProj cfg s a` (a plain commit is not a zero step, so `ZeroesTrial`
  fails and QP-17 gives `zeroed = false`; `¬ ZeroStep` on `stepP` gives the bound), then D3's Part B
  proof. `plain_commit_move` the same.
- **D4 `sr2_zero_dichotomy`**, `zero_dichotomy_not_converge`, `regime5_not_converge`: conclusion
  unchanged; the Part B interim `hpp` on the tail's plain commits is replaced by QP-17 along the
  run, `h17 : ∀ k, K₀ ≤ k → QP_17 cfg (seq k) (ans k)` (the review's quarantine note). D4's
  zero-step disjunct now includes the probe route, whose next major is the converged finish under
  C.5's hypotheses.
- **D1 `zero_step_leaf`** is restated twice: the interim Part B form (§B.4, commit point
  `xTrialB σ a.zeroed x v`), then the Part C form above (`zeroPt`, with QP-17).
- **Rg-Z**: unchanged in form; the route of `d9071da19` (an unprobed nonzero answer committed as
  zero) is closed by the refusal.

```lean
theorem zeroPt_inBox (hcl : ClampSpec B) (hx : InBoxε B 0 x) : InBoxε B 0 (zeroPt σ x v)
```

### C.4 The refusal (expected to change within v0.2.2: C1, C2, C3)

```lean
/-- A refused answer is retryable when the failure budget allows: status numError, the projected
step finite, and inside the step box EXACTLY when the caller step limit does not tighten a clamped
coordinate (`stepP_inStep` with `δ = 0`, then `inStep` at `feasTol ≥ 0`). -/
theorem refused_retryable (hft : 0 ≤ cfg.feasTol) (hce : ClampExact B)
    (hbc : BoxConform B cfg s a)
    (hsl : ∀ i, B.lo a.qctx i = B.lb i - (((dispS cfg s a).x i : ℝ) : EReal) ∧
                B.up a.qctx i = B.ub i - (((dispS cfg s a).x i : ℝ) : EReal))
    (hin : a.inBoxTol = true ↔ ∀ v, (qsD cfg s a).p = some v → InStep B a.qctx cfg.feasTol v)
    (hR : RefMain cfg s a) : retryable (qsD cfg s a) a.inBoxTol

/-- A refused answer is never offered as a failure step (S:11647). -/
theorem refused_not_offered (hR : RefMain cfg s a) : ¬ F1pre cfg s (dispS cfg s a) a

/-- **Where a refused main answer goes.** The leaf is a routed rung (F2), the routed floor exit
(T10), the feasible-point failure exit (T11, G2), routed restoration (F3), the failure exit
(T12, the budget spent), a curvature switch (T9, sub-driver), a ladder leaf (E1, T8, E2) or a
stop; or the major enters the elastic route with a usable ladder and routes the LADDER's answer
(E3), which may itself be committed. The refused answer itself is never committed. -/
theorem refused_routes (h : MajorAns cfg O c s r a) (hR : RefMain cfg s a) :
    c.label ∈ ({.ROUTED_RUNG, .FLOOR_EXIT_ROUTED, .FEASIBLE_FAILURE_EXIT, .ROUTED_RESTORATION,
                .FAILURE_EXIT, .CURVATURE_SWITCH, .LADDER_RUNG, .LADDER_FEASIBLE_EXIT,
                .LADDER_RESTORATION, .STOP} : Finset LabelKind) ∨
      (a.eg = true ∧ ladU cfg s a = true ∧ qsE' cfg s a = a.lad.proj)

/-- At a feasible point on the main driver, when the elastic route is not entered, the refused
answer ends at a rung, the floor exit, G2, or the failure exit; restoration needs an infeasible
point. `heg` is a hypothesis, not a consequence of feasibility: `bound_refusal_to_elastic` fires
at ANY `h` on a certificate row refusal (`any_h_row_refusal`, S:11147-11155), and the refusal
keeps the answer's counters (F7). -/
theorem refused_feasible_routes (h : MajorAns cfg O c s r a) (hR : RefMain cfg s a)
    (heg : a.eg = false) (hmain : cfg.role = .main) (hw : a.within = true) :
    c.label ∈ ({.ROUTED_RUNG, .FLOOR_EXIT_ROUTED, .FEASIBLE_FAILURE_EXIT, .FAILURE_EXIT,
                .STOP} : Finset LabelKind)

/-- No shrink rung for a refused projected-zero step when the radius is at least `Δmin` and
`Δmin ≥ 2·qpFeasTol` (F9; QP-16). Otherwise it can be offered (`Δ/2 < ‖p'‖∞`). -/
theorem refused_no_shrink (hR : RefMain cfg s a) (h16 : QP_16 cfg s a)
    (hqf : cfg.qpFeasTol < 1) (h2 : 2 * cfg.qpFeasTol ≤ cfg.Δmin) (hΔ : RadOK cfg (dispS cfg s a).Δ) :
    nextRung (dispS cfg s a) (qsD cfg s a) a ≠ some .shrink
```

`refused_retryable` reads `BoxConform.build` (BX-1) only, besides `hce`, `hsl` and `hin`, and
the failure budget is not part of `retryable` (`RO` adds it). `refused_feasible_routes` takes
`a.eg = false` because the model keeps `Eg` RECORDED (EL-1) and, at a feasible point, `Eg` can
still fire through the any-`h` row-refusal test on the kept counters; that route is C2's.

### C.5 The probe

```lean
/-- **The probe-pass zero commit** (S:11089-11090 or S:11365-11366, then S:11878-11885,
S:11992-11996, commit S:12691-12709): unless Z0 or the commit's stop poll, the leaf is
`ACCEPT/ZERO·COMMIT`, the committed point is `x` EXACTLY, the prices are the answer's lifted ones,
the width is untouched (`noteUnjudged`). -/
theorem passZero_commit (h : MajorAns cfg O c s r a) (hP : Popt0 cfg s a) (h17 : QP_17 cfg s a)
    (hpass : PassMain cfg s a ∨ (a.eg = true ∧ PassEl cfg s a))
    (hz0 : ¬ (a.eqbOn = true ∧ a.eqbSuspect = true)) (hC0 : ¬ C0 (optS cfg s a) a)
    (hL : EQ_5L cfg s a) :
    c = .accept .zero .commit ∧ ∃ s', r = .cont s' ∧ s'.x = (dispS cfg s a).x ∧
      s'.lamE = σ.lift (dispS cfg s a).eqb (qsE' cfg s a).lamE ∧ s'.lamI = (qsE' cfg s a).lamI ∧
      s'.ev = a.evC ∧ s'.funnel.τ = (dispS cfg s a).funnel.τ
```

**Conditional schema: the probe route ends converged at the next major.**

```lean
/-- **CONDITIONAL SCHEMA (PROCESS rule 3). The probe route ends converged at the next major.**
If major `k` commits the probe-route zero step and major `k+1` is any major from the committed
state, then major `k+1` is the converged finish, PROVIDED: (i) KM-7 and EQ-5L [R]; (ii) the
model re-evaluates `x` repeatably for the convergence test (EV-10, [Hyp]: EV-9 permits
otherwise); (iii) no B2 move at major `k` (`hnoB2`; a fact at every major of a run from an
in-box start, `b2_none_of_boxInv`); (iv) the watchdog does not revert at major `k+1` (`hwd`;
warm full-step mode only). The Z0 hand-off and the commit's stop poll are excluded by the leaf
`ACCEPT/ZERO·COMMIT`; there is no stop check between the commit and the next test, and the next
stop test needs `¬converged` (F18). Gaps: KM-7's caller row (C-G5), EV-10 (C-G6). -/
theorem passZero_next_converged
    (h : MajorAns cfg O (.accept .zero .commit) s (.cont s') a)
    (hP : Popt0 cfg s a) (h17 : QP_17 cfg s a) (hkm : KM_7 cfg s a)
    (hpass : PassMain cfg s a ∨ (a.eg = true ∧ PassEl cfg s a))
    (hL : EQ_5L cfg s a) (hnoB2 : a.b2 = none)
    (hrep : EvRep σ (dispS cfg s a).x (dispS cfg s a).ev a.evC)
    (h' : MajorAns cfg O c' s' r' a') (hkm' : KM_7 cfg s' a') (hwd : ¬ WdRev cfg s' a') :
    c' = .finishTest .converged
```

Proof plan: `passZero_commit` gives `s'.x = sD.x`, `s'.ev = a.evC` and the lifted prices;
`s'.started = true`, so `seedState s' = s'`; `¬WdRev` leaves `x, ev, λ` through `watchState`;
`hkm.probe` (with `hnoB2`) and `hpass` give `σ.CT sD.x sD.ev.bundle (lift …) λI = true`; EV-10
moves it to `a.evC.bundle`; `hkm'.conv` gives `a'.converged = true` and `hkm'.fin` `a'.kf = true`;
`finish_of_converged` (D2) closes.

**What is true without (ii) or (iv)** (stated, not proved): with a non-repeatable model the next
major can fail the test at the re-evaluated bundle; it then rebuilds the same subproblem at the
same `x`, the answer projects to zero again, and the probe reads the new bundle; with the watchdog
reverting, the solve leaves `x`. Under Z0 nothing is committed and the prices are dropped (once
per solve, F15).

### C.6 Classification (Part C)

| Statement | New/changed | Class |
|---|---|---|
| `ZeroStep`, `F1pre`, `qsE` → `qsE'`, E2 candidate | changed definitions | — |
| `Zt`, `ProjZero`, `ZeroesTrial`, `zeroPt`, `PZmain`, `RefMain`, `PassMain`, `qsD`, `RefEl`, `PassEl`, `ladU`, `pzFlag`, `Sig.CT`, `Sig.lift`, the five `Ans` fields | new definitions | — |
| QP-10b, QP-16, QP-17, EL-11, KM-7, EQ-5L | rows | [R] |
| EV-10 (`EvRep`) | row | [Hyp] |
| `zero_step_leaf` (D1) | changed | PROVED-later (reads QP-17) |
| `zeroPt_inBox` | new | PROVED-later |
| `plain_commit_step_floor`, `plain_commit_step_floor_core` (D3), `plain_commit_move` | changed: `PlainProj` → `h17` | as before (D3 reads `HonestRL` [I] and QP-17 [R]) |
| `sr2_zero_dichotomy` (D4), `zero_dichotomy_not_converge`, `regime5_not_converge` | changed: `PlainProj` on the tail → QP-17 along the run | [C], as before |
| `plainProj_of_qp17` | new | PROVED-later (reads QP-17 [R]) |
| `refused_retryable` | new | [C] (caller step limit off on clamped coordinates, `hsl`) |
| `refused_not_offered` | new | PROVED-later |
| `refused_routes` | new | PROVED-later (transcription) |
| `refused_feasible_routes` | new | PROVED-later (reads EL-1 [R]) |
| `refused_no_shrink` | new | [C] (`2·qpFeasTol ≤ Δmin`, `RadOK`) |
| `passZero_commit` | new | PROVED-later (reads QP-17, EQ-5L [R]) |
| `passZero_next_converged` | new | **[C], conditional schema** on KM-7, EQ-5L, EV-10, `hnoB2`, `hwd` |

### C.7 Witnesses (rules 5, 6) for Part C

Every `Sig` literal (`cmSig`, `bxSig`, `wSig`, `d2Sig`) gains `CT` and `lift`; every `Ans`
literal gains `probe`, `probeE`, `cutsR`, `fpR`, `seedR`. On the existing runs the projection
changes no OPTIMAL answer's step (`Chg` false there; the one changed step, the old F1 major's, is
a failure answer), so `RefMain` and `RefEl` are false, the new bits are unread, and the fields are
set to `false` / the answer's own `cuts`, `fp`, `seed`; `qsD = a.qs`, `qsE' = qsE`,
`ladU = a.lad.usable`; every recorded leaf is unchanged. `lift := fun _ le => le` (the witnesses'
bases never drop rows). Where a theorem that reads KM-7 is applied, `CT` is chosen per witness so
that it passes at no measured major whose recorded `converged` is false (KM-7 is per major, so
this is a check per major of the run). **A `CT ≡ false` instance satisfies KM-7 only vacuously
and is labelled DEGENERATE wherever it is used.**

Two new witnesses on `bxSig` (box `[0, 1]`, `f(x) = (1 − 2x)²`, `c(x) = 1 − x`, `h = |c|`):

- **W-C1, the probe route.** At `x = 1` (`c = 0`, feasible; `∇f(1) = 4`, so `λ = 4` makes it
  stationary, and the bound is not priced), the dispatch answer is optimal with step
  `v = δ > qpFeasTol` (an outward drift; DEGENERATE in its QP reading: admitted, not produced) and
  prices `λ = 4`. Then `Chg` (`clamp(1 + δ) = 1`), `stepP = 0`, `ProjZero` holds, the probe passes
  (`CT` true at `x = 1`, `λ = 4`), the leaf is `ACCEPT/ZERO·COMMIT` at `x = 1`, and the next
  major is `FINISH_TEST/CONVERGED`. Applied: `zero_step_leaf` (third disjunct, `Chg` case),
  `passZero_commit`, `passZero_next_converged` (every hypothesis non-vacuous: KM-7 with a
  non-constant `CT`, EQ-5L with the identity lift, EV-10 from a deterministic `ev`, no B2, a cold
  solve so `¬WdRev`), `zeroPt_inBox`, and Part B's zeroing case (`zeroed = true`) of
  `accept_inBox_exact`.
- **W-C2, the refusal.** As W-C1 with prices `λ = 0` (the probe fails). The answer is refused:
  status numError, step `0`, retryable (`hsl`: no step limit). At this feasible point the run
  takes the algebra rung (F2, walk-owned), then, with the same refused answer, `NF` and the floor
  exit (`pred(0) = 0 ≤ noise`, `within`): `FLOOR_EXIT_ROUTED`. Applied: `refused_retryable`,
  `refused_not_offered`, `refused_routes`, `refused_feasible_routes`, `refused_no_shrink`
  (`Δmin = 1/100 ≥ 2·qpFeasTol`).

**Satisfiability of the new hypotheses (rule 6).** KM-7, EQ-5L, QP-16, QP-17: [R] readings,
satisfiable on W-C1/W-C2. EV-10: holds for every model whose values-only and full evaluation
paths agree at a point (all witnesses); it FAILS for a model with nondeterministic noise (EV-9),
which is why it is a named [Hyp]. `hnoB2`: a fact from an in-box start (B.5). `hwd`: always on a
cold solve. `hsl`: the caller step limit is off by default (`caller_step_limit ≤ 0`, the scope D3
already states). `2·qpFeasTol ≤ Δmin`: holds on `cmCfg`; at the shipped `qp.feasibility_tol =
1e-9` it reads `trust_region_min ≥ 2e-9`.

**Unexercised (rule 5):** the elastic probe and refusal (`PassEl`, `RefEl`; no witness enters the
elastic route at `h ≤ feasTol` with a usable ladder); the certified fallback's exclusion above
`feasTol`; the cold and regularization rungs on a refused answer; the failure exit after the
budget is spent; G2 on a refused answer; Z0 after a probe pass; a reduced equality basis (a lift
that solves `K`); the caller-unit gate on a scaled solve.

---

## D. Cross-part material

### D.1 Independence of Parts A and B from Part C (re-checked in the fix round)

**The method** (re-run after the fix round, 2026-12-18; the statement review found a leak in the
first check, at `ConformAt`, which read Part C's QP-17 through the claim "a rejected trial is never
zeroed"). Three steps, applied to the Lean blocks and to the backticked text of §A and §B (a script
splits the note at its `## A.`, `## B.` and `## C.` headings, collects the ```lean blocks and the
backticked spans of each part, and searches them for whole names):

1. **No Part C NEW name in an A or B statement.** The Part C NEW names: `Zt`, `ProjZero`,
   `ZeroesTrial`, `zeroPt`, `PZmain`, `RefMain`, `PassMain`, `qsD`, `qsE'`, `RefEl`, `PassEl`,
   `ladU`, `pzFlag`, `KM_7`, `EQ_5L`, `EvRep`, `QP_16`, `QP_17`, `Sig.CT`, `Sig.lift`,
   `plainProj_of_qp17`, `zeroPt_inBox`, and the `Ans` fields `probe`, `probeE`, `cutsR`, `fpR`,
   `seedR`. **Result: none occurs in any Part A or Part B statement or definition.** Part A: no
   occurrence at all. Part B: `qsE'` twice, in the docstring and the comment of the interface
   `qsV`; `plainProj_of_qp17` once, in `PlainProj`'s docstring (where Part C discharges it);
   `zeroPt` and `QP_17` only in prose saying where Part C takes over. Each is a comment, not a read.
2. **Every Part C CHANGED name in A or B is its pin form.** The Part C CHANGED names: `ZeroStep`,
   `F1pre`, `qsE` (Part C adds `qsE'` and re-points the routed reads), the E2 candidate. **Result:**
   Part A: none. Part B: `ZeroStep` in three Lean blocks (`vOut_zeroStep`'s hypothesis,
   `plain_commit_step`'s conclusion `¬ ZeroStep cfg (qsE a)`, the interim `zero_step_leaf`), each
   the pin's one-argument `ZeroStep cfg q`; `F1pre` only in the quoted `AnsOk` F1 clause, the pin's
   `F1pre cfg sD a`; `qsE` thirty times, the pin's `qsE a` (inside `verdictPipe`, whose signature
   is kept, and in the pin statements quoted as OLD). The first check said "`ZeroStep` does not
   occur"; after B4 it does, in the three interim Part B forms, at its pin definition.
3. **Every A or B statement that reads a Part C interface holds for every value of it.** The
   interface names are `qsV` and `Ans.zeroed` (below); the fix round adds no third. Checked per
   statement: `ConformAt`, `trialVal`, the restated `xT` lemmas, `commitPoint_shape`,
   `xT_inBox` and the box chain read `xTrialB σ a.zeroed x v` (a clamp or `x`, for either value
   of the bit); `PlainProj` takes the bit as a hypothesis; BX-8 constrains `predT`, not the bit.

Part A names no Part B definition (`stepP`, `Chg`, `ClampExact`, `xTrialB`, `qsV`, `zeroed`,
`predT`, `predF1`, `predFl`, `RS_23`, `BoxConform`, `PlainProj`: no occurrence in §A's Lean
blocks); its new witness `p4_floor_active` reads `ReductionArmF`, `Member` and the P2 run only.

**The interface.** Part B reads two names whose VALUE Part C fixes: `qsV` (defined in Part B as
`qsE a`, the 0.2.1 routed answer; Part C re-points it to `qsE'`) and the RECORDED bit
`Ans.zeroed` (defined in Part B; Part C's QP-17 ties it to the code's guard). Every Part B
statement holds for every value of these two names: the box proofs read only "the routed answer
has some step `v`" and "the trial point is `x` or the clamp".

**Proof dependence (disclosed).** Part B's proofs walk `runMajor`, whose cascade Part C edits (the
refusal split, the elastic refusal, the new guards). A Part C change therefore re-runs Part B's
proofs. **Correction (2026-12-18, review rider R1):** this paragraph said a Part C change does not
change a Part B statement; that is false. Part C re-points the pipeline's routed reads to `qsE'`
and changes `ZeroStep`'s signature, so the Part B statements that name `qsE a` as the pipeline's
answer, or `ZeroStep cfg (qsE a)`, are **restated by Part C** (no new interface name is added):
`pipe_xT`, `vOut_plain`, `vOut_plainS`, `vOut_zero`, `v1_accepts_step`, `verdictPipe_xT`,
`vOut_zeroStep`, `plain_commit_step`, and `major_eqbHandoffZero_iff`. Every other Part B
statement keeps its text provided the trial point stays of the form `xTrialB` and the
failure-step commit stays a clamp; the one Part B lemma that touches the cascade is
`commitPoint_shape`. Part C is held and will be restated against the later no-progress code.

### D.2 PROCESS rule 7: the gaps

- **B-G1 (FP, the projected step).** On a clamped coordinate the code's step is
  `p'_i = fl(bound − x_i)` and the point is the bound, so `x_trial − x = p'` holds only up to half
  an ulp of `bound − x_i` (exact by Sterbenz when `x_i ∈ [bound/2, 2·bound]`). The recorded
  `pred` is `predicted_decrease(qp, p')`, not of `x_trial − x`.
- **B-G2 (FP, the change flag).** `step_changed` is set by clamping only; a snap of an unclamped
  coordinate sets `point_changed` (S:1441-1446). The model's `Chg` (over ℝ) misses the difference.
  The point is in the box in both cases.
- **B-G3 (FP, the clamp's form).** `project_step_onto_box` compares `q` against `fl(lo − x)` per
  coordinate; `σ.clamp (x + v)` is the clamp of the sum. They agree over ℝ and both land in the
  box exactly in IEEE; their values can differ by ulps.
- **B-G4 (the start).** `hx` (start in the box) holds under `project_start_point` (default `true`)
  for cold and warm starts (F27). With it off, a start left off the box is accepted, the zeroing
  can commit that `x`, and B2 can fire. The CHANGELOG states the exception at `af040ad00` ("a start
  point outside its bounds stays where it is until a step moves it, and a zero step there commits
  that point as it is").
- **C-G1 = C1, C-G2 = C2, C-G3 = C3** (§0.3), each expected to change within v0.2.2.
- **C-G4 (the shrink rung).** Not offered for a refused projected-zero step only when
  `Δ/2 ≥ ‖p'‖∞` (`refused_no_shrink`); at a radius below `2·qpFeasTol` it can be.
- **C-G5 (KM-7's caller row).** The probe's caller-unit gate reads `mj.caller_row` measured
  before B2 (F20); KM-7(c) is exact only when no B2 fired (`hnoB2`). `CT` as a function of
  `(x, bundle, λ)` assumes the caller row is a function of `x` and the bundle at the solve's
  fixed scaling.
- **C-G6 (EV-10).** Not a code fact: EV-9 admits a different bundle at each evaluation.
- **C-G7 (the probe-pass counter), closed at `af040ad00`.** The probe route is counted in
  `sqp.box_projection_converged_steps` (F6, F10, F30), so a trace tells a raw-zero commit from a
  probe-route commit by the counter's increment, without recomputing `ProjZero`.
- **C-G8 (the certified fallback).** The main refusal excludes the certified fallback above
  `feasTol` (S:11085), where the zero step is zero-elastic exhaustion instead; the refused
  fallback's ladder row is built unusable at `af040ad00` (F31); no code decides on that field, so
  the model, which does not carry the row, is unchanged.
- **C-G9 (the held coordinates), closed at `af040ad00`.** The large tier passes the strong and the
  held-weak coordinates to `box_differenced_hv` (F29), which validates its argument sizes. Inside
  the restoration oracle; no theorem here reads it.
- **C-G10 (raw readings that remain).** `regionLimited`, `tr_active`, `cap_binding`, the census,
  F1's `‖v‖ > 0` and `next_rung`'s main-answer read on the elastic route are raw by design.
- **A-G1 (`hmem` after the watchdog revert)** is not a fact (A.4).
- **Unchanged gaps of the earlier batches** (FP-6 on the build's step box, FP-7, FP-9, the
  effective box, `FunnelStrategy` only, exception unwinding out of scope) stand.

### D.3 Found while writing these statements (corrections to the draft statements that preceded this note; that draft is not in the repository, and every item below is stated in full here)

1. **Row id collision.** The draft's new elastic row "EL-7" collides with the existing EL-7
   (projected duals, `elastic-ladder.md`). The new row is **EL-11**.
2. **`refused_routes` was false as drafted.** It omitted the failure exit (T12, reachable when
   the failure budget is spent: S:11812-11819) and the E3 route: a refused main answer can enter
   the elastic route (`rungs_exhausted_to_elastic`, and the e2/bound-refusal tests, which read the
   kept counters, F8) and a usable ladder's answer can then be committed. "Never a commit" holds
   only of the refused answer itself; restated in C.4.
3. **Fact 1's rung list.** The regularization rung is also offered (F9), and "the shrink rung is
   never offered" needs `Δ/2 ≥ ‖p'‖∞` (C-G4). At a feasible point the failure exit is a third end
   besides the floor exit and G2.
4. **The stop exception.** There is no stop check between the commit and the next convergence
   test (F17, F18): the only stop that interrupts the probe route is the commit major's own poll,
   which the leaf `ACCEPT/ZERO·COMMIT` excludes.
5. **`F1pre` reads the raw answer.** The draft read the failure-step gate on the post-refusal
   answer; the offer skips a refused answer (S:11647), so it always reads `a.qs`.
6. **`accept_inBox_exact`** takes `BoxInv B 0 s` instead of a new `MajorBoxA` with
   `InBoxε B 0 (dispS cfg s a).x`: the prelude and B2 already preserve it, and the statement keeps
   `MajorBox`. `accept_inBox` (ε-form) is restated too: its "no pre-state" form is false.
7. **`resumeState_member`** needs RS-22 only (`toR` of a non-finite reading is `0`); the draft's
   `member_step` with a pre-state hypothesis is replaced by `member_of_commit_or_resume`, which
   needs none. The draft's `member_reach` ("`hmem₀` from `Init`") is not stated: before `K₀` the
   run is unrestricted (A.4).
8. **`gate_uniform_iff`'s floored form** needs `c ≤ 1` and `0 ≤ τ`.
9. **`refused_retryable`** needs the coordinatewise clamp (`ClampExact`, new BX-3′; `ClampSpec`
   is not enough), the caller step limit off on clamped coordinates, BX-2 as an iff on the
   post-refusal answer, and `RO` needs the failure budget as well.
10. **BX-5** read `qsE` and `x + v`; restated on the main trial point.
11. **`box_differenced_hv`** zeroes the strong coordinates only, not "held" ones (C-G9), **at
    `d172481b1`** (qualified 2026-12-18: at `af040ad00` the large tier passes the strong and the
    held-weak coordinates, F29).
12. **The refused answer's `pred`.** The draft set `pred := predFl` in `qsD`; unnecessary, since
    the raw `QpOut.pred` is read nowhere after the re-pin.
13. **Witness risk 4 of the draft is resolved**: both P2 resumes have `h_r ≤ τ` (A.5).
14. **KM-7 was unsatisfiable as drafted.** The draft quantified it over every state and every
    answer record (`∀ s a`), so an answer with `converged = false` at a state where `CT` passes
    refutes it; only `CT ≡ false` satisfies it, which makes `passZero_next_converged` vacuous.
    It is restated as a per-major conformance `KM_7 cfg s a`, and the theorem takes it at both
    majors.
15. **The elastic route at a feasible point.** A refused main answer can enter the elastic route
    at any `h`: `bound_refusal_to_elastic` has an any-`h` branch on certificate row refusals
    (S:11147-11155), and the refusal keeps the answer's counters (QIA:275-276). So "at a feasible
    point: floor exit or G2" holds only when that route is not taken; `refused_feasible_routes`
    takes `a.eg = false` as a hypothesis, and the route is recorded under C2.

Anchors that differed from the draft: `project_step_onto_box` S:1400-1449 (not 1450);
`region_limited_after_pins` S:7230-7249; `release_step_limit_pins` S:7206-7226; the start clamp
S:4536-4539 in the block S:4510-4540 (S:4513 is the gate); `outside_box_by_rounding` S:3125-3144;
the hand-back S:8333-8343; the resume block S:8728-8775; B2 S:10464-10498; the SOC trial
S:12143-12163; the commit's SOC branch S:12668-12678 and direct branch S:12679-12712 (the draft had
one range 12668-12712); `EqualityBasis::lift` EBC:1236-1272, `solve_k` EBC:651-684; SOH:192-212;
`converges_with_answer`'s lift S:13810 (the draft had 13798-13800); the watchdog's call
S:9998-9999.

### D.3b Found in the fix round (2026-12-18), beyond the statement review's list

The grep-derived edit list (§E) found these; the statement review (2026-12-18) did not list them.
Each is stated in full where it is applied. The list has **14 items** (count corrected
2026-12-18: 14, not 13).

1. **`SqpDriverRun.brNF`** (Run:94) reads the routed floor exit's raw `a.qs.pred`; it must read
   `a.predFl` with `Major`'s three floor-exit constructors, or `runMajor_cases` fails (§B.1).
2. **`SqpDriverTranscription`**: `major_failureStep_iff` (Transcription:231) restates the
   failure-step commit point, and `major_floorExitRouted_iff`, `major_feasibleFailureExit_iff`,
   `major_routedRestoration_iff` (Transcription:247, 259, 274) the floor exit's raw `pred` (§B.1).
3. **`xT_inBox` and `accept_inBox_of`** (SqpDriverBox): listed by the first draft as proof-only;
   their statements are false at `af040ad00` (a zeroing commits the pre-state point) and gain the
   pre-state box (§B.4).
4. **`pipe_xT`, `vOut_plain`, `vOut_plainS`, `vOut_zero`** state the old `xT` verbatim (§B.4).
5. **`zero_step_leaf`** needs an interim Part B form, as `vOut_zeroStep` and `plain_commit_step` do
   (§B.4).
6. **D3 and its five consumers** (`plain_commit_step_floor_core`, `plain_commit_step_floor`,
   `plain_commit_move`, `sr2_zero_dichotomy`, `zero_dichotomy_not_converge`,
   `regime5_not_converge`) are false or unproved in the Part B tree; the interim [Hyp]
   `PlainProj` carries them until Part C replaces it by QP-17 (§B.4, §C.3).
7. **`ResW` and `resto_shape`** (SqpDriverSr2) state the resumed width as bare Eq. (13) (§A.1).
8. **`hvenResume_cases`** (SqpResume) concludes `ReductionArm` and `rebase` (§A.4).
9. **`p4_prefix_run`** (SqpDriverSr2Model) applies the retired `resumeStep_reductionArm` (§A.4).
10. **`verdictPipe`'s signature**: the first draft's "the pipeline gains the `cfg s` it needs"
    would have changed the text of 52 lines; the pipeline keeps its signature and reads `qsE a`
    (= `qsV` in Part B) (§B.1).
11. **`trialVal`** gains `cfg` to read `qsV` (§B.1).
12. **`accept_has_step`**'s `hq : QP_14 O` becomes unused once BX-8 replaces QP-14; this round
    kept it (renamed `_hq`) so that no consumer's statement changed (§B.4); **dropped as unused
    (2026-12-18)** at the Part B landing, with the chain of Appendix E.B.
13. **Attribution**: Witness2DApply:786-793 are in `p5_w2_zero_tol`'s proof, not `d2Z_kind`'s.
14. **The SOC step is guarded** (S:12066 at `af040ad00`, the optimal-answer guard before its status
    check), so BX-6's finiteness premise holds for every step the projection receives (§B.2).

### D.4 Counts and next steps (redone in the fix round, rider 8)

| | Part A | Part B | Part C | Total |
|---|---|---|---|---|
| New theorems | 20 (the 15 of the first draft; `reductionArm_of_memberF`, `reduction_theorem1_floor`, `resumeStep_reductionArmF`, `resumeStep_reductionArmF_runLS`; the witness `p4_floor_active`); landed 2026-12-18 with 15 witness lemmas more (`p4_floor_active_apply` and the 14 helpers of W-A1, §A.5): 35 new audit entries | 11; landed 2026-12-18 (PROVED) with 23 more: `failureStep_inBox_exact` (the rename), `exact_box_refuted_at_F1_v021`, and 21 helpers and witness lemmas (the Part B paragraph, item 4): 34 new audit entries; 2026-12-18, after the Part B proof review, 3 more audit entries: the renamed `f1_inBox_exact_witness` (rider R5) and the witnesses `f1_stepP_perturb`, `f1_xTrialB_inBox` (rider R7) | 9 (the 8 of the first draft; `plainProj_of_qp17`) | 40 (55 with Part A's witness lemmas; 78 with Part B's landing entries; 80 with the two rider R7 witnesses of 2026-12-18) |
| Changed theorems (statement text) | 4 (`resumeStep_widens`, `regime5_combined_count`, `hvenResume_cases`, `resto_shape`) | 31 (`accept_inBox`, `accept_inBox_exact`, `failureStep_inBoxTol` → `failureStep_inBox_exact`, `box_reach_exact`, `xT_inBox`, `accept_inBox_of`, `pipe_xT`, `vOut_plain`, `vOut_plainS`, `vOut_zero`, `v1_accepts_step`, `verdictPipe_xT`, `qsE_pred_none`, `p5_reject`, `prefix_core`, `vOut_zeroStep`, `plain_commit_step`, `zero_step_leaf`, `plain_commit_step_floor_core`, `plain_commit_step_floor`, `plain_commit_move`, `sr2_zero_dichotomy`, `zero_dichotomy_not_converge`, `regime5_not_converge`, the four `major_*_iff`; the B5 witness lemmas `f1_disp`, `f1_judge`, `f1_inBoxTol_witness`; corrected 2026-12-18 after the Part B proof review, rider R5: 32 → 31, `f1_disp` added (its text changed and was not declared) and `f1_g`, `f1_major` moved to the meaning-only row (their text is unchanged)); at the landing (2026-12-18) 36 more statements lose an unused hypothesis (Appendix E.B: 24 `hq : QP_14 O` beyond the 4 above that also drop it, among them `accept_has_step` and Part A's `regime5_combined_count`; the 4 internal `runMajor_box` family; 8 `hεq`), and the new `stepP_inStep` drops `hδ` | 16 re-changed: 7 interim forms (`zero_step_leaf`, `plain_commit_step_floor_core`, `plain_commit_step_floor`, `plain_commit_move`, `sr2_zero_dichotomy`, `zero_dichotomy_not_converge`, `regime5_not_converge`: Part B's interim forms restated again) and 9 **restated by Part C** (rider R1, 2026-12-18; no new interface name): `pipe_xT`, `vOut_plain`, `vOut_plainS`, `vOut_zero`, `v1_accepts_step`, `verdictPipe_xT`, `vOut_zeroStep`, `plain_commit_step` (all in Part B's list) and `major_eqbHandoffZero_iff` (not changed by Part B) | 36 distinct (37 before the R5 correction of 2026-12-18; 36 before rider R1) |
| Changed in meaning only, named in §A/§B | 8 (`sq1_combined_count`, `sq1_combined_bound`, the three `sr2_tail_*`, `extract_hvenCritRun`, the two `sqp_capped_resume_outcome_*`) | 2 (the B5 witness lemmas `f1_g`, `f1_major`: text unchanged, they now read the B5 numbers; reclassified from changed 2026-12-18, rider R5) | 0 | 10 (all 51 in §E) |
| Retired (restated or replaced) | 2 (`resumeStep_reductionArm`, `resumeStep_reductionArm_runLS`; DELETED at the Part A landing, audit entries removed) | 1 (`exact_box_refuted_at_F1` → `exact_box_refuted_at_F1_v021`; DELETED at the Part B landing, audit entry removed), and the renames `failureStep_inBoxTol` → `failureStep_inBox_exact` (old entry removed, new appended) and, 2026-12-18 after the Part B proof review (rider R5), `f1_inBoxTol_witness` → `f1_inBox_exact_witness` (statement unchanged; old entry removed, new appended) | 0 | 3 |
| Relabelled theorems | 10 (`gate_rebase_bound`, `gate_contract`, `gate_widen_iff`, `gate_uniform_iff`, `clamp_gate`, `flCut_gate`, `flCut_gate_eq`, `gate_implies_klvExit` as facts of Eq. (13) alone; `reduction_run_never_widens`, `reduction_theorem1` as the 0.2.1 resume) | 2 (`box_reach_boxTol`, `hFull_le_reach`, superseded) | 0 | 12 |
| New definitions | 4 (`admit`, `floorRebase`, `ReductionArmF`, `Member`) | 7 (`stepP`, `Chg`, `ClampExact`, `xTrialB`, `qsV`, `RS_23`, the interim `PlainProj`) and 4 `Ans` fields; at the landing the helper definition `OutInv` | as C.6 | — |
| Changed definitions | 6 (`resumeState`, `ResumeStep`, `HvenResume`, `CritPrefix`, `HvenCritRun`, `ResW`) | 13 (`mainCtx`, `F1gate`, `f1Ctx`, `verdictPipe`, `Major`, `finish`, `brNF`, `AnsOk`, `BoxConform`, `ConformAt`, `trialVal`, `predVal`, `HonestRL`) and the witness state `f1S1` | as C.6 | — |
| Relabelled definitions | 1 (`ReductionArm`, the 0.2.1 arm) | 3 (`EngineExactBox`, `boxTol`, `runTol`) | 0 | 4 |

By class, the 76 distinct new and changed theorems (77 before the R5 correction of 2026-12-18,
which added `f1_disp` and moved `f1_g`, `f1_major` to meaning-only; 76 before rider R1 added
`major_eqbHandoffZero_iff`): **PROVED-later 63** (64 before the R5 correction); **conditional for
the interim 3** (`plain_commit_step_floor_core`, `plain_commit_step_floor`, `plain_commit_move`:
unconditional statements that, in the Part B tree, carry the undischarged interim [Hyp] `PlainProj` until Part
C replaces it by QP-17; counted separately, rider R2, 2026-12-18; they were among the 66
PROVED-later before); **[C] 10**
(`regime5_combined_count`, `box_reach_exact`, `h_eq_full_reach`, `rgB2_reach`,
`sr2_zero_dichotomy`, `zero_dichotomy_not_converge`, `regime5_not_converge`, `refused_retryable`,
`refused_no_shrink`, `passZero_next_converged`, the last titled a conditional schema). The first
draft's count (41, with [C] 7) omitted the three D4-family schemas, which it did not list as
changed. New rows: **[R] 11** (BX-3′, BX-4′, BX-6, BX-7, BX-8, RS-23, QP-10b, QP-16, QP-17, EL-11,
KM-7) and **[Hyp] 1** (EV-10); the interim [Hyp] `PlainProj` is a named hypothesis of the Part B
landing, not a contract row. Changed rows (all [R]): RS-8, BX-1..BX-5, QP-3, QP-5, **QP-10**
(rider 7: re-pinned with a dated note in `qp-subproblem.md`, as README correction 40 lists; the
first D.4 omitted it), QP-14, EL-1, EL-5, SOC-5, SOC-6, RS-19, EV-8, EQ-5 (→ `EQ_5L`), SO-3, and
FP-6 (its stale trace bound resolved at the final pin, `floating-point.md`); the worklist items
P4-RG-B2 and FP-6, and a new worklist line for BX-8. Part C's 9 new and 7 re-changed theorems,
and its 6 new rows, are expected to change within v0.2.2; Part C is held and will be restated
against the later no-progress code. Part A's 20 sheet theorems (and `member_of_commit_or_resume`
with `hm`) are PROVED at the Part A landing (2026-12-18). Edit-list totals: §E.

Next steps after review: type-check every signature with `sorry` bodies in a scratch file outside
the repository (including the definitional transfer of `HonestRL` and `PlainProj` to the
budget-lifted configuration, §B.1); then Part A, Part B, Part C in that order, each with its
witnesses. The final anchor pass is done (§0.1, pin `af040ad00`).

---

## E. The edit list of the Lean tree (complete by construction; fix round 2026-12-18)

### E.0 How the list was derived

The statement review (2026-12-18) found statements that the first draft's hand-made edit table
missed (A1, A2, B2, B3, B4). This list is derived mechanically instead, at the Lean files of
`54f1caf19` (`proofs/lean/GlobalizationProofs/`), in three passes, and every hit is classified:

1. **First pass, the twelve patterns** the review named: `rebase`, `.pred`, `x + v`, `+ v)`,
   `ResumeStep`, `verdictPipe`, `.xT`, `mainCtx`, `commitState`, `trialVal`, `predVal`,
   `ReductionArm`, over every `Sqp*.lean` file (which includes the witness and model files
   `SqpDriverModel`, `SqpDriverP2Model`, `SqpDriverBoxModel`, `SqpDriverDepth1Model`,
   `SqpDriverSr2Model`, `SqpDriverZeroTolWitness`, `SqpDriverP5Witness2D(Apply)`) and the four
   non-`Sqp` files they import that define or use the funnel re-base (`Funnel`, `FunnelRate`,
   `FunnelVariants`, `FunnelConvergence`). `IpmConformed` also reads `rebase`; it is the
   interior-point model, outside this re-pin, and `rebase` is not edited.
2. **Second pass, the readers of the other definitions the re-pin changes** (the twelve patterns
   do not name them): `resumeState`, `FunnelSt.resume`, the resumed-width formula `hR.toR +`,
   `HvenResume`, `HvenCritRun`, `CritPrefix`, `qs.pred`, `F1gate`, `f1Ctx`, `BoxConform`,
   `ConformAt`, `HonestRL`, `brNF`, the three floor-exit constructors, `socA.p`, `AnsOk`; same
   files. Declarations already met in the first pass are not repeated.
3. **Third pass, the consumers**: every declaration, in any `GlobalizationProofs/*.lean` file,
   whose code (not its comments) names one of the declarations classified changed or retired (58
   names at the fixed point, listed in Appendix E.A), and that neither earlier pass met. Repeated until no new changed name appears:
   the third pass reaches seven changed or retired declarations (the box-chain theorems
   `accept_inBox_of`, `accept_inBox`, `accept_inBox_exact` and `failureStep_inBoxTol`, which the
   first pass met only in their docstrings; the B5 witness lemmas `f1_g` and
   `f1_inBoxTol_witness`; the code of `exact_box_refuted_at_F1`), and with these in the name set
   a further round adds nothing (the 58 names below include them).

Each hit is attributed to the nearest preceding declaration header (`theorem`, `lemma`, `def`,
`structure`, `inductive`, `abbrev`, `instance`); a hit inside a docstring or comment is attributed
to the declaration the docstring precedes (marked `(doc)`), and a module docstring to `(header)`.
Each declaration gets one class: **U** unchanged (the matched object is not changed by the re-pin,
or the declaration only carries a changed relation as a hypothesis and re-runs); **C** changed
(statement or definition text; OLD and NEW are given in §A/§B or in the row's pointer); **M**
changed in meaning only (text unchanged, a definition it reads now has the re-pinned value);
**P** proof-only (statement kept and true, proof text changes); **R** retired. A declaration with
several hits takes the strongest class (R > C > M > P > U). Docstring-only edits are counted
under U and named in the note column. Every row is in Appendix E.A.

### E.1 Totals

| Pass | Hit lines | Declarations (groups) |
|---|---|---|
| First (twelve patterns) | 547 (594 pattern matches) | 240 |
| Second (other changed definitions) | 284 in new declarations (416 in all) | 211 |
| Third (consumers) | 104 | 73 |
| **All** | **935** | **524 groups = 481 declarations + 6 module docstrings (37 docstring groups merged into their declarations)** |

The 481 declarations by class: **unchanged 262** (of which 33 carry a docstring edit or relabel),
**changed 53** (20 definitions, 33 theorems), **meaning-only 51**, **proof-only 112**, **retired 3**
(`resumeStep_reductionArm`, `resumeStep_reductionArm_runLS`, `exact_box_refuted_at_F1`). Restated
statements that no definition change forces (the sheet's own choices, e.g. `box_reach_exact`
dropping `EngineExactBox`, `accept_inBox_exact`) are in §B and counted in D.4; the grep reaches
`accept_inBox_exact` through `accept_inBox_of`. **Corrected 2026-12-18 (Part B proof review, rider
R5):** `f1_g` and `f1_major` were classified changed; their text is unchanged at the landing and
they read the B5 numbers only through `f1S1`, `f1A` and `f1_disp`, so they are meaning-only (the
totals above and their rows in Appendix E.A are reclassified). `f1_disp`, which no pass of E.0
matched, changed in text (its point `bpt 1` became `bpt (1 / 2)`); it is declared in E.2 and
counted in D.4, outside the 481.

### E.2 Every changed or retired declaration, and where its OLD and NEW text is

| Declaration | File:lines (`54f1caf19`) | Part | OLD/NEW given in | In the review? |
|---|---|---|---|---|
| `FunnelSt.admit`, `FunnelParams.floorRebase`, `ReductionArmF`, `Member` | new | A | §A.1 | sheet |
| `resumeState` | SqpDriver:1390-1395 | A | §A.1 | sheet |
| `ResumeStep` (both arms) | Sr2:184-189 | A | §A.1 table | sheet |
| `HvenResume` (both arms; anchors) | Resume:126-137 | A | §A.1 table and constructors | sheet; anchors rider 3 |
| `CritPrefix.r_coh'` | P5:161-162 | A | §A.1 table | sheet |
| `HvenCritRun.r_coh'` | P5Inf:91-92 | A | §A.1 table | A2 |
| `ResW`, `resto_shape` | Sr2:530-534, 561-568 | A | §A.1 table | **no** |
| `resumeStep_widens` | Sr2:2009-2011 | A | §A.4 | sheet |
| `regime5_combined_count` | P5Count:1097-1137 | A | §A.4 | sheet |
| `resumeStep_reductionArm`, `resumeStep_reductionArm_runLS` (retired) | Sr2:1114-1116, 2024-2027 | A | §A.4 | A1 |
| `hvenResume_cases` | Resume:146-148 | A | §A.4 | **no** |
| `mainCtx`, `F1gate`, `f1Ctx` | SqpDriver:1198-1218 | B | §B.1 table | sheet |
| `verdictPipe` (`xT`) | SqpDriver:1283-1284 | B | §B.1 table (signature kept) | sheet, corrected |
| `Major` (failure-step commit L:1783; floor exits L:1793, 1801, 1812) | SqpDriver:1772-1815 | B | §B.1 table | sheet |
| `finish` (`.f1` arm) | Run:242 | B | §B.1 table | B2 |
| `brNF` | Run:93-97 | B | §B.1 table | **no** |
| `major_failureStep_iff`, `major_floorExitRouted_iff`, `major_feasibleFailureExit_iff`, `major_routedRestoration_iff` | Transcription:225-280 | B | §B.1 table | **no** |
| `AnsOk` (F1, main clauses; new BX-8 clause) | SqpDriver:1616-1625 | B | §B.1 table | sheet; BX-8 B3 |
| `BoxConform` | SqpDriverBox:337-342 | B | §B.1 | sheet |
| `ConformAt` | P5:128-135 | B | §B.1 | sheet, corrected B4 |
| `trialVal`, `predVal` | P5Inf:136-144 | B | §B.1 | B3 |
| `HonestRL` | P5Zero:121-122 | B | §B.1 | sheet |
| `xT_inBox`, `accept_inBox_of` | SqpDriverBox:744-771, 1022-1038 | B | §B.4 | **no** (sheet said proof-only) |
| `accept_inBox`, `accept_inBox_exact`, `failureStep_inBoxTol` | SqpDriverBox:1053-1071 | B | §B.4 | sheet |
| `pipe_xT`, `vOut_plain`, `vOut_plainS`, `vOut_zero` | Model:282-299; Depth1Model:71-78; P2Model:197-201 | B | §B.4 | **no** |
| `v1_accepts_step`, `verdictPipe_xT`, `qsE_pred_none` | Cases:49-90 | B | §B.4 | B3 |
| `p5_reject` | P5:418-430 | B | §B.4 | B3 |
| `prefix_core` (`hrej`) | P5Inf:164-193 | B | §B.4 | B3 |
| `vOut_zeroStep`, `plain_commit_step` | P5Zero:144-147, 238-240 | B | §B.4 | B4 |
| `zero_step_leaf` (interim B form) | P5Zero:176-183 | B, then C | §B.4, §C.3 | **no** (as a Part B item) |
| `plain_commit_step_floor_core`, `plain_commit_step_floor`, `plain_commit_move`, `sr2_zero_dichotomy`, `zero_dichotomy_not_converge`, `regime5_not_converge` | P5Zero:280-315, 331-341, 380-384, 453-462, 594-603 | B, then C | §B.4 (`PlainProj`), §C.3 (`h17`) | D3, D4: quarantine note; the other four **no** |
| `f1S1`, `f1_judge`, `f1_inBoxTol_witness` (the B5 witness; the last renamed `f1_inBox_exact_witness` 2026-12-18) | BoxModel:333-477 | B | §B.7 | B5 |
| `f1_disp` (the B5 witness's dispatch point `bpt 1` → `bpt (1 / 2)`; added 2026-12-18, rider R5: its text changed and was not declared) | BoxModel:376-379 | B | §B.7 | **no** |
| `exact_box_refuted_at_F1` (retired) | BoxModel:458-473 | B | §B.6 | sheet |

The review's examples, each found by the passes: `resumeStep_reductionArm` (Sr2:1114) and `_runLS`
(Sr2:2024) R; `sr2_tail_never_widens`, `_of_ref`, `sr2_tail_theorem1` M (re-routed);
`HvenCritRun.r_coh'` (P5Inf:91-92) C; `extract_hvenCritRun` (P5Inf:539) M; the `hRS` helpers
(P5Inf:359-361, P5:1011-1013) inside `prefix_core` (C) and `extract_prefix` (M), proof text;
`d2Z_kind` (Witness2DApply:701-709) P and `p5_w2_zero_tol` (Witness2DApply:786-793) P;
`finish`'s `.f1` arm (Run:242) C; `v1_accepts_step`, `verdictPipe_xT`, `qsE_pred_none`
(Cases:49-90) C; `p5_reject` (P5:418) C; `prefix_core.hrej` (P5Inf:185-193) C; the same hypothesis
inside `extract_hvenCritRun` (P5Inf:620-627) proof text; `trialVal`/`predVal` (P5Inf:136-144) C and
the `let` copy in `extract_prefix` (P5:918-924) proof text; `vOut_zeroStep` (P5Zero:144-147) and
`plain_commit_step` (P5Zero:238-240) C.

### E.3 What the meaning-only and proof-only classes contain

- **Meaning-only (51).** The relations and statements that read a changed definition without
  restating it (and, reclassified 2026-12-18, rider R5, the B5 witness lemmas `f1_g` and
  `f1_major`, whose text is unchanged): the pipeline's readers (`firstV`, `vOut`, `commitState`,
  `f1J`, `F1judged`, `brVerdict`, `restoReq`, `runMajor`, `JudgedFin`, `p5_commit`, `F1v_tau`, `socCtxOf`,
  `srCtxOf`, the four `major_*_iff` of the verdict leaves, `sound_verdict`, `cont_shape`), the
  resume's readers (`restoStep`, `sr2_major_post`, `sr2_major`, `sr2_prefix`, `sr2_unbounded`,
  `sr2_h_tendsto`, the three `sr2_tail_*`, `p4_sr2_major_run`, `p4_lifted`, `p4_prefix_run`,
  `p4_zero_tol`, the two capped outcomes), and the P5 extraction and its applications
  (`TrialConform(N)`, `extract_prefix`, `extract_hvenCritRun`, `sq1_combined_count`,
  `sq1_combined_bound`, `regime5_fStretch_count`, the 2-D and 1-D witnesses' applications).
- **Proof-only (112).** The witnesses that build `AnsOk` (a seventh conjunct; the restated main
  and F1 clauses), unfold `mainCtx` (`predT`), compute a width through `resumeState` (`admit`;
  the floor inactive on every existing run, so every recorded width is unchanged), or read the
  restated `vOut_plain` family; the box chain's `runMajor_box`; the cascade lemmas that unfold
  `brNF`; `accept_has_step` (`hq` unused); `confMap`; `d2Z_kind` and `p5_w2_zero_tol`.

Appendix E.A lists every declaration with its lines, the patterns it matched, its class, its part
and a note.

## Appendix E.A The grep commands and the full hit table

Commands (run in `proofs/lean/GlobalizationProofs` at `54f1caf19`; `F` is the file set of the
first two passes):

```sh
F="Sqp*.lean FunnelRate.lean FunnelVariants.lean FunnelConvergence.lean Funnel.lean"
# first pass: 547 lines
grep -nE 'rebase|\.pred\b|x \+ v|\+ v\)|ResumeStep|verdictPipe|\.xT\b|mainCtx|commitState|trialVal|predVal|ReductionArm' $F
# second pass: 416 lines (284 in declarations the first pass did not meet)
grep -nE 'resumeState|FunnelSt\.resume|hR\.toR \+|HvenResume|HvenCritRun|CritPrefix|qs\.pred|F1gate|f1Ctx|BoxConform|ConformAt|HonestRL|brNF|floorExitRouted|feasibleFailureExit|routedRestoration|socA\.p\b|AnsOk' $F
# third pass: whole-word uses, outside comments, of the 58 changed or retired names, in *.lean
grep -nwE 'AnsOk|BoxConform|ConformAt|CritPrefix|F1gate|HonestRL|HvenCritRun|HvenResume|Major|ResW|ResumeStep|accept_inBox|accept_inBox_exact|accept_inBox_of|brNF|exact_box_refuted_at_F1|f1Ctx|f1S1|f1_g|f1_inBoxTol_witness|f1_judge|f1_major|failureStep_inBoxTol|finish|hvenResume_cases|mainCtx|major_failureStep_iff|major_feasibleFailureExit_iff|major_floorExitRouted_iff|major_routedRestoration_iff|p5_reject|pipe_xT|plain_commit_move|plain_commit_step|plain_commit_step_floor|plain_commit_step_floor_core|predVal|prefix_core|qsE_pred_none|regime5_combined_count|regime5_not_converge|resto_shape|resumeState|resumeStep_reductionArm|resumeStep_reductionArm_runLS|resumeStep_widens|sr2_zero_dichotomy|trialVal|v1_accepts_step|vOut_plain|vOut_plainS|vOut_zero|vOut_zeroStep|verdictPipe|verdictPipe_xT|xT_inBox|zero_dichotomy_not_converge|zero_step_leaf' *.lean
```

The third pass keeps a hit only outside `--` and `/- … -/` comments, only when the name is not the
declaration's own, and only in declarations the first two passes did not meet. Class letters as in
E.0; "Part" is the part whose change touches the declaration (`-`: none). Lines are those of the
declaration's hits in its file at `54f1caf19`.

#### E.A.1 First pass: the twelve patterns

| File | Declaration | Lines (c = docstring/comment) | Matched | Class | Part | Note |
|---|---|---|---|---|---|---|
| SqpCauchyBridge | `sq1_tangential_bridge_package` | 165,176 | `.pred` | U | - | abstract `D.pred` of `CritData` |
| SqpCauchyBridge | `sq1_tangential_bridge_ceil_package` | 238,249,251 | `.pred` | U | - | abstract `D.pred` of `CritData` |
| SqpCauchyBridge | `sq1_trichotomy_tangential` | 277,294 | `.pred` | U | - | abstract `D.pred` of `CritData` |
| SqpCriticality | `Certified` | 230 | `.pred` | U | - | abstract `pred` of the criticality layer |
| SqpCriticality | `fstep_decrease` | 249,253 | `.pred` | U | - | abstract `pred` of the criticality layer |
| SqpCriticality | `fTail_pred_floor_false` | 268 | `.pred` | U | - | abstract `pred` of the criticality layer |
| SqpCriticality | `sq1_accept_radius` | 576,580,634,647,673,675,682 | `.pred` | U | - | abstract `pred` of the criticality layer |
| SqpCriticality | `sq1_trichotomy` | 723,725,735,775,782 | `.pred` | U | - | abstract `pred` of the criticality layer |
| SqpCriticality | `sq1_fTail_liminf` | 905,907,917 | `.pred` | U | - | abstract `pred` of the criticality layer |
| SqpCriticality | `sq1_trichotomy_with_hb` | 982,984,994 | `.pred` | U | - | abstract `pred` of the criticality layer |
| SqpDriver | `judge` | 324 | `.pred` | U | - | generic `JCtx.pred` |
| SqpDriver | `QP_14` | 666,667 | `.pred` | U | C | definition kept; after the re-pin no theorem reads its content (only `qsE_pred_none` did, and it is restated on BX-8); Part C's QP-14 row says the raw `pred` is read on no decision path |
| SqpDriver | `F1gate` | 1199 | `.pred` | C | B | `a.qs.pred` → `a.predF1` (sheet B.1) |
| SqpDriver | `f1Ctx` | 1204 | `.pred` | C | B | `a.qs.pred` → `a.predF1` (sheet B.1) |
| SqpDriver | `mainCtx` | 1217,1218 | `.pred`, `mainCtx` | C | B | `(qsE a).pred` → `a.predT` (sheet B.1) |
| SqpDriver | `firstV` | 1240 | `mainCtx` | M | B | judges `mainCtx`, whose `pred` is now `predT` |
| SqpDriver | `SocGate` | 1256 | `mainCtx` | U | - | reads `mainCtx`'s `hOld`/`hNew` only |
| SqpDriver | `verdictPipe` | 1261,1262,1283,1284 | `+ v)`, `mainCtx`, `verdictPipe`, `x + v` | C | B | `xT` arms: SOC `σ.clamp (sO.x + v)`; main `(qsE a).p.map (xTrialB σ a.zeroed sO.x)` (E.2 note on the signature) |
| SqpDriver | `commitState` | 1305,1307 | `.pred`, `commitState` | M | B | its radius rule reads `ctx.pred`, now `predT` (main) or `predF1` (failure step) |
| SqpDriver | `vOut` | 1584 | `verdictPipe` | M | B | the pipeline's values change (trial point, `pred`) |
| SqpDriver | `AnsOk` | 1623,1624 | `+ v)`, `x + v` | C | B | F1 and main clauses restated; new BX-8 clause (E.2) |
| SqpDriver | `Major` | 1759,1783,1793,1801,1812,1860,1869,1870,1882,1890,1894 | `+ v)`, `.pred`, `.xT`, `commitState`, `x + v` | C | B | L:1783 failure-step commit → clamp; L:1793, 1801, 1812 floor-exit `pred` → `predFl`; L:1759 (E2 candidate, already a clamp) unchanged; L:1860, 1869 (`ctx.pred`) and L:1870, 1882, 1890 (`xT`) change in meaning; L:1894 unchanged |
| SqpDriverBox | `BoxSig (doc)` | 79c,97c | `+ v)`, `x + v` | U | B | docstring: "the driver commits `x + v`" is the 0.2.1 reading; relabelled "at `907091f84`" (B.6) |
| SqpDriverBox | `QP_3 (doc)` | 239c | `x + v` | U | B | docstring: "the driver commits `x + v`" is the 0.2.1 reading; relabelled "at `907091f84`" (B.6) |
| SqpDriverBox | `BoxConform` | 341 | `+ v)`, `x + v` | C | B | `b2out` added; `sr` restated on `xTrialB` (sheet B.1) |
| SqpDriverBox | `step_lands (doc)` | 382c | `+ v)`, `x + v` | U | B | docstring: "the driver commits `x + v`" is the 0.2.1 reading; relabelled "at `907091f84`" (B.6) |
| SqpDriverBox | `step_lands` | 384,388 | `+ v)`, `x + v` | U | B | a fact about `x + v`; after the re-pin consumed only by the unchanged `f1_inBoxTol` |
| SqpDriverBox | `BrPath` | 623 | `.xT` | U | - | `.acc` reads `xT` generically |
| SqpDriverBox | `xT_inBox` | 747,749 | `+ v)`, `.xT`, `x + v` | C | B | NOT in the review: false "whatever the pre-state" once a zeroing commits `x`; gains the pre-state box (E.2) |
| SqpDriverBox | `f1_inBoxTol` | 775 | `+ v)`, `x + v` | U | B | still true of `x + v`; no longer consumed by `runMajor_box` or the failure-step theorem |
| SqpDriverBox | `runMajor_box` | 970,999,1004,1015 | `.xT`, `commitState` | P | B | statement kept; `.f1` case uses the clamp, `.acc/.x2/.x3` the restated `xT_inBox`; `hq`, `hηε` kept |
| SqpDriverBox | `accept_inBox (doc)` | 1044c | `x + v` | U | B | docstring: "the driver commits `x + v`" is the 0.2.1 reading; relabelled "at `907091f84`" (B.6) |
| SqpDriverBoxModel | `majorBox_of (doc)` | 81c | `+ v)`, `x + v` | U | B | FP-6 note on `fl(x + v)`, relabelled "at `907091f84`" |
| SqpDriverBoxModel | `majorBox_acc` | 157,160 | `.xT`, `commitState` | U | - | constructor lemmas, generic |
| SqpDriverBoxModel | `bxO` | 275,279 | `.pred` | U | - | the witness family's QP-14 (raw `pred`) is kept |
| SqpDriverBoxModel | `f1S1` | 422 | `commitState` | C | B | witness state rebuilt on the B5 numbers (commit at the clamp) |
| SqpDriverBoxModel | `exact_box_refuted_at_F1 (doc)` | 450c | `x + v` | R | B | restated as `exact_box_refuted_at_F1_v021` (sheet B.6) |
| SqpDriverBoxModel | `bx_evT` | 601 | `+ v)`, `x + v` | U | B | a fact about `x + v`; the AnsOk proofs convert it (the run's steps do not clamp) |
| SqpDriverBoxModel | `bx_judge0` | 649,652 | `mainCtx` | P | B | unfold `mainCtx` (now `predT`); witness `predT :=` the recorded `pred` |
| SqpDriverBoxModel | `bx_judge1` | 712,716 | `mainCtx` | P | B | unfold `mainCtx` (now `predT`); witness `predT :=` the recorded `pred` |
| SqpDriverBoxModel | `bxS2` | 740 | `commitState` | U | - | state definitions; the commit points are explicit and in the box |
| SqpDriverBoxModel | `bx_S2` | 778 | `commitState` | P | B | computes through `commitState` (reads `ctx.pred`); re-run |
| SqpDriverBoxModel | `bx_judge3` | 913,916 | `mainCtx` | P | B | unfold `mainCtx` (now `predT`); witness `predT :=` the recorded `pred` |
| SqpDriverBoxModel | `bxS4` | 923 | `commitState` | U | - | state definitions; the commit points are explicit and in the box |
| SqpDriverBoxModel | `bx_S4` | 975 | `commitState` | P | B | computes through `commitState` (reads `ctx.pred`); re-run |
| SqpDriverCases | `judge_accepts_fin` | 40 | `.pred` | U | - | generic `c.pred` |
| SqpDriverCases | `v1_accepts_step` | 49,62 | `.pred`, `mainCtx` | C | B | hypothesis on `predT` (B3) |
| SqpDriverCases | `verdictPipe_xT` | 65,66,67,68,69,70,72,73,74,75,78,79 | `.pred`, `.xT`, `verdictPipe` | C | B | hypothesis on `predT` (B3) |
| SqpDriverCases | `qsE_pred_none` | 87 | `.pred` | C | B | restated on BX-8; drops `hq` (B3) |
| SqpDriverCases | `accept_has_step (doc)` | 100c | `.xT` | P | B | docstring: the obligation is now BX-8, not QP-14 |
| SqpDriverCases | `accept_has_step` | 110,111 | `.xT`, `verdictPipe` | P | B | `hq` becomes unused (this round: renamed `_hq`, statement text kept); **dropped as unused (2026-12-18)** at the Part B landing, with the chain of Appendix E.B; reads BX-8 through `qsE_pred_none` |
| SqpDriverCases | `sound_nf` | 169 | `.pred` | P | B | proof text `a.qs.pred` → `a.predFl` |
| SqpDriverCases | `sound_verdict` | 225,231,239 | `.pred`, `.xT` | M | B | reads `ctx.pred` (`predT`) and the X2/X3 candidate `xT` |
| SqpDriverDepth1 | `SO_3 (doc)` | 60c | `+ v)`, `x + v` | U | B | FP-6/`BoxConform` docstrings; the `fl(x + v)` note relabelled "at `907091f84`" |
| SqpDriverDepth1Model | `vOut_plainS (doc)` | 55c | `+ v)`, `x + v` | U | B | FP-6 note relabelled |
| SqpDriverDepth1Model | `vOut_plainS` | 74,76,78,86 | `+ v)`, `.xT`, `mainCtx`, `x + v` | C | B | NOT in the review: `xT` conjunct → `xTrialB` (E.2) |
| SqpDriverDepth1Model | `wO` | 169,173 | `.pred` | U | - | witness QP-14 kept |
| SqpDriverDepth1Model | `w_judge` | 285,288 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverDepth1Model | `w1` | 337 | `commitState` | U | - | state definitions |
| SqpDriverFrames | `PFrame (doc)` | 9c | `commitState` | U | - | docstring lists `commitState`/`resumeState` |
| SqpDriverInvariants | `verdictPipe_full` | 245,246 | `verdictPipe` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `F1v_tau` | 255 | `mainCtx` | M | B | contexts carry `predT` |
| SqpDriverInvariants | `socCtxOf` | 278 | `mainCtx` | M | B | contexts carry `predT` |
| SqpDriverInvariants | `srCtxOf` | 282 | `mainCtx` | M | B | contexts carry `predT` |
| SqpDriverInvariants | `jsOf (doc)` | 284c | `verdictPipe` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `pipe_F` | 313 | `verdictPipe` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `pipe_v` | 318 | `verdictPipe` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `pipe_ctx` | 321,323 | `mainCtx`, `verdictPipe` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `vOut_width` | 348,349,350 | `verdictPipe` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `vOut_full` | 506 | `verdictPipe` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `mirror_step` | 551,552,553,581,582,583 | `commitState` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverModel | ``se1_request_or_floorExit` (doc)` | 68c | `.pred` | U | - | docstring |
| SqpDriverModel | `cmO` | 166,168 | `.pred` | U | - | witness QP-14 kept |
| SqpDriverModel | `cmS2` | 232 | `commitState` | U | - | state definitions |
| SqpDriverModel | `pipe_rc` | 274 | `verdictPipe` | U | - | rfl lemmas, unchanged fields |
| SqpDriverModel | `pipe_soc` | 277 | `verdictPipe` | U | - | rfl lemmas, unchanged fields |
| SqpDriverModel | `pipe_sr` | 280 | `verdictPipe` | U | - | rfl lemmas, unchanged fields |
| SqpDriverModel | `pipe_xT` | 282,284,285 | `+ v)`, `.xT`, `verdictPipe`, `x + v` | C | B | NOT in the review: the rfl lemma restates `xT` (E.2) |
| SqpDriverModel | `vOut_plain` | 292,294,296,298,299,308 | `+ v)`, `.xT`, `mainCtx`, `x + v` | C | B | NOT in the review: `xT` conjunct → `xTrialB` (E.2) |
| SqpDriverModel | `cm_judge0` | 349,352 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverModel | `cm_evT` | 379 | `+ v)`, `x + v` | U | B | a fact about `x + v` on `cmSig` (`clamp = id`); the AnsOk proofs convert it |
| SqpDriverModel | `cm_judge1` | 449,453 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverModel | `cm_S2` | 502 | `commitState` | P | B | computes through `commitState` |
| SqpDriverP2Model | `evT_of` | 188 | `+ v)`, `x + v` | U | B | a fact about `x + v` on `cmSig`; the AnsOk proofs convert it |
| SqpDriverP2Model | `vOut_zero` | 201 | `+ v)`, `.xT`, `x + v` | C | B | NOT in the review: `xT` conjunct → `xTrialB` (E.2) |
| SqpDriverP2Model | `cmT_judge0` | 416,419 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverP2Model | `cmT_judgeF` | 512,516 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverP2Model | `cmU_judge0` | 635,638 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverP2Model | `cmU_judgeX` | 697,701 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverP2Model | `cmZE2` | 891 | `commitState` | U | - | state definitions; on `cmSig` `xTrialB σ false x v = x + v` by `rfl` |
| SqpDriverP2Model | `cm_eqbZ1` | 910 | `.xT` | P | B | read the restated `vOut_zero` |
| SqpDriverP2Model | `cmS_judge0` | 998,1001 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverP2Model | `cmS_judge1` | 1053,1057 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverP2Model | `cm_judge3` | 1243,1246 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverP2Model | `cmS4` | 1254 | `commitState` | U | - | state definitions; on `cmSig` `xTrialB σ false x v = x + v` by `rfl` |
| SqpDriverP2Model | `cm_S4` | 1300 | `commitState` | P | B | computes through `commitState` |
| SqpDriverP5 | `TrialMap.toCrit` | 101 | `.pred` | U | - | generic in `pred`/`xT`/`commitState`/leaf names |
| SqpDriverP5 | `JudgedFin` | 112 | `.pred` | M | B | `ctx.pred` is `predT` |
| SqpDriverP5 | `ConformAt` | 132,134 | `.pred`, `x + v` | C | B | REJECT_SHRINK clause on `xTrialB` and `predT` (B4; corrects the sheet's clamp form) |
| SqpDriverP5 | `CritPrefix` | 162 | `rebase` | C | A | `r_coh'` → `floorRebase` (sheet A.1) |
| SqpDriverP5 | `acc_shape` | 257,258 | `.xT`, `commitState` | U | - | generic in `pred`/`xT`/`commitState`/leaf names |
| SqpDriverP5 | `p5_commit` | 301,302,304,366,381,386 | `.pred`, `commitState` | M | B | `ctx.pred` is `predT`; statement text unchanged |
| SqpDriverP5 | `judge_reject_tests` | 405 | `.pred` | U | - | generic in `pred`/`xT`/`commitState`/leaf names |
| SqpDriverP5 | `p5_reject` | 424,425,426,465,466,470,479,492,495,500,506 | `.pred`, `mainCtx`, `verdictPipe` | C | B | conclusion on `predT` and `qsV` (B3) |
| SqpDriverP5 | `radInv_major` | 594,598 | `commitState` | U | - | generic in `pred`/`xT`/`commitState`/leaf names |
| SqpDriverP5 | `extract_prefix` | 810,816,817,818,919,922,923,924,929,949,951,952,954,957,959,960,962,987,988,1011,1012,1018,1020,1023,1076,1078,1083 | `.pred`, `ResumeStep`, `predVal`, `rebase`, `trialVal` | M | A,B | meaning: `CritPrefix`, `ResumeStep`, `TrialConformN` changed; proof: `hrej` (P5:813-828) on `predT`, the let-copy `trialVal`/`predVal` (P5:918-924), `hRS` (P5:1011-1013) on `floorRebase` |
| SqpDriverP5Count | `accept_pt` | 258,260,278,292,306,313,315 | `.pred` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `ladder_pt` | 327,329,331,343,344,365 | `.pred` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `sq1_fStretch_count` | 461,463,465,501 | `.pred` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `sq1_combined_count` | 640,642,644,674,675,695,756,759,764 | `.pred` | M | A | `CritPrefix.r_coh'` floored; docstrings (sheet A.4, rider 2) |
| SqpDriverP5Count | `sq1_combined_bound` | 872,874,876 | `.pred` | M | A | `CritPrefix.r_coh'` floored; docstrings (sheet A.4, rider 2) |
| SqpDriverP5Count | `regime5_fStretch_count` | 994,996,998 | `.pred` | M | A,B | applies `extract_prefix`; `T.pred` is the projected `pred` |
| SqpDriverP5Count | `regime5_combined_count` | 1122,1124,1126 | `.pred` | C | A | sheet A.4 (one hypothesis weakened) |
| SqpDriverP5Inf | `HvenCritRun` | 92 | `rebase` | C | A | A2: `r_coh'` → `floorRebase` |
| SqpDriverP5Inf | `trialVal` | 137 | `trialVal` | C | B | B3: `xTrialB`; gains `cfg` for `qsV` |
| SqpDriverP5Inf | `predVal` | 142,143,144 | `.pred`, `predVal` | C | B | B3: reject arm `predT` |
| SqpDriverP5Inf | `confMap` | 155,156 | `predVal`, `trialVal` | P | B | passes `cfg` to `trialVal` |
| SqpDriverP5Inf | `prefix_core` | 170,172,175,184,188,189,190,309,311,312,314,317,319,320,322,335,336,359,360,366,368,371,424,426,431 | `.pred`, `ResumeStep`, `predVal`, `rebase`, `trialVal` | C | B | B3: hypothesis `hrej` on `predT`/`qsV`; proof: `hRS` (P5Inf:359-361) on `floorRebase` |
| SqpDriverP5Inf | `extract_hvenCritRun` | 625,626,627 | `.pred` | M | A,B | A2: meaning (`HvenCritRun`, `TrialConform`); proof: `hrej` (P5Inf:620-631) on `predT`, the `r_coh'` transfer (P5Inf:732-739) |
| SqpDriverP5Inf | `sq1_trichotomy_tail` | 809,811,821,862,869 | `.pred` | U | - | abstract `D.pred` |
| SqpDriverP5Witness2D | `d2O` | 288,291 | `.pred` | U | - | witness QP-14 / state definitions on `d2Sig` (`clamp = id`) / abstract `pred` |
| SqpDriverP5Witness2D | `d2S` | 349 | `commitState` | U | - | witness QP-14 / state definitions on `d2Sig` (`clamp = id`) / abstract `pred` |
| SqpDriverP5Witness2D | `d2_judge` | 509,531 | `.pred`, `mainCtx` | P | B | unfold `mainCtx`/`ConformAt` (`predT`, `xTrialB`); prove the restated `AnsOk` |
| SqpDriverP5Witness2D | `d2_next` | 564,569 | `.pred`, `commitState` | P | B | unfold `mainCtx`/`ConformAt` (`predT`, `xTrialB`); prove the restated `AnsOk` |
| SqpDriverP5Witness2D | `d2S_succ_eq` | 611 | `commitState` | U | - | witness QP-14 / state definitions on `d2Sig` (`clamp = id`) / abstract `pred` |
| SqpDriverP5Witness2D | `d2_conformAt` | 866 | `.pred` | P | B | unfold `mainCtx`/`ConformAt` (`predT`, `xTrialB`); prove the restated `AnsOk` |
| SqpDriverP5Witness2D | `d2E_L3` | 928 | `.pred` | U | - | witness QP-14 / state definitions on `d2Sig` (`clamp = id`) / abstract `pred` |
| SqpDriverP5Witness2D | `d2E_L3hi` | 933 | `.pred` | U | - | witness QP-14 / state definitions on `d2Sig` (`clamp = id`) / abstract `pred` |
| SqpDriverP5Witness2D | `d2E_L7f` | 937 | `.pred` | U | - | witness QP-14 / state definitions on `d2Sig` (`clamp = id`) / abstract `pred` |
| SqpDriverP5Witness2D | `d2E_switch` | 959 | `.pred` | U | - | witness QP-14 / state definitions on `d2Sig` (`clamp = id`) / abstract `pred` |
| SqpDriverP5Witness2DApply | `d2E_rows_on` | 329,331,333 | `.pred` | U | - | abstract `pred` |
| SqpDriverP5Witness2DApply | `d2Z_kind` | 697,709 | `.pred`, `rebase` | P | A | A2: unfolds `rebase` on `r_coh'` (Witness2DApply:701-711) |
| SqpDriverP5Witness2DApply | `p5_w2_zero_tol` | 793 | `rebase` | P | A | A2: unfolds `rebase` on `r_coh'` (Witness2DApply:786-793; the review attributed these lines to `d2Z_kind`) |
| SqpDriverP5Zero | `vOut_zeroStep` | 147,164,167 | `+ v)`, `.xT`, `verdictPipe`, `x + v` | C | B | B4: `xT` conjunct → `xTrialB`, restated IN Part B |
| SqpDriverP5Zero | `zero_step_leaf` | 183,216 | `commitState`, `x + v` | C | B | NOT in the review: its commit conjunct `s'.x = x + v` is false once Part B changes `xT`; interim Part B form (Part C restates it again) |
| SqpDriverP5Zero | `plain_commit_step` | 240,265,268,269,276 | `+ v)`, `.xT`, `commitState`, `x + v` | C | B | B4: `s'.x = xTrialB …`, restated IN Part B |
| SqpDriverRadiusBook | `book_step` | 330,369 | `commitState` | U | - | leaf names / `commitState` bookkeeping fields |
| SqpDriverRollback | `pipe_zero` | 235,236,237,242 | `verdictPipe` | U | - | pipeline funnel field / leaf names |
| SqpDriverRun | `Br (doc)` | 23c | `commitState` | U | - | docstring names `commitState` |
| SqpDriverRun | `brNF` | 94 | `.pred` | C | B | NOT in the review: `a.qs.pred` → `a.predFl` (must match `Major.floorExitRouted`) |
| SqpDriverRun | `brVerdict` | 120,124 | `.pred`, `.xT` | M | B | `ctx.pred` is `predT`; `xT` is the projected trial |
| SqpDriverRun | `candE` | 186 | `+ v)`, `x + v` | U | - | already a clamp |
| SqpDriverRun | `finish` | 242,271 | `+ v)`, `commitState`, `x + v` | C | B | `.f1` arm commit point → `σ.clamp ((dispS cfg s a).x + v)` (B2); `.acc` arm unchanged |
| SqpDriverRun | `restoReq` | 290,292 | `.xT` | M | B | X2/X3 candidate `xT` is now the projected (or zeroed) trial, as the code offers `mj.x_trial` (S:12346, 12381-12384) |
| SqpDriverSr2 | `(header)` | 23c | `ResumeStep` | U | A | docstrings naming the retired or floored forms |
| SqpDriverSr2 | `Pt (doc)` | 113c | `ReductionArm` | U | A | docstrings naming the retired or floored forms |
| SqpDriverSr2 | `ResumeStep` | 184,186,189 | `ResumeStep`, `rebase` | C | A | both arms `floorRebase` (sheet A.1) |
| SqpDriverSr2 | `judge_accept_cases` | 273,279 | `.pred` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `pipe_accept` | 292,293,294,296,297,305,310,321,323,325,347 | `mainCtx`, `verdictPipe` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `pipe_retract` | 353,354,357 | `verdictPipe` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `pipe_ctx_old` | 364 | `verdictPipe` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `pipe_tau_of_ne` | 368,369 | `verdictPipe` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `BrQ` | 397 | `.xT` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `ComW (doc)` | 536c | `commitState` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `ComW` | 542 | `commitState` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `cont_shape` | 668,678 | `.xT` | M | A,B | reads `ResW`; X2/X3 candidates are the projected trial |
| SqpDriverSr2 | `sr2_major_post (doc)` | 978c | `ResumeStep` | U | A | docstrings naming the retired or floored forms |
| SqpDriverSr2 | `sr2_major_post` | 991,1019,1022,1024,1045 | `ResumeStep`, `commitState`, `rebase` | M | A | `ResumeStep` floored; proof (Sr2:1019-1024) unfolds `rebase` → `floorRebase` |
| SqpDriverSr2 | `sr2_major` | 1063 | `ResumeStep` | M | A | conclude or read `ResumeStep` (floored) |
| SqpDriverSr2 | `hnn_step` | 1107,1110 | `commitState` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `resumeStep_reductionArm (doc)` | 1112c | `ReductionArm` | U | A | docstrings naming the retired or floored forms |
| SqpDriverSr2 | `resumeStep_reductionArm` | 1115,1116 | `ReductionArm`, `ResumeStep` | R | A | A1: false at af040ad00; replaced by the `F` forms |
| SqpDriverSr2 | `rollback_undo` | 1260 | `commitState` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `undo_pair` | 1311,1313,1314 | `commitState` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `sr2_prefix` | 1407,1433 | `ResumeStep` | M | A | conclude or read `ResumeStep` (floored) |
| SqpDriverSr2 | `sr2_unbounded` | 1712,1766 | `ResumeStep` | M | A | conclude or read `ResumeStep` (floored) |
| SqpDriverSr2 | `sr2_h_tendsto` | 1989 | `ResumeStep` | M | A | conclude or read `ResumeStep` (floored) |
| SqpDriverSr2 | `resumeStep_widens (doc)` | 2004c | `rebase` | U | A | docstrings naming the retired or floored forms |
| SqpDriverSr2 | `resumeStep_widens` | 2010,2014,2017 | `ResumeStep`, `rebase` | C | A | sheet A.4 |
| SqpDriverSr2 | `resumeStep_reductionArm_runLS (doc)` | 2020c,2022c | `ReductionArm` | U | A | docstrings naming the retired or floored forms |
| SqpDriverSr2 | `resumeStep_reductionArm_runLS` | 2025,2027 | `ReductionArm`, `ResumeStep` | R | A | A1: false at af040ad00; replaced by the `F` forms |
| SqpDriverSr2 | `sr2_tail_never_widens` | 2041 | `ResumeStep` | M | A | A1: `ResumeStep` floored; re-routed through `resumeStep_reductionArmF_runLS`, `reduction_run_never_widens_floor`, `reduction_theorem1_floor` |
| SqpDriverSr2 | `sr2_tail_never_widens_of_ref` | 2062 | `ResumeStep` | M | A | A1: `ResumeStep` floored; re-routed through `resumeStep_reductionArmF_runLS`, `reduction_run_never_widens_floor`, `reduction_theorem1_floor` |
| SqpDriverSr2 | `sr2_tail_theorem1` | 2076 | `ResumeStep` | M | A | A1: `ResumeStep` floored; re-routed through `resumeStep_reductionArmF_runLS`, `reduction_run_never_widens_floor`, `reduction_theorem1_floor` |
| SqpDriverSr2Model | `majorAns_accept` | 95,100 | `.xT`, `commitState` | U | - | generic, or state definitions |
| SqpDriverSr2Model | `vOut_ctx_plain` | 200 | `mainCtx` | U | - | generic, or state definitions |
| SqpDriverSr2Model | `p4_sr2_major_run` | 461,464 | `ResumeStep` | M | A | `ResumeStep` floored (inactive at the P2 resumes) |
| SqpDriverSr2Model | `p4_prefix_run` | 495,501 | `ReductionArm`, `ResumeStep` | M | A | NOT in the review: applies the retired `resumeStep_reductionArm`; statement kept (true: the floor is inactive at `h_r = ¼ ≤ τ`), proof through `resumeStep_reductionArmF` and `reductionArm_of_memberF` |
| SqpDriverSr2Model | `wd_judge0` | 704,707 | `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverSr2Model | `wdS1` | 714 | `commitState` | U | - | generic, or state definitions |
| SqpDriverSr2Model | `wd_S1` | 756 | `commitState` | P | B | compute through `commitState` |
| SqpDriverSr2Model | `wdS2` | 800 | `commitState` | U | - | generic, or state definitions |
| SqpDriverSr2Model | `wd_S2` | 838 | `commitState` | P | B | compute through `commitState` |
| SqpDriverSr2Model | `lfS` | 1055 | `commitState` | U | - | generic, or state definitions |
| SqpDriverSr2Model | `judge_acceptH` | 1102 | `.pred` | U | - | generic, or state definitions |
| SqpDriverSr2Model | `lf_judge` | 1186,1201 | `.pred`, `mainCtx` | P | B | unfold `mainCtx` |
| SqpDriverSr2Model | `lf_next` | 1222,1227 | `.pred`, `commitState` | P | B | unfold `mainCtx` |
| SqpDriverSr2Model | `p4_lifted` | 1385 | `ResumeStep` | M | A | `ResumeStep` floored (inactive at the P2 resumes) |
| SqpDriverStay | `commitState_eqb` | 528,529,530 | `commitState` | U | - | basis field / `AnsOk` carried / `brNF` only as a non-`z0` branch |
| SqpDriverStay | `eqb_on_step` | 576,608 | `commitState` | U | - | basis field / `AnsOk` carried / `brNF` only as a non-`z0` branch |
| SqpDriverTranscription | `major_failureStep_iff` | 231 | `commitState` | C | B | NOT in the review: commit point → clamp |
| SqpDriverTranscription | `major_floorExitRouted_iff` | 247 | `.pred` | C | B | NOT in the review: `a.qs.pred` → `a.predFl` |
| SqpDriverTranscription | `major_feasibleFailureExit_iff` | 259 | `.pred` | C | B | NOT in the review: `a.qs.pred` → `a.predFl` |
| SqpDriverTranscription | `major_routedRestoration_iff` | 274 | `.pred` | C | B | NOT in the review: `a.qs.pred` → `a.predFl` |
| SqpDriverTranscription | `major_floorExitReject_iff` | 340 | `.pred` | M | B | `ctx.pred` is `predT`; `xT` is the projected trial |
| SqpDriverTranscription | `major_floorRestoration_iff` | 353,354 | `.pred`, `.xT` | M | B | `ctx.pred` is `predT`; `xT` is the projected trial |
| SqpDriverTranscription | `major_restoreVerdict_iff` | 370 | `.xT` | M | B | `ctx.pred` is `predT`; `xT` is the projected trial |
| SqpDriverTranscription | `major_accept_iff` | 385,390 | `.xT`, `commitState` | M | B | `ctx.pred` is `predT`; `xT` is the projected trial |
| SqpDriverZeroTolWitness | `zS` | 302 | `commitState` | U | - | state definitions / generic |
| SqpDriverZeroTolWitness | `judge_acceptF` | 330 | `.pred` | U | - | state definitions / generic |
| SqpDriverZeroTolWitness | `z_judge` | 404,421 | `.pred`, `mainCtx` | P | B | unfold `mainCtx`/`ConformAt`; prove the restated `AnsOk`; read the restated `vOut_plain` |
| SqpDriverZeroTolWitness | `z_next` | 449,454 | `.pred`, `commitState` | P | B | unfold `mainCtx`/`ConformAt`; prove the restated `AnsOk`; read the restated `vOut_plain` |
| SqpDriverZeroTolWitness | `zS_succ_eq` | 489 | `commitState` | U | - | state definitions / generic |
| SqpDriverZeroTolWitness | `p4_zero_tol` | 644 | `ResumeStep` | M | A,B | `ResumeStep`/`CritPrefix`/`TrialConformN` changed; re-run |
| SqpDriverZeroTolWitness | `z_trialConform` | 746 | `.pred` | P | B | unfold `mainCtx`/`ConformAt`; prove the restated `AnsOk`; read the restated `vOut_plain` |
| SqpQuadratic | `PredData.toLS` | 98 | `.pred` | U | - | abstract `PredData.pred` |
| SqpQuadratic | `PredData.Quadratic` | 106 | `.pred` | U | - | abstract `PredData.pred` |
| SqpQuadratic | `toLS_quadratic` | 113 | `.pred` | U | - | abstract `PredData.pred` |
| SqpQuadratic | `CodeSwitching` | 119 | `.pred` | U | - | abstract `PredData.pred` |
| SqpQuadratic | `CodeArmijo` | 124 | `.pred` | U | - | abstract `PredData.pred` |
| SqpQuadratic | `sqp_klv_cert` | 225,226,228 | `.pred` | U | - | abstract `PredData.pred` |
| SqpResume | `HvenResume` | 131,137 | `rebase` | C | A | both arms `floorRebase`; anchors re-pinned (rider 3) |
| SqpResume | `ReductionArm` | 142,143 | `ReductionArm`, `rebase` | U | A | kept for the historical statements (sheet A.1); docstring: "the 0.2.1 resume" |
| SqpResume | `hvenResume_cases` | 148 | `ReductionArm`, `rebase` | C | A | NOT in the review: its conclusion reads `ReductionArm` and `rebase`; false once `HvenResume` is floored |
| SqpResume | `gate_rebase_bound` | 165,166,167,169 | `rebase` | U | A | relabelled: facts of Eq. (13) alone (sheet D.4) |
| SqpResume | `gate_contract` | 178,182,183 | `rebase` | U | A | relabelled: facts of Eq. (13) alone (sheet D.4) |
| SqpResume | `gate_widen_iff (doc)` | 192c | `rebase` | U | A | relabelled: facts of Eq. (13) alone (sheet D.4) |
| SqpResume | `gate_widen_iff` | 194,197,200 | `rebase` | U | A | relabelled: facts of Eq. (13) alone (sheet D.4) |
| SqpResume | `gate_uniform_iff` | 206,212,217 | `rebase` | U | A | relabelled: facts of Eq. (13) alone (sheet D.4) |
| SqpResume | `clamp_gate` | 230,234,235 | `rebase` | U | A | relabelled: a fact of Eq. (13) alone (rider 3) |
| SqpResume | `reduction_theorem1` | 285 | `ReductionArm` | U | A | relabelled: the 0.2.1 (Eq. (13)) resume; the floored form is `reduction_theorem1_floor` |
| SqpResumeClamped | `(header)` | 41c | `rebase` | U | A | docstrings: "the shipped unclamped re-base" → the 0.2.1 re-base; the shipped one is floored |
| SqpResumeClamped | `clampRebase_cap (doc)` | 121c | `rebase` | U | A | docstrings: "the shipped unclamped re-base" → the 0.2.1 re-base; the shipped one is floored |
| SqpResumeClamped | `clampRebase_cap` | 124,136,139 | `rebase` | U | - | Eq. (13) vs clamp |
| SqpResumeClamped | `clamped_run_width_mono (doc)` | 163c | `rebase` | U | A | docstrings: "the shipped unclamped re-base" → the 0.2.1 re-base; the shipped one is floored |
| SqpResumeClamped | `reduction_run_never_widens` | 210 | `ReductionArm` | U | A | relabelled: the 0.2.1 resume (sheet D.4) |
| SqpSignature | `judge` | 87,88,91 | `.pred` | U | - | the signature layer's own `pred` |
| SqpSignature | `judge_eq_restore_iff` | 99,106,108,117 | `.pred` | U | - | the signature layer's own `pred` |
| SqpSignature | `restore_needs_signature` | 141 | `.pred` | U | - | the signature layer's own `pred` |
| SqpSignature | `verdict_count_independent` | 161,162 | `.pred` | U | - | the signature layer's own `pred` |
| FunnelRate | `rebase` | 102 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelRate | `rebase_widens` | 106,107,108,109 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelRate | `rebase_le_iff` | 116,117 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelRate | `rebase_member` | 123,124 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelRate | `rebase_feasibility_arm` | 129,130,131,132 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelRate | `clamp_member_iff` | 183,184,185 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelRate | `klvExit` | 195,201,203,204 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelRate | `ipmExit` | 211,212,213 | `rebase` | U | A | Eq. (13) and KLV facts; `rebase` is not edited (`IpmConformed` reads it); `floorRebase` is added beside it |
| FunnelVariants | `candResume_rebase_counterexample` | 241,242,243,244,245,246,247,248 | `rebase` | U | - | a hypothetical rule, not hven's |
| FunnelConvergence | `klvResume_contractive` | 405 | `rebase` | U | - | abstract KLV resume |

#### E.A.2 Second pass: the readers of the other changed definitions

| File | Declaration | Lines (c = docstring/comment) | Matched | Class | Part | Note |
|---|---|---|---|---|---|---|
| SqpDriver | `Radius (doc)` | 31c | `AnsOk` | U | - | docstring names `AnsOk` only; the `AnsOk (doc)` gains a sentence on the BX-8 clause |
| SqpDriver | `EV_2 (doc)` | 650c | `AnsOk` | U | - | docstring names `AnsOk` only; the `AnsOk (doc)` gains a sentence on the BX-8 clause |
| SqpDriver | `Leaf` | 830,831,832 | `feasibleFailureExit`, `floorExitRouted`, `routedRestoration` | U | - | leaf names only |
| SqpDriver | `Leaf.label` | 855,856,857 | `feasibleFailureExit`, `floorExitRouted`, `routedRestoration` | U | - | leaf names only |
| SqpDriver | `Leaf.resumes` | 870 | `routedRestoration` | U | - | leaf names only |
| SqpDriver | `Ans (doc)` | 909c | `AnsOk` | U | - | docstring names `AnsOk` only; the `AnsOk (doc)` gains a sentence on the BX-8 clause |
| SqpDriver | `seedState` | 1008 | `FunnelSt.resume` | U | A | the warm ingest and the watchdog revert keep the bare `resume` (F26) |
| SqpDriver | `watchState` | 1034 | `FunnelSt.resume` | U | A | the warm ingest and the watchdog revert keep the bare `resume` (F26) |
| SqpDriver | `dispatchState (doc)` | 1081c | `AnsOk` | U | - | docstring names `AnsOk` only; the `AnsOk (doc)` gains a sentence on the BX-8 clause |
| SqpDriver | `resumeState` | 1390,1392 | `FunnelSt.resume`, `resumeState` | C | A | funnel field `admit h_r ∘ resume h_r` (sheet A.1) |
| SqpDriver | `restoStep` | 1463,1466 | `resumeState` | M | A | calls `resumeState` |
| SqpDriver | `f1J` | 1536 | `f1Ctx` | M | B | judges `f1Ctx` (pred `predF1`) |
| SqpDriver | `F1judged` | 1540 | `F1gate` | M | B | reads `F1gate` (pred `predF1`) |
| SqpDriver | `shrinkState` | 1605 | `AnsOk` | U | - | hit is in a comment-free `AnsOk` section header only |
| SqpDriver | `AnsOk (doc)` | 1609c | `AnsOk` | U | - | docstring names `AnsOk` only; the `AnsOk (doc)` gains a sentence on the BX-8 clause |
| SqpDriver | `Major (doc)` | 1638c | `AnsOk` | U | - | docstring names `AnsOk` only; the `AnsOk (doc)` gains a sentence on the BX-8 clause |
| SqpDriver | `RestoAns (doc)` | 1944c | `AnsOk` | U | - | docstring names `AnsOk` only; the `AnsOk (doc)` gains a sentence on the BX-8 clause |
| SqpDriverBookPrefix | `restoStep_iter` | 73 | `resumeState` | P | A | unfolds `resumeState`; re-run |
| SqpDriverBookPrefix | `cont_iter` | 109 | `routedRestoration` | U | - | leaf names |
| SqpDriverBookPrefix | `cont_budget` | 156 | `routedRestoration` | U | - | leaf names |
| SqpDriverBox | `MajorBox (doc)` | 344c,345c | `AnsOk`, `BoxConform` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `MajorBox` | 349,350 | `AnsOk`, `BoxConform` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `build_inv` | 598 | `BoxConform` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `path_nf` | 638,639 | `brNF` | P | B | unfolds `brNF`; re-run |
| SqpDriverBox | `qsE_step` | 717 | `AnsOk` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `xT_inBox (doc)` | 743c | `BoxConform` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `restoStep_cases` | 800 | `resumeState` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `failureStep_inBoxTol (doc)` | 1067c | `BoxConform` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `resume_inBox (doc)` | 1114c | `BoxConform` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBox | `box_step (doc)` | 1143c | `BoxConform` | U | - | carries `BoxConform`/`AnsOk`/`resumeState` generically; `qsE_step` (raw step in the widened step box) no longer consumed by `xT_inBox` |
| SqpDriverBoxModel | `majorBox_of` | 102,103 | `AnsOk`, `BoxConform` | U | - | constructor lemmas, generic |
| SqpDriverBoxModel | `ansOk_of_exit (doc)` | 139c | `AnsOk` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `ansOk_of_exit` | 140 | `AnsOk` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `majorBox_x1` | 146,147,152 | `AnsOk`, `BoxConform` | U | - | constructor lemmas, generic |
| SqpDriverBoxModel | `majorBox_n1` | 173,179 | `AnsOk`, `BoxConform` | U | - | constructor lemmas, generic |
| SqpDriverBoxModel | `majorBox_t24` | 185,192 | `AnsOk`, `BoxConform` | U | - | constructor lemmas, generic |
| SqpDriverBoxModel | `bx_conform` | 321 | `BoxConform` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `f1_judge` | 388 | `f1Ctx` | C | B | the F1 witness major on the B5 numbers (acceptH at `x = 1/2`) |
| SqpDriverBoxModel | `f1_ansOk` | 407 | `AnsOk` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `f1_major` | 436 | `AnsOk` | M | B | the F1 witness major on the B5 numbers (acceptH at `x = 1/2`); reclassified C → M 2026-12-18 (rider R5): text unchanged |
| SqpDriverBoxModel | `bx_e2` | 610,616 | `AnsOk`, `BoxConform` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `bx_ansOk0` | 662 | `AnsOk` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `bx_ansOk1` | 720 | `AnsOk` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `bx_ansOkE` | 799 | `AnsOk` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `bx_resto` | 853 | `resumeState` | P | A | unfold `resumeState`; re-run |
| SqpDriverBoxModel | `bxS3` | 864 | `resumeState` | U | - | state definitions; the commit points are explicit and in the box |
| SqpDriverBoxModel | `bx_conform2` | 866 | `BoxConform` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `bx_S3` | 896,900 | `FunnelSt.resume`, `resumeState` | P | A | computes the resumed width through `resumeState` (now `admit ∘ resume`; the floor inactive) |
| SqpDriverBoxModel | `bx_major3` | 936 | `AnsOk` | P | B | prove the restated `AnsOk`/`BoxConform` (7th conjunct BX-8; `b2out`; `sr` on `xTrialB`) |
| SqpDriverBoxModel | `bx_resto4` | 1021 | `resumeState` | P | A | unfold `resumeState`; re-run |
| SqpDriverBoxModel | `bxS5` | 1037 | `resumeState` | U | - | state definitions; the commit points are explicit and in the box |
| SqpDriverCases | `judge_accepts_fin (doc)` | 11c,12c | `AnsOk` | U | - |  |
| SqpDriverCases | `resto_of_ok` | 161 | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `sound_route` | 187,193 | `brNF` | P | B | unfold `brNF` (now `predFl`); re-run |
| SqpDriverCases | `runMajor_sound (doc)` | 323c,324c | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `runMajor_sound` | 329 | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `RestoAns.dummy (doc)` | 374c | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `restoAnsOk_of_none` | 384 | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `complete_of` | 397,398,399 | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `complete_nr` | 403,406,407 | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `brRoute_nf (doc)` | 409c | `brNF` | P | B | unfold `brNF` (now `predFl`); re-run |
| SqpDriverCases | `brRoute_nf` | 411 | `brNF` | P | B | unfold `brNF` (now `predFl`); re-run |
| SqpDriverCases | `runMajor_complete` | 427,513,515,517,519,521,524 | `AnsOk`, `brNF`, `feasibleFailureExit`, `floorExitRouted`, `routedRestoration` | P | B | matches `brNF` against the floor-exit constructors; re-run |
| SqpDriverCases | `runMajor_cases (doc)` | 577c | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverCases | `runMajor_cases` | 587 | `AnsOk` | U | - | carries `AnsOk` as a hypothesis; re-run with the cascade |
| SqpDriverDepth1 | `sub_no_resume` | 116 | `routedRestoration` | U | - | leaf name |
| SqpDriverDepth1 | `sub_box_reach (doc)` | 123c | `BoxConform` | U | B | FP-6/`BoxConform` docstrings; the `fl(x + v)` note relabelled "at `907091f84`" |
| SqpDriverDepth1 | `box_reach_depth1 (doc)` | 245c | `BoxConform` | U | B | FP-6/`BoxConform` docstrings; the `fl(x + v)` note relabelled "at `907091f84`" |
| SqpDriverDepth1 | `box_reach_depth1_head (doc)` | 320c | `BoxConform` | U | B | FP-6/`BoxConform` docstrings; the `fl(x + v)` note relabelled "at `907091f84`" |
| SqpDriverDepth1Model | `w_ansOk` | 318 | `AnsOk` | P | B | prove the restated `AnsOk` |
| SqpDriverDepth1Model | `d_resto` | 453 | `resumeState` | P | A | unfold `resumeState` |
| SqpDriverDepth1Model | `dS3` | 464 | `resumeState` | U | - | state definitions |
| SqpDriverInvariants | `Leaf.label_surjective` | 64,65 | `feasibleFailureExit`, `floorExitRouted`, `routedRestoration` | U | - | leaf names |
| SqpDriverInvariants | `Leaf.ArmOk` | 84,85,86 | `feasibleFailureExit`, `floorExitRouted`, `routedRestoration` | U | - | leaf names |
| SqpDriverInvariants | `Leaf.ContOk` | 103 | `routedRestoration` | U | - | leaf names |
| SqpDriverInvariants | `major_term_arm` | 146,147,148 | `feasibleFailureExit`, `floorExitRouted`, `routedRestoration` | U | - | leaf names |
| SqpDriverInvariants | `major_cont_leaf` | 166 | `routedRestoration` | U | - | leaf names |
| SqpDriverInvariants | `socRanP` | 289 | `socA.p` | U | - | definitional lemmas about the pipeline's funnel/verdict/ctx fields, which the re-pin does not reshape |
| SqpDriverInvariants | `f1J_width` | 388 | `f1Ctx` | U | - | width of `f1J`; `pred` not read |
| SqpDriverInvariants | `commit_width (doc)` | 395c,399c | `AnsOk`, `f1Ctx` | U | - | carries `AnsOk`; width only |
| SqpDriverInvariants | `commit_width` | 408,413 | `AnsOk`, `f1Ctx` | U | - | carries `AnsOk`; width only |
| SqpDriverInvariants | `mirror_seed` | 468 | `FunnelSt.resume` | U | A | seed and watchdog keep the bare `resume` (F26) |
| SqpDriverInvariants | `mirror_watch` | 478 | `FunnelSt.resume` | U | A | seed and watchdog keep the bare `resume` (F26) |
| SqpDriverModel | `cmS3` | 241 | `resumeState` | U | - | state definitions |
| SqpDriverModel | `cm_ansOk0` | 386 | `AnsOk` | P | B | prove the restated `AnsOk` |
| SqpDriverModel | `cm_ansOk1` | 457 | `AnsOk` | P | B | prove the restated `AnsOk` |
| SqpDriverModel | `cm_ansOk2` | 513 | `AnsOk` | P | B | prove the restated `AnsOk` |
| SqpDriverModel | `cm_resto` | 553 | `resumeState` | P | A | unfolds `resumeState` |
| SqpDriverModel | `cm_graph` | 653,655,657 | `AnsOk` | P | B | prove the restated `AnsOk` |
| SqpDriverP2Model | `ansOk_of_kf (doc)` | 218c | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `ansOk_of_kf` | 220 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cm_majorZ` | 360 | `AnsOk` | P | B | read the restated `vOut_zero` |
| SqpDriverP2Model | `cmT_major0` | 434 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cmT_major1` | 487 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cmT_majorF` | 535 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cmU_major0` | 654 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cmU_majorX` | 719 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `majorEqb_of` | 775,776 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cm_ansOkZE` | 808 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cm_eqbZ0` | 837 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cm_ansOkZE1` | 873 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cmS_major0` | 1017 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cmS_majorX` | 1101 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cm_S3` | 1224,1228 | `FunnelSt.resume`, `resumeState` | P | A | resumed width through `admit ∘ resume` (floor inactive: `401/8` unchanged) |
| SqpDriverP2Model | `cm_major3` | 1267 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP2Model | `cm_resto4` | 1344 | `resumeState` | P | A | resumed width through `admit ∘ resume` (floor inactive: `401/8` unchanged) |
| SqpDriverP2Model | `cmS5` | 1363 | `resumeState` | U | - | state definitions; on `cmSig` `xTrialB σ false x v = x + v` by `rfl` |
| SqpDriverP2Model | `cm_major4` | 1371 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain` |
| SqpDriverP5 | `(header)` | 21c | `CritPrefix` | U | A | docstring: "Eq. (13) re-base" → "floored re-base" |
| SqpDriverP5 | `TrialMap (doc)` | 90c | `ConformAt` | U | B | docstring: the map is the PROJECTED step |
| SqpDriverP5 | `TrialConform` | 139 | `ConformAt` | M | B | read `ConformAt` |
| SqpDriverP5 | `TrialConformN` | 144 | `ConformAt` | M | B | read `ConformAt` |
| SqpDriverP5 | `resume_radius` | 543 | `routedRestoration` | U | - | generic in `pred`/`xT`/`commitState`/leaf names |
| SqpDriverP5Count | `accCeil (doc)` | 26c | `CritPrefix` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `fStretch_width` | 436 | `CritPrefix` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `hStep_width` | 519 | `CritPrefix` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `fStep_mem` | 539 | `CritPrefix` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `hStretch_width` | 554 | `CritPrefix` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `hStretch_count` | 590 | `CritPrefix` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Count | `hcount_succ` | 604 | `CritPrefix` | U | - | abstract `D.pred`; `CritPrefix` fields other than `r_coh'` |
| SqpDriverP5Inf | `(header)` | 13c | `HvenCritRun` | U | A | docstrings: "Eq. (13) re-base" → "floored re-base" |
| SqpDriverP5Inf | `HvenCritRun (doc)` | 26c,33c,36c,52c,54c,55c | `HonestRL`, `HvenCritRun` | U | A | docstrings: "Eq. (13) re-base" → "floored re-base" |
| SqpDriverP5Inf | `HvenCritRun.tail` | 96,97 | `HvenCritRun` | U | - | do not read `r_coh'` |
| SqpDriverP5Inf | `HvenCritRun.tail_seq` | 113,114 | `HvenCritRun` | U | - | do not read `r_coh'` |
| SqpDriverP5Inf | `prefix_core (doc)` | 161c | `CritPrefix` | U | A | docstrings: "Eq. (13) re-base" → "floored re-base" |
| SqpDriverP5Inf | `extract_hvenCritRun (doc)` | 520c,528c,536c | `HonestRL`, `HvenCritRun` | U | A | docstrings: "Eq. (13) re-base" → "floored re-base" |
| SqpDriverP5Witness2D | `d2_major` | 636 | `AnsOk` | P | B | unfold `mainCtx`/`ConformAt` (`predT`, `xTrialB`); prove the restated `AnsOk` |
| SqpDriverP5Witness2D | `d2_iota_succ` | 876 | `ConformAt` | P | B | unfold `mainCtx`/`ConformAt` (`predT`, `xTrialB`); prove the restated `AnsOk` |
| SqpDriverP5Witness2D | `d2_iota` | 894 | `ConformAt` | P | B | unfold `mainCtx`/`ConformAt` (`predT`, `xTrialB`); prove the restated `AnsOk` |
| SqpDriverP5Witness2DApply | `(header)` | 12c,126c | `HvenCritRun` | U | A | docstring |
| SqpDriverP5Witness2DApply | `d2Sh_extract` | 287 | `CritPrefix` | M | A,B | apply `extract_prefix`/`CritPrefix`/`TrialConform(N)`; re-run |
| SqpDriverP5Witness2DApply | `p5_w2_shipped_combined` | 348 | `CritPrefix` | M | A,B | apply `extract_prefix`/`CritPrefix`/`TrialConform(N)`; re-run |
| SqpDriverP5Witness2DApply | `p5_w2_shipped_fStretch` | 421 | `CritPrefix` | M | A,B | apply `extract_prefix`/`CritPrefix`/`TrialConform(N)`; re-run |
| SqpDriverP5Zero | `(header)` | 26c,28c,31c | `HonestRL` | U | B | docstrings |
| SqpDriverP5Zero | `ZeroLeaf (doc)` | 42c,51c,52c,66c,71c,72c | `HonestRL` | U | B | docstrings |
| SqpDriverP5Zero | `HonestRL` | 121 | `HonestRL` | C | B | on `stepP` (sheet B.1) |
| SqpDriverP5Zero | `plain_commit_step_floor_core (doc)` | 279c | `HonestRL` | C | B | NOT in the review: false in the Part B tree without `PlainProj` (a zeroed or projection-shrunk plain commit); gains the interim [Hyp] `PlainProj`, replaced in Part C by `h17` |
| SqpDriverP5Zero | `plain_commit_step_floor_core` | 283 | `HonestRL` | C | B | NOT in the review: false in the Part B tree without `PlainProj` (a zeroed or projection-shrunk plain commit); gains the interim [Hyp] `PlainProj`, replaced in Part C by `h17` |
| SqpDriverP5Zero | `plain_commit_step_floor (doc)` | 304c,308c,309c | `HonestRL` | C | B | NOT in the review: false in the Part B tree without `PlainProj` (a zeroed or projection-shrunk plain commit); gains the interim [Hyp] `PlainProj`, replaced in Part C by `h17` |
| SqpDriverP5Zero | `plain_commit_step_floor` | 313 | `HonestRL` | C | B | NOT in the review: false in the Part B tree without `PlainProj` (a zeroed or projection-shrunk plain commit); gains the interim [Hyp] `PlainProj`, replaced in Part C by `h17` |
| SqpDriverP5Zero | `sr2_zero_dichotomy (doc)` | 328c | `HonestRL` | C | B | NOT in the review (as a Part B item): gains `PlainProj` on the tail's plain commits; Part C replaces it by QP-17 along the run |
| SqpDriverP5Zero | `sr2_zero_dichotomy` | 338 | `HonestRL` | C | B | NOT in the review (as a Part B item): gains `PlainProj` on the tail's plain commits; Part C replaces it by QP-17 along the run |
| SqpDriverP5Zero | `plain_commit_move (doc)` | 378c | `HonestRL` | C | B | NOT in the review: consumers of D3; gain `PlainProj` (per major, or on the tail's plain commits) |
| SqpDriverP5Zero | `plain_commit_move` | 384 | `HonestRL` | C | B | NOT in the review: consumers of D3; gain `PlainProj` (per major, or on the tail's plain commits) |
| SqpDriverP5Zero | `zero_dichotomy_not_converge (doc)` | 445c,451c | `HonestRL` | C | B | NOT in the review: consumers of D3; gain `PlainProj` (per major, or on the tail's plain commits) |
| SqpDriverP5Zero | `zero_dichotomy_not_converge` | 458 | `HonestRL` | C | B | NOT in the review: consumers of D3; gain `PlainProj` (per major, or on the tail's plain commits) |
| SqpDriverP5Zero | `regime5_not_converge (doc)` | 588c,592c | `HonestRL` | C | B | NOT in the review: consumers of D3; gain `PlainProj` (per major, or on the tail's plain commits) |
| SqpDriverP5Zero | `regime5_not_converge` | 601 | `HonestRL` | C | B | NOT in the review: consumers of D3; gain `PlainProj` (per major, or on the tail's plain commits) |
| SqpDriverRadiusBook | `major_radius` | 175,176,177 | `feasibleFailureExit`, `floorExitRouted`, `routedRestoration` | U | - | leaf names / `commitState` bookkeeping fields |
| SqpDriverRadiusBook | `entries_counts_admissions` | 413,419 | `routedRestoration` | U | - | leaf names / `commitState` bookkeeping fields |
| SqpDriverRollback | `cont_rollback` | 91 | `routedRestoration` | U | - | pipeline funnel field / leaf names |
| SqpDriverRollback | `rej_reset_commit_resume` | 190 | `routedRestoration` | U | - | pipeline funnel field / leaf names |
| SqpDriverRun | `brRoute` | 104,106 | `brNF` | P | B | reaches `brNF`; no text change, re-run |
| SqpDriverRun | `RestoAnsOk` | 302 | `AnsOk` | U | - | names `AnsOk` in its docstring sense only |
| SqpDriverSr2 | `MajorAns` | 230 | `AnsOk` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `q_nf` | 426,427 | `brNF` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `ResW` | 533 | `hR.toR +` | C | A | NOT in the review: the resumed width `(1 − κ)·h_r + κ·τ` → `max (…) h_r` |
| SqpDriverSr2 | `resto_shape` | 567,583,584,585 | `FunnelSt.resume`, `hR.toR +`, `resumeState` | C | A | NOT in the review: the same width conjunct |
| SqpDriverSr2 | `watch_cases` | 791 | `FunnelSt.resume` | U | A | watchdog keeps the bare `resume` (F26) |
| SqpDriverSr2 | `cont_fs` | 871 | `AnsOk` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `absorbing` | 891 | `AnsOk` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `wd_disarms` | 903 | `AnsOk` | U | - | generic in `pred`/`xT`/`commitState`, or `AnsOk` carried |
| SqpDriverSr2 | `prelude_proj` | 971 | `FunnelSt.resume` | U | A | watchdog keeps the bare `resume` (F26) |
| SqpDriverSr2 | `is (doc)` | 1684c | `HonestRL` | U | A | docstrings naming the retired or floored forms |
| SqpDriverSr2Model | `majorAns_rejectShrink` | 114,121 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverSr2Model | `majorAns_ladderRestoration` | 125 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverSr2Model | `majorAns_rollbackMeasure` | 144,150 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverSr2Model | `majorAns_finishTest` | 154,164 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverSr2Model | `majorAns_routedRung` | 168,175 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverSr2Model | `rf_ans3` | 356 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `rf_ans4` | 384 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `p4_stay` | 533 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverSr2Model | `wd_ansOk0` | 719 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `ansOk_of_exit (doc)` | 760c | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `ansOk_of_exit` | 762 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `wd_ans1` | 820 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `lf_major` | 1266 | `AnsOk` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverStay | `MajorEqb (doc)` | 396c | `AnsOk` | U | - | basis field / `AnsOk` carried / `brNF` only as a non-`z0` branch |
| SqpDriverStay | `MajorEqb` | 401 | `AnsOk` | U | - | basis field / `AnsOk` carried / `brNF` only as a non-`z0` branch |
| SqpDriverStay | `restoStep_eqb` | 451 | `resumeState` | P | A | unfolds `resumeState`; re-run |
| SqpDriverStay | `brFail_ne_z0` | 469 | `brNF` | U | - | basis field / `AnsOk` carried / `brNF` only as a non-`z0` branch |
| SqpDriverTranscription | `major_rollbackMeasure_iff` | 41 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_nonfiniteIterate_iff` | 53 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_stopExitTest_iff` | 63 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_finishTest_iff` | 74 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_hfCert_iff` | 90 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_rollbackSubproblem_iff` | 103 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_nonfiniteSubproblem_iff` | 119 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_stopBuild_iff` | 133 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_stopDispatch_iff` | 144 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_stopLadder_iff` | 155 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_ladderRung_iff` | 166 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_ladderFeasibleExit_iff` | 181 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_ladderRestoration_iff` | 196 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_curvatureSwitch_iff` | 212 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_routedRung_iff` | 288 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_failureExit_iff` | 301 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_eqbHandoffZero_iff` | 312 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `major_rejectShrink_iff` | 325 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverTranscription | `restoStep_admitted` | 431 | `resumeState` | P | A | unfold `resumeState`; re-run |
| SqpDriverTranscription | `restoStep_entries` | 471 | `resumeState` | P | A | unfold `resumeState`; re-run |
| SqpDriverTranscription | `restoStep_frame` | 485 | `resumeState` | P | A | unfold `resumeState`; re-run |
| SqpDriverTranscription | `ansOk_qp_pending` | 559 | `AnsOk` | U | - | carry `AnsOk` |
| SqpDriverZeroTolWitness | `z_major` | 506 | `AnsOk` | P | B | unfold `mainCtx`/`ConformAt`; prove the restated `AnsOk`; read the restated `vOut_plain` |
| SqpDriverZeroTolWitness | `p5_zero_tol_prefix` | 685 | `CritPrefix` | M | A,B | `ResumeStep`/`CritPrefix`/`TrialConformN` changed; re-run |
| SqpDriverZeroTolWitness | `p5_zero_tol_nonvacuous (doc)` | 703c | `CritPrefix` | M | A,B | `ResumeStep`/`CritPrefix`/`TrialConformN` changed; re-run |
| SqpDriverZeroTolWitness | `p5_zero_tol_nonvacuous` | 708 | `CritPrefix` | M | A,B | `ResumeStep`/`CritPrefix`/`TrialConformN` changed; re-run |
| SqpResume | `sqp_capped_resume_outcome_of_reference_steps` | 354 | `HvenResume` | M | A | quantify over `HvenResume` steps (now floored); proof unchanged (`resume_finite_theorem1` reads no re-base) |
| SqpResume | `sqp_capped_resume_outcome_of_eventual_reference_steps` | 373 | `HvenResume` | M | A | quantify over `HvenResume` steps (now floored); proof unchanged (`resume_finite_theorem1` reads no re-base) |
| SqpResumeClamped | `ClampedResume (doc)` | 104c | `HvenResume` | U | A | docstrings: "the shipped unclamped re-base" → the 0.2.1 re-base; the shipped one is floored |
| FunnelVariants | `CandidateRelativeResume (doc)` | 103c | `HvenResume` | U | A | docstring re-anchored and the floored re-base named (rider 3, FunnelVariants:103) |

#### E.A.3 Third pass: consumers of every changed or retired name

| File | Declaration | Lines (c = docstring/comment) | Matched | Class | Part | Note |
|---|---|---|---|---|---|---|
| SqpDriver | `Step` | 1908 | `Major` | U | - | carries `Major` |
| SqpDriverBookPrefix | `cont_run_length_le` | 177 | `Major` | U | - | carry `Major` |
| SqpDriverBookPrefix | `IsLeafRun` | 197 | `Major` | U | - | carry `Major` |
| SqpDriverBookPrefix | `book_isSolveRun_prefix` | 219 | `Major` | U | - | carry `Major` |
| SqpDriverBookPrefix | `resume_count_le_max_prefix` | 239 | `Major` | U | - | carry `Major` |
| SqpDriverBookPrefix | `accept_between_resumes_prefix` | 270 | `Major` | U | - | carry `Major` |
| SqpDriverBox | `MajorBox.major` | 368 | `Major` | U | - | carry `Major`; `rollback_inBox` re-runs the `finish` case split on rollback leaves only |
| SqpDriverBox | `accept_inBox_of` | 1032,1041 | `finish`, `xT_inBox` | C | B | NOT in the review: gains `hε hcl hs` (the zeroing commits the pre-state point) and drops `hq` (E.2) |
| SqpDriverBox | `accept_inBox` | 1055 | `accept_inBox_of` | C | B | sheet B.4 |
| SqpDriverBox | `accept_inBox_exact` | 1062 | `accept_inBox_of` | C | B | sheet B.4 |
| SqpDriverBox | `failureStep_inBoxTol` | 1076 | `finish` | C | B | renamed `failureStep_inBox_exact` (sheet B.4) |
| SqpDriverBox | `rollback_inBox` | 1096 | `finish` | U | - | carry `Major`; `rollback_inBox` re-runs the `finish` case split on rollback leaves only |
| SqpDriverBoxModel | `f1_g` | 405 | `f1_judge` | M | B | the F1 witness gate on the B5 numbers (`predF1 = 1/2 > 0`); reclassified C → M 2026-12-18 (rider R5): text unchanged |
| SqpDriverBoxModel | `exact_box_refuted_at_F1` | 463,466,467 | `f1S1`, `f1_major` | R | B | restated as `exact_box_refuted_at_F1_v021` (sheet B.6) |
| SqpDriverBoxModel | `f1_inBoxTol_witness` | 476,477 | `f1S1`, `f1_major`, `failureStep_inBoxTol` | C | B | becomes the non-vacuity of `failureStep_inBox_exact` on the B5 witness; renamed `f1_inBox_exact_witness` 2026-12-18 (rider R5) |
| SqpDriverBoxModel | `bx_vOut0` | 657 | `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverBoxModel | `bx_major1` | 748 | `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverBoxModel | `p3_commit_sites` | 1103,1104,1105 | `Major`, `accept_inBox` | P | B | apply the restated `accept_inBox`/`accept_inBox_exact`/`box_reach_exact` |
| SqpDriverBoxModel | `p3_exact` | 1135,1136 | `accept_inBox_exact` | P | B | apply the restated `accept_inBox`/`accept_inBox_exact`/`box_reach_exact` |
| SqpDriverCases | `sound_fail` | 206,207,210,215 | `Major`, `finish` | U | - | build `Major` from `finish`; both change together, re-run |
| SqpDriverCases | `sound_past` | 249,250,256 | `Major`, `finish` | U | - | build `Major` from `finish`; both change together, re-run |
| SqpDriverCases | `sound_lad` | 264,265,269,273,276 | `Major`, `finish` | U | - | build `Major` from `finish`; both change together, re-run |
| SqpDriverCases | `sound_qp` | 280,281,285 | `Major`, `finish` | U | - | build `Major` from `finish`; both change together, re-run |
| SqpDriverCases | `sound_sub` | 298,299,303,308,313,315 | `Major`, `finish` | U | - | build `Major` from `finish`; both change together, re-run |
| SqpDriverDepth1Model | `wMajor` | 348 | `vOut_plainS` | P | B | reads the restated `vOut_plainS` |
| SqpDriverModel | `cm_vOut0` | 357 | `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverModel | `cm_major0` | 401 | `Major` | P | A,B | P2 run majors: the restated `AnsOk` (major 0) and `resumeState` (major 2) |
| SqpDriverModel | `cm_major1` | 473,474 | `Major`, `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverModel | `cm_major2` | 569 | `Major` | P | A,B | P2 run majors: the restated `AnsOk` (major 0) and `resumeState` (major 2) |
| SqpDriverP2Model | `cm_run3` | 269 | `Major` | U | - | assemble majors |
| SqpDriverP2Model | `cm_majorRb` | 306 | `Major` | U | - | assemble majors |
| SqpDriverP2Model | `p2_zero` | 378 | `Major` | P | B | read the restated `vOut_zero`/`vOut_plain`; the X2 candidate and `ctx.pred` (`predT`) |
| SqpDriverP2Model | `cmT_vOut0` | 424 | `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverP2Model | `cmT_stayRun` | 562 | `Major` | U | - | assemble majors |
| SqpDriverP2Model | `cmU_vOut0` | 643 | `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverP2Model | `p2_floorExit` | 734 | `Major` | P | B | read the restated `vOut_zero`/`vOut_plain`; the X2 candidate and `ctx.pred` (`predT`) |
| SqpDriverP2Model | `cm_majorZ0` | 839 | `Major` | U | - | assemble majors |
| SqpDriverP2Model | `cmS_vOut0` | 1006 | `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverP2Model | `p2_entries_exited` | 1134 | `Major` | P | B | read the restated `vOut_zero`/`vOut_plain`; the X2 candidate and `ctx.pred` (`predT`) |
| SqpDriverP2Model | `p2_radius_parts` | 1189 | `Major` | P | B | read the restated `vOut_zero`/`vOut_plain`; the X2 candidate and `ctx.pred` (`predT`) |
| SqpDriverP2Model | `cm_S2_funnel` | 1204 | `vOut_plain` | P | B | read the restated `vOut_plain` |
| SqpDriverP2Model | `cm_run5` | 1404 | `Major` | U | - | assemble majors |
| SqpDriverP5 | `rej_shape` | 285 | `finish` | U | - | re-runs the `finish` case split |
| SqpDriverP5Witness2D | `d2_reg5` | 725 | `vOut_plain` | P | B | reads the restated `vOut_plain` |
| SqpDriverP5Witness2DApply | `p5_w2_regime5_combined_reach` | 518 | `regime5_combined_count` | M | A,B | apply `extract_prefix`/`CritPrefix`/`TrialConform(N)`; re-run |
| SqpDriverP5Zero | `finish_of_converged` | 232 | `finish` | U | - | the exit-test leaf; untouched arms of `finish` |
| SqpDriverRadiusBook | `radius_ge_min_step` | 219 | `Major` | U | - | carry `Major` |
| SqpDriverRadiusBook | `radius_ge_min_term` | 227 | `Major` | U | - | carry `Major` |
| SqpDriverRollback | `rollback_armed_only_by_commit` | 119 | `Major` | U | - | carry `Major` |
| SqpDriverRollback | `rollback_retracts_first` | 164 | `Major` | U | - | carry `Major` |
| SqpDriverRollback | `rollback_rej` | 212 | `Major` | U | - | carry `Major` |
| SqpDriverRollback | `zero_commit_width_untouched` | 276 | `Major` | U | - | carry `Major` |
| SqpDriverRun | `runMajor` | 282 | `finish` | M | B | `finish ∘ branch`; text unchanged |
| SqpDriverSr2 | `MajorAns.major` | 932 | `Major` | U | - | carry `Major` |
| SqpDriverSr2 | `fs_disarm_absorbing` | 1201 | `Major` | U | - | carry `Major` |
| SqpDriverSr2Model | `rf_ans1` | 320 | `vOut_plain` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `wd_ans0` | 736 | `vOut_plain` | P | B | prove the restated `AnsOk` / read the restated `vOut_plain`/`vOut_zero` |
| SqpDriverSr2Model | `lf_infinite` | 1359 | `Major` | U | - | assembles majors |
| SqpDriverStay | `rung_step` | 95 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `rung_fresh` | 136 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `rung_at_floor` | 146 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `rejectShrink_frame` | 159 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `rejectShrink_rungs` | 175 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `reject_floor_split` | 185 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `stay_step` | 246 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `eqbHandoffZero_frame` | 287 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `stay_run_bounded_count` | 319 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `MajorEqb.major` | 407 | `Major` | U | - | carry `Major` |
| SqpDriverStay | `se1_request_or_floorExit` | 745,747 | `Major` | U | - | carry `Major` |
| SqpDriverZeroTolWitness | `z_infinite` | 624 | `Major` | U | - | assembles majors |
| SqpDriverZeroTolWitness | `z_reg5` | 671 | `vOut_plain` | P | B | unfold `mainCtx`/`ConformAt`; prove the restated `AnsOk`; read the restated `vOut_plain` |
| SqpDriverZeroTolWitness | `p5b_zero_tol` | 771 | `regime5_combined_count` | M | A,B | `ResumeStep`/`CritPrefix`/`TrialConformN` changed; re-run |
| SqpDriverZeroTolWitness | `p5b_zero_tol_reach` | 807 | `regime5_combined_count` | M | A,B | `ResumeStep`/`CritPrefix`/`TrialConformN` changed; re-run |

## Appendix E.B Hypotheses dropped as unused at the Part B landing (2026-12-18)

Each statement below loses the named binder, **dropped as unused (2026-12-18)**. The rule: a
statement carries only what it needs. `accept_has_step`'s `hq : QP_14 O` became unused once BX-8
replaced QP-14 (§B.4); each statement that threaded it then carried it unused in turn. `runMajor_box`'s
engine rows became unused once every commit is a clamp or the post-dispatch point; its three
internal callers then carried them unused, and the ε-statements carried `hεq` unused.
`stepP_inStep` (new) drops the reviewed statement's `hδ`.

**The mechanical check.** For each statement, its text at `e9b0c1f05` (from `theorem` to `:=`),
whitespace-normalized and with the binder removed (and, for the `runMajor_box` family, the implicit
`η`), equals its text at this commit, except the four marked, whose other changes are the §B.4
restatements (BX-8 on `qsV`/`predT`; the interim `hpp : PlainProj`). Each call site differs by exactly
the dropped argument (`hq`, a witness's `*_qp14`, `(qpStepIn_of_qpBox hq)`, `hηε`, `(mul_one εW).le`).
Docstrings that named the dropped hypothesis say so in place. The witnesses `cm_qp14`, `rf_qp14`,
`lf_qp14`, `z_qp14`, `d2_qp14`, `w_qp14` and `bx_qp14` (QP-14 holds of each family) are kept; no
theorem consumes them now.

| Statement | Dropped | At `e9b0c1f05` | At this commit | Check |
|---|---|---|---|---|
| `MajorBox.major` | `hq : QP_14 O` | SqpDriverBox.lean:367 | SqpDriverBox.lean:413 | dropped as unused (2026-12-18); binder-only |
| `qsE_pred_none` | `hq : QP_14 O` | SqpDriverCases.lean:86 | SqpDriverCases.lean:90 | dropped as unused (2026-12-18); binder + also restated on BX-8 (sheet B.4: drops hq; conclusion on qsV/predT) |
| `accept_has_step` | `hq : QP_14 O` | SqpDriverCases.lean:109 | SqpDriverCases.lean:112 | dropped as unused (2026-12-18); binder-only |
| `sound_verdict` | `hq : QP_14 O` | SqpDriverCases.lean:219 | SqpDriverCases.lean:222 | dropped as unused (2026-12-18); binder-only |
| `sound_past` | `hq : QP_14 O` | SqpDriverCases.lean:248 | SqpDriverCases.lean:251 | dropped as unused (2026-12-18); binder-only |
| `sound_qp` | `hq : QP_14 O` | SqpDriverCases.lean:279 | SqpDriverCases.lean:282 | dropped as unused (2026-12-18); binder-only |
| `runMajor_sound` | `hq : QP_14 O` | SqpDriverCases.lean:329 | SqpDriverCases.lean:332 | dropped as unused (2026-12-18); binder-only |
| `runMajor_cases` | `hq : QP_14 O` | SqpDriverCases.lean:585 | SqpDriverCases.lean:588 | dropped as unused (2026-12-18); binder-only |
| `p5_reject` | `hq : QP_14 O` | SqpDriverP5.lean:426 | SqpDriverP5.lean:433 | dropped as unused (2026-12-18); binder + also restated on predT/qsV (sheet B.4, review B3) |
| `radInv_step` | `hq : QP_14 O` | SqpDriverP5.lean:610 | SqpDriverP5.lean:617 | dropped as unused (2026-12-18); binder-only |
| `p5_stay` | `hq : QP_14 O` | SqpDriverP5.lean:638 | SqpDriverP5.lean:645 | dropped as unused (2026-12-18); binder-only |
| `p5_run_inv` | `hq : QP_14 O` | SqpDriverP5.lean:707 | SqpDriverP5.lean:714 | dropped as unused (2026-12-18); binder-only |
| `extract_prefix` | `hq : QP_14 O` | SqpDriverP5.lean:778 | SqpDriverP5.lean:785 | dropped as unused (2026-12-18); binder-only |
| `regime5_fStretch_count` | `hq : QP_14 O` | SqpDriverP5Count.lean:1036 | SqpDriverP5Count.lean:1036 | dropped as unused (2026-12-18); binder-only |
| `regime5_combined_count` | `hq : QP_14 O` | SqpDriverP5Count.lean:1167 | SqpDriverP5Count.lean:1167 | dropped as unused (2026-12-18); binder-only (Part A statement; hq dropped in Part B; its Part A proof review covered the version with hq) |
| `extract_hvenCritRun` | `hq : QP_14 O` | SqpDriverP5Inf.lean:547 | SqpDriverP5Inf.lean:552 | dropped as unused (2026-12-18); binder-only |
| `sr2_zero_dichotomy` | `hq : QP_14 O` | SqpDriverP5Zero.lean:331 | SqpDriverP5Zero.lean:382 | dropped as unused (2026-12-18); binder + also gains the interim [Hyp] hpp (PlainProj) (sheet B.4) |
| `regime5_plain_recur` | `hq : QP_14 O` | SqpDriverP5Zero.lean:495 | SqpDriverP5Zero.lean:558 | dropped as unused (2026-12-18); binder-only |
| `regime5_not_converge` | `hq : QP_14 O` | SqpDriverP5Zero.lean:594 | SqpDriverP5Zero.lean:659 | dropped as unused (2026-12-18); binder + also gains the interim [Hyp] hpp (PlainProj) (sheet B.4) |
| `MajorAns.major` | `hq : QP_14 O` | SqpDriverSr2.lean:948 | SqpDriverSr2.lean:949 | dropped as unused (2026-12-18); binder-only |
| `sr2_prefix` | `hq : QP_14 O` | SqpDriverSr2.lean:1437 | SqpDriverSr2.lean:1488 | dropped as unused (2026-12-18); binder-only |
| `phi_stay_lt` | `hq : QP_14 O` | SqpDriverSr2.lean:1652 | SqpDriverSr2.lean:1703 | dropped as unused (2026-12-18); binder-only |
| `sr2_unbounded` | `hq : QP_14 O` | SqpDriverSr2.lean:1742 | SqpDriverSr2.lean:1793 | dropped as unused (2026-12-18); binder-only |
| `sr2_h_tendsto` | `hq : QP_14 O` | SqpDriverSr2.lean:2016 | SqpDriverSr2.lean:2067 | dropped as unused (2026-12-18); binder-only |
| `sr2_last_resume` | `hq : QP_14 O` | SqpDriverSr2.lean:2142 | SqpDriverSr2.lean:2193 | dropped as unused (2026-12-18); binder-only |
| `MajorEqb.major` | `hq : QP_14 O` | SqpDriverStay.lean:405 | SqpDriverStay.lean:406 | dropped as unused (2026-12-18); binder-only |
| `stay_run_bounded_sharp` | `hq : QP_14 O` | SqpDriverStay.lean:674 | SqpDriverStay.lean:675 | dropped as unused (2026-12-18); binder-only |
| `stay_run_bounded` | `hq : QP_14 O` | SqpDriverStay.lean:706 | SqpDriverStay.lean:707 | dropped as unused (2026-12-18); binder-only |
| `runMajor_box` | `hq : QpStepIn B η O; hηε : η ≤ ε (and the implicit η)` | SqpDriverBox.lean:924 | SqpDriverBox.lean:1209 | dropped as unused (2026-12-18); binder-only |
| `box_step_of` | `hq : QpStepIn B η O; hηε : η ≤ ε (and the implicit η)` | SqpDriverBox.lean:1128 | SqpDriverBox.lean:1376 | dropped as unused (2026-12-18); binder-only |
| `box_term_of` | `hq : QpStepIn B η O; hηε : η ≤ ε (and the implicit η)` | SqpDriverBox.lean:1152 | SqpDriverBox.lean:1401 | dropped as unused (2026-12-18); binder-only |
| `box_reach_of` | `hq : QpStepIn B η O; hηε : η ≤ ε (and the implicit η)` | SqpDriverBox.lean:1170 | SqpDriverBox.lean:1421 | dropped as unused (2026-12-18); binder-only |
| `box_step` | `hεq : εQP * S ≤ ε` | SqpDriverBox.lean:1146 | SqpDriverBox.lean:1394 | dropped as unused (2026-12-18); binder-only |
| `box_term` | `hεq : εQP * S ≤ ε` | SqpDriverBox.lean:1164 | SqpDriverBox.lean:1414 | dropped as unused (2026-12-18); binder-only |
| `box_reach` | `hεq : εQP * S ≤ ε` | SqpDriverBox.lean:1186 | SqpDriverBox.lean:1437 | dropped as unused (2026-12-18); binder-only |
| `box_run_prefix` | `hεq : εQP * S ≤ ε` | SqpDriverBox.lean:1207 | SqpDriverBox.lean:1458 | dropped as unused (2026-12-18); binder-only |
| `resume_inBox` | `hεq : εQP * S ≤ ε` | SqpDriverBox.lean:1116 | SqpDriverBox.lean:1319 | dropped as unused (2026-12-18); binder-only |
| `hFull_le_reach` | `hεq : εQP * S ≤ ε` | SqpDriverBox.lean:1248 | SqpDriverBox.lean:1540 | dropped as unused (2026-12-18); binder-only |
| `sub_box_reach` | `hεq : εQP * S ≤ ε` | SqpDriverDepth1.lean:125 | SqpDriverDepth1.lean:126 | dropped as unused (2026-12-18); binder-only |
| `returned_inBox` | `hεq : εQP * S ≤ ε` | SqpDriverDepth1.lean:143 | SqpDriverDepth1.lean:145 | dropped as unused (2026-12-18); binder-only |
| `stepP_inStep` | `hδ : 0 ≤ δ` | (new in Part B; reviewed statement) | SqpDriverBox.lean:534 | dropped as unused (2026-12-18) from the reviewed statement |

# SQP driver model: the bounds re-pin statements (statements-first)

Status: **UNREVIEWED (statements for review), dated 2026-12-18.** Code pin **`d172481b1`**;
previous pin **`907091f84`** (the v0.2.1 tree). PROCESS rules 1-3 apply to everything below:
these are statements and hypothesis lists for review, nothing here is proved, and no statement
may be called proved, closed or a code fact until an independent faithfulness review signs it
off. **No `.lean` file changes with this note.** The Lean files at `54f1caf19` still describe
`907091f84`, and every OLD statement below is quoted verbatim from them. Unlike the P3-P5 batch,
the NEW signatures below have **not** been type-checked against the modules with `sorry` bodies;
that is the first step after review (§D.4).

Abbreviations (anchors at `d172481b1` unless marked otherwise):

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

## 0. What changed in the code, `907091f84` → `d172481b1`

Four code commits, read with `git show <sha>:<path>` only:

| Commit | Change |
|---|---|
| `ea6f078b3` | every trial is formed on the variable box (the driver projection); the first form of the resume floor |
| `d9071da19` | the walk's face re-solves never move a free variable further out of its bounds |
| `3cc6256af` | projected zero steps are refused; the resume-only funnel floor (`admit_restored_point`); warm start and second-order-check points on the box |
| `d172481b1` | a projected zero step asks the convergence test first (the probe); the differenced second-order product holds coordinates |

### 0.1 The code facts this note rests on (each anchor re-read at `d172481b1`)

| # | Fact | Anchor |
|---|---|---|
| F1 | `project_step_onto_box`: on a clamped coordinate `q := room = fl(bound − x_i)` and `p'_i := q` (the step is not recomputed as `x_trial − x`); `x_trial_i` is set to the bound when clamped, or snapped to it when `x_i + q` rounds past it; `step_changed` is set iff some coordinate was clamped (1436-1437); `point_changed` also records a snap (1441-1446); a size mismatch throws | S:1400-1449 |
| F2 | `qp_failure_is_retryable`: status in {numError, iterLimit, inexact}, sized and finite, and every coordinate within `common.feasibility_tol` of `[qp.lower, qp.upper]` | S:1314-1333 |
| F3 | `qp_no_motion_tol(t, w) = t · max(1, w)` | QPH:286-288 |
| F4 | `release_step_limit_pins` (mutating) and `region_limited_after_pins` (the same predicate, not mutating: any `tr_active`, or a bound state on a step-limit side) | S:7206-7226; S:7230-7249 |
| F5 | `projection_zeroes_step`: not region-limited, sized and finite, raw `> tol(raw)`, `step_changed`, projected `≤ tol(projected)` | S:7256-7272 |
| F6 | the main probe and refusal: test on an optimal answer, excluding the certified fallback above `feasibility_tol` (11079-11083); `converges_with_answer` passes → `projected_zero_commit := true` (11084-11085); fails → project, `refuse_broken_qp_answer`, `mj.qs.x := p'` (11087-11091), counted in `sqp.box_projection_refused_steps` (11093-11094); the answer guard runs just before (11061) | S:11077-11096 |
| F7 | `refuse_broken_qp_answer` = `take_back_qp_answer` (status `kNumericalError`; `x` kept; `λe, λi, z` zeroed; exported bound states back to free; `tr_active` and the counters kept) plus the inexact fields cleared | QIA:242-300 |
| F8 | the elastic entry tests read the post-refusal answer: `linearization_violated` 11119-11121, `e2_termination_to_elastic` 11122-11127, `bound_refusal_to_elastic` 11140-11148, `rungs_exhausted_to_elastic` 11215-11221, entry 11282-11283 | S:11119-11283 |
| F9 | `next_rung` reads `mj.qs` (after a refusal: the projected step): `window_active = any(tr_active)`, `step_inf = ‖q.x‖∞`, `shrunk_radius(Δ)`; `choose_retry_rung`: shrink iff unused and (`window_active ∨ step_inf > shrunk`), cold iff unused and a non-empty warm start, then `none` unless walk-owned, then algebra, then regularization (dependent or zero-motion termination and a changed value) | S:11151-11165; S:1339-1364 |
| F10 | the elastic probe and refusal, only at `ladder_usable ∧ ¬(violation_l1 > feasibility_tol)`: pass → `projected_zero_commit := true` (11358-11359); fail → project in place, `ladder_usable := false` (11365), counted; the refused answer's row reads the projected norm (11400-11401) and its restoration candidate is suppressed (11407-11409) | S:11335-11371, 11400-11409 |
| F11 | `row.region_limited` is any `tr_active` after `release_step_limit_pins` folded the caller step-limit pins in | S:11545, 11553-11554 |
| F12 | the failure-step offer: skips a refused answer (`!projected_zero_refused`, 11638); gates on retryable (11642) and on the RAW `‖mj.qs.x‖∞ > 0` (11643); projects (11647-11649, `x_trial` the clamp) and prices the projected step (11651-11652) | S:11638-11688 |
| F13 | the routing gate (retryable and the failure budget, 11708-11709); the floor exit prices the projected step (11753-11758) and ends `kStalled` (12794-12796); G2 `subproblem_failure_at_feasible_point` (11769; predicate 12935-12938) ends `kNumericalError` (12797-12800); restoration (11779) only otherwise; the budget-spent or not-retryable exit ends `numerical_error` at any `h` (11803-11810) | S:11708-11810; 12789-12800; 12935-12938 |
| F14 | the main projection block: project in place (11865); if `step_changed` (11867), re-read `step_norm` (11868) and zero the step, `x_trial := st.x`, `step_norm := 0` when `¬region_limited ∧ (projected_zero_commit ∨ raw ≤ tol(raw)) ∧ projected ≤ tol(projected)` (11869-11876); the trial is evaluated at `x_trial` (11879); `pred_df` of the projected (or zeroed) step (11885-11886) | S:11862-11886 |
| F15 | `zero_step` reads the post-block `step_norm` (11909-11911); Z0 on a zero step with `eqb.on ∧ eqb.suspect` (11921-11927), at most once per solve (the hand-off clears both bits, S:4859-4866; `eqb.on` is set only at the start, S:6379); zero-elastic exhaustion `zero_step ∧ elastic_applied ∧ h_old > feasibility_tol` (11933-11937); the unjudged-commit note (11983-11987) | S:11909-11987 |
| F16 | the SOC trial: `project_step_onto_box(st.x, …, qs_soc.x, x_soc)` (12138-12139); `ev_soc` at `x_soc` (12143); `soc_ctx.pred_df` is the main step's (12154) | S:12134-12154 |
| F17 | the stop poll before the commit (12578); the commit: SOC branch 12659-12669 (lift of `qs_soc.λe`), direct branch 12670-12703 (`st.x := x_trial` 12682, `refresh_derivatives_at` 12685, `λe := lift(qs.λe)`, `λi := qs.λi` unless a failure step, 12694-12700) | S:12578; S:12654-12723 |
| F18 | the top-of-loop test: `convergence_conjuncts` (10178), the caller-unit feasibility gate (10189-10194), the caller-stationarity guard (10215-10223), the multiplier polish (10231-10259), which can only turn a failing test into a pass; the next stop test (10315, 10329-10332) needs `¬converged` | S:10170-10276, 10315-10332 |
| F19 | `convergence_conjuncts` (13787-13793) and `converges_with_answer` (13795-13825): lift `qs.λe` on the current basis (13801), `measure_kkt(seam, st.ev, st.x, λe, qs.λi)` (13807), the caller gate on the major's own `mj.caller_row` (13808, 13812-13815), the stationarity guard (13816-13823); **no polish** | S:13787-13825 |
| F20 | `mj.caller_row` is measured in `measure_iterate` (9532-9550), called at 9758, before B2; B2 (10464-10498) does not re-measure | S:9410-9551, 9758 |
| F21 | `measure_kkt` is a const function of its arguments (KM-1) | S:1289-1312 |
| F22 | `EqualityBasis::lift`: a copy with no dropped rows, else a `K` solve; a failed solve leaves λ_B on the retained rows and 0 on the dropped ones; throws on a size mismatch | EBC:1236-1272; `solve_k` EBC:651-684 |
| F23 | the restoration hand-back: `r.x := original_x(rs.x)`, clamped onto the parent box when sized, finite and off it, counted in `sqp.box_projected_steps` | S:8333-8343 |
| F24 | the restoration resume: `resume_from_restoration(h_r)` (8756) then, under `dynamic_cast<FunnelStrategy*>`, `admit_restored_point(h_r)` (8761-8763) | S:8728-8775 |
| F25 | `resume_from_restoration`: the Eq. (13) blend, no floor (133), `width_at_last_judge := width` (134), judgement and full-step cleared (135-136), throws on a non-finite or negative `h` (126-132); `admit_restored_point`: throws before `reset` (140-143) or on a non-finite or negative `h` (144-149), `width := max(width, h)` (152), `width_at_last_judge := width` (153) | FC:121-154; FH:398-428 |
| F26 | the warm ingest (9878) and the watchdog revert (9998-9999, argument `min(violation_l1, width)`) call `resume_from_restoration` only | S:9875-9878, 9998-9999 |
| F27 | the start point: `x0` clamped under `project_start_point` (4536-4539, block 4510-4540); the warm `x` clamped under `project_start_point` when off the box (6161-6169, not counted); `project_start_point` defaults to `true` | S:4510-4540, 6161-6169; SOPT:883 |
| F28 | B2: `!subproblem_data_finite(st.qp) ∧ outside_box_by_rounding(st.x, …)` (10472-10473); `outside_box_by_rounding` needs a coordinate STRICTLY outside, and at most `16·ε·max(…)` outside everywhere | S:10464-10498; S:3125-3144 |
| F29 | the second-order check: every evaluation point is `on_box` (SO:222; uses 608, 711, 727, 736, 878, 1470); `box_differenced_hv` zeroes the coordinates its `held` argument names, runs the `t`-loop, takes a forward difference on a coordinate iff it fits; the large tier passes `strong_bound_` only (SO:1148), not its `held_bound` (strong ∪ weak, SO:1054-1064); argument sizes are not validated | SO:1137-1161, 1415-1485; SOH:192-212 |
| F30 | counters: `sqp.box_projected_steps` (ECR:268-276; also the hand-back), `sqp.box_projection_refused_steps` (ECR:283-292); **no counter for the probe-pass route** | ECR:268-292 |

**Follow-up commits.** A rider commit `c643734d2` (comments, counter text and one test only) and
one further small code commit follow `d172481b1` (a probe-pass counter; `box_differenced_hv`
receiving the strong and held-weak coordinates and validating its argument sizes; the CHANGELOG
exception for a start left off its box when `project_start_point = false`; the refused certified
fallback's ladder outcome marked unusable). They shift `sqp_solver.cpp` anchors by a few lines.
**A final anchor pass happens at that later commit**; the anchors here are at `d172481b1`.
`c643734d2` was not read for this note.

### 0.2 The facts of the independent code review (2026-12-18), as this note uses them

1. After a refusal the retry ladder reads the projected step. Its `window_active` is false (the
   refusal needs `¬region_limited_after_pins`), and its `step_inf` is `‖p'‖∞ ≤ qp.feasibility_tol`
   (F3, with `qp.feasibility_tol < 1`). So the shrink rung is not offered **provided
   `Δ/2 ≥ ‖p'‖∞`**, in particular whenever `trust_region_min ≥ 2 · qp.feasibility_tol`
   (`refused_no_shrink`, C.4; refinement recorded in §D.3). The rungs that can be offered are cold (only with
   a non-empty warm start), algebra and regularization (walk-owned subproblems; F9). At a feasible
   point, when the elastic route is not entered (it can be, at any `h`, through a certificate row
   refusal on the kept counters, S:11140-11148; part of C2), the route then ends at the floor
   exit (`kStalled`) or at the feasible-point failure exit G2 (`kNumericalError`); with the failure budget spent it ends at the failure exit
   (`numerical_error`, F13). Restoration happens only when infeasible.
2. A probe pass is ordinarily followed by the converged exit at the next major, except: a zero
   step with a suspect equality basis takes the hand-off and returns without committing (once per
   solve); in warm full-step mode the watchdog can restore an earlier point before the test; a
   stop request at the commit's poll ends the solve interrupted (F17; **there is no stop check
   between the commit and the next test, and a converged major wins the next stop test**, F18);
   the commit re-evaluates `x`, so the probe's evaluation must be repeatable (EV-10); the
   caller-unit gate reads a row measured before a B2 move (major 0, off-box start only; F20).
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
  unusable, and the exhaustion route's rung check reads the MAIN answer (S:11442-11447); with a
  main `kInfeasible` status G2 does not apply (S:11475), so restoration is entered at a feasible
  point (S:11481-11482). A refused main answer can also enter the elastic route at a feasible
  point, through the any-`h` certificate row-refusal test on its kept counters (S:11140-11148).
- **C3.** The failure-step offer still gates on the raw `‖qs.x‖∞ > 0` (F12), with no no-motion
  test on the projected step, so a micro-commit route remains for genuine walk failures.

C1, C2 and C3 are not changed in this code series; they are deferred to a later v0.2.2
termination item, with measurement. The Part C statements are drafted against the code as it
stands at `d172481b1` and are **expected to change within v0.2.2**. The engine-side cure, an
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
d172481b1: Eq. (13), floored at the resumed point. `rebase` itself is NOT edited: the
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
funnel is Eq. (13) bit for bit. -/
theorem gate_floor_inactive (hκr0 : 0 ≤ κr) (hκr1 : κr ≤ 1) (he0 : 0 ≤ he) (hin : he ≤ τ)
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
```

**What the floor costs, and what it buys** (the design decision, stated):

- **Not lost.** `τ⁺ ≤ τ ↔ h_r ≤ τ` (`floorRebase_le_iff`, as `rebase_le_iff`); contraction by
  `ρr = κ + (1−κ)κr` from inside the funnel (`gate_contract_floor`); `gate_widen_iff_floor`;
  `reduction_run_never_widens_floor`.
- **Lost (magnitude).** Width monotonicity is given up at a widening resume, as at 0.2.1, but the
  widening is now `h_r − τ`, not `(1−κ)(h_r − τ)` (`floorRebase_widens`); the gate bound becomes
  `max((1−κ)κr·h_e + κτ, κr·h_e)` (`gate_floorRebase_bound`).
- **Lost (scope).** `gate_uniform_iff`'s `c > 1` half has no floored counterpart.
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
| `floorRebase_of_le`, `floorRebase_of_gt`, `floorRebase_member`, `floorRebase_le_iff`, `floorRebase_widen_iff` | new | PROVED-later (ℝ arithmetic; `_of_gt` from `rebase_widens`' fourth conjunct) |
| `floorRebase_widens` | new | PROVED-later (needs `P.hκ1 : κ < 1`) |
| `gate_floor_inactive`, `gate_floorRebase_bound`, `gate_contract_floor`, `gate_widen_iff_floor`, `gate_uniform_iff_floor` | new | PROVED-later |
| `reduction_run_never_widens_floor` | new | PROVED-later (the old proof with `gate_floor_inactive`) |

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
(`RefConform.commitEv`, EV-8 opened); an f-accept passed the ceiling `hNew ≤ τ` with `τ`
unchanged; an h-accept has `hNew ≤ βτ ≤ τ` and `τ' = (1−κ)hNew + κτ ≥ hNew`. No pre-state
membership is needed. -/
theorem member_of_commit_or_resume (hK : 0 < cfg.K.β ∧ cfg.K.β ≤ 1 ∧ 0 ≤ cfg.K.κ ∧ cfg.K.κ ≤ 1)
    (hr22 : RS_22 O) (h : MajorRef cfg O c s (.cont s') a) (hcr : c.commits = true ∨ c.resumes = true)
    (hreg : c.commits = true → Regime5 cfg c s a) (hnn : HNN s') : Member s'
```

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
`d172481b1`. RULE-LEVEL, as before.

**Changed: `SqpDriverP5Count.regime5_combined_count`** (P5Count:1097-…). The hypothesis at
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
outside its funnel" becomes "`hmem` holds after every restoration resume at `d172481b1`
(`resumeState_member`); it can fail after a watchdog revert (warm full-step only, at most once),
a B2 move or a full-step commit".

| Statement | New/changed | Class |
|---|---|---|
| `resumeState_tau` | new | PROVED-later (needs `PK`) |
| `resumeState_member` | new | PROVED-later, reads RS-22 [R] |
| `member_of_commit_or_resume` | new | PROVED-later, reads `RefConform` (EV-4, EV-8 opened, [R]) and RS-22 [R] |
| `resumeStep_widens` | changed | PROVED-later (RULE-LEVEL) |
| `regime5_combined_count` | changed (one hypothesis weakened) | [C], as before |
| `sq1_combined_count`, `sq1_combined_bound` | docstring only | [C], as before |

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
  `rebase = 3/2`). A DRIVER witness of a widening restoration resume (the floor active) is not
  planned: it needs `τ` driven below a resumed `h_r`. **Unexercised on the driver.**
- `regime5_combined_count` (changed): re-applied on the 1-D tolerance-zero witness
  (`SqpDriverZeroTolWitness`) and the 2-D content witness (`SqpDriverP5Witness2DApply`), which
  supply `hmem` at every stretch start today; they supply it at `a = 0` only after the change.
  Neither run has a resume, so the `c.resumes` half of `member_of_commit_or_resume` is exercised
  only through the P2 run.
- New hypothesis `hK` (`0 < β ≤ 1`, `0 ≤ κ ≤ 1`): the shipped constants (`β = 0.99`, `κ = 0.5`,
  FH) satisfy it; `cmK` does.

---

## B. Part B: the exact box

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
clamp (S:11862-11876). `z` is the RECORDED bit `Ans.zeroed`; Part C ties it to the code's guard
(QP-17). -/
def xTrialB (σ : Sig) (z : Bool) (x v : Vec σ.n) : Vec σ.n := if z then x else σ.clamp (x + v)

/-- INTERFACE (instantiated by Part C). The answer the verdict pipeline routes on. At
`907091f84` it is `qsE a` (L:1183); Part C sets it to `qsE' cfg s a`. Part B reads only its
`p`, `regionLimited` and `seed`. -/
def qsV (cfg : Cfg) (s : DState σ) (a : Ans σ) : QpOut σ := qsE a      -- Part C: qsE' cfg s a
```

New `Ans` fields (RECORDED; Part B):

```lean
  /-- RECORDED: the projection block zeroed the main step (S:11869-11876; QP-17 in Part C) -/
  zeroed : Bool
  /-- RECORDED predicted decreases (BX-7): the main or E3 trial (S:11885-11886), the
  failure-step offer (S:11651-11652), the routed floor exit (S:11757-11758), each of the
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
| `verdictPipe.xT` (L:1283-1284) | `… else if socApplied then a.socA.p.map (fun v => sO.x + v)` / `else (qsE a).p.map (fun v => sO.x + v)` | `… else if socApplied then a.socA.p.map (fun v => σ.clamp (sO.x + v))` / `else (qsV cfg s a).p.map (xTrialB σ a.zeroed sO.x)` (the pipeline gains the `cfg s` it needs) |
| `Major.failureStep` commit (L:1783) | `commitState cfg sF a ((dispS cfg s a).x + v) a.qs.seed true` | `commitState cfg sF a (σ.clamp ((dispS cfg s a).x + v)) a.qs.seed true` |
| `floorExitRouted`, `feasibleFailureExit`, `routedRestoration` (L:1792-1793, 1799-1801, 1810-1812) | `(if a.qs.p.isSome then a.qs.pred else .nan)` | `(if a.qs.p.isSome then a.predFl else .nan)` |
| `AnsOk` F1 clause (L:1623) | `(Pfail cfg s a ∧ F1pre cfg sD a → ∀ v, a.qs.p = some v → O.ev .values (sD.x + v) a.evF1)` | `(Pfail cfg s a ∧ F1pre cfg sD a → ∀ v, a.qs.p = some v → O.ev .values (σ.clamp (sD.x + v)) a.evF1)` |
| `AnsOk` main clause (L:1624) | `(Popt0 cfg s a → ∀ v, (qsE a).p = some v → O.ev .values (sD.x + v) a.evT)` | `(Popt0 cfg s a → ∀ v, (qsV cfg s a).p = some v → O.ev .values (xTrialB σ a.zeroed sD.x v) a.evT)` |
| `SocAns.ev` (docstring, L:534) | "the trial values at `x + p_soc`" | "the trial values at `σ.clamp (x + p_soc)`" (SOC-5, F16); the relation `O.soc` is unchanged |

The F1 clause keeps `a.qs`: the failure-step offer skips a refused answer (F12), so wherever
`F1pre` holds the routed answer is the dispatch answer. `ladderRestoration`'s candidate
(L:1757-1760) already clamps; Part C adds its suppression.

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
        T.trial j r = (σ.clamp ((seq k).x + v), (ans k).evT) ∧ T.pred j r = (ans k).predT.toR) ∧
```

The commit clause is unchanged. A rejected trial is never zeroed (a zero step is never judged),
so the clamp is the trial. The trial map is now the PROJECTED radius-Δ step: P5-LROWS reads the
L-rows on `p'` and `pred(p')`, and a reading justified from the QP's solution picks up the
projection's perturbation (QP-3 re-purposed, B.2). `(seq k).x = (dispS …).x` on tails, because B2
does not fire past major 0 (B.5).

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
is strictly inside the variable box (`tr_problem.lower(i) > qp.lower(i)`, walk_engine.cpp
4237-4239 at `d9071da19`, not re-read at `d172481b1`; anchor to be re-read at the final pass), so
`stepP` equals `v` there. SSN and IPQP stay [I], pending P4-ZS-READ, which now reads the
projected `row.step_norm` (S:11868).

`EngineExactBox`, `QpStepIn`, `boxTol`, `runTol` (SqpDriverBox:150, 261-307) keep their
definitions. `EngineExactBox` stays documented as NOT a code fact of the engines and is read by
no Part B theorem; `boxTol`/`runTol` are read only by the unchanged ε-statements (B.4).

### B.2 Contract rows (Part B)

| Row | Sheet | Change | Anchors at `d172481b1` | Class |
|---|---|---|---|---|
| BX-1 | `box.md` | unchanged; consumed by `stepP_inStep` (C.4) and the build; no longer by the commits | build anchors unchanged in AES; S re-anchoring at the final pass | [R] |
| BX-2 | `box.md` | no longer consumed by the box chain (the failure-step commit is a clamp); restated on the post-refusal answer in Part C | S:1314-1333, 11642, 11708-11709 | [R] |
| BX-3 | `box.md` | also the clamps of `project_step_onto_box` (over ℝ), the hand-back (S:8340) and the start points (S:4536-4539, 6168) | S:1400-1449, 8338-8340, 4536-4539, 6161-6169, 10475 | [R] |
| **BX-3′** (new) | `box.md` | `ClampExact`: the clamp is coordinatewise | S:4537, 6168, 8340, 10475 (`cwiseMax(lower).cwiseMin(upper)`); S:1417-1434 per coordinate | [R] |
| BX-4 | `box.md` | anchor only | S:10472-10498 | [R] |
| **BX-4′** (new) | `box.md` | `BoxConform.b2out`: B2 fires only when the post-prelude `x` is strictly outside the box | S:10472-10473; S:3125-3144 | [R] |
| BX-5 | `box.md` | restated on the main trial point `xTrialB` | S:11883-11888 at `907091f84` (to re-anchor); SER:453-476 | [R] |
| **BX-6** (new) | `box.md` | every driver-formed trial point is `σ.clamp (x + v)`, or `x` itself on a zeroing: main and E3 (S:11865, 11874), SOC (S:12138-12139), failure step (S:11648-11649); each lies in `[lb, ub]` EXACTLY in IEEE (clamped coordinates are set to the bound, snapped ones too) | S:1400-1449; 11648-11649, 11862-11876, 12138-12139 | [R] |
| **BX-7** (new) | `box.md` | the recorded `predT`, `predF1`, `predFl` are `predicted_decrease(qp, ·)` of the projected (or zeroed) step; the raw `QpOut.pred` is read on no decision path | S:11651-11652, 11757-11758, 11885-11886 | [R] |
| QP-3, EL-5, SOC-6 | own sheets | no longer consumed by the box invariant; kept as engine facts about the RAW answer, re-purposed: with BX-1 and `StepScale`, `‖v − stepP x v‖∞ ≤ εQP·S` (the projection moves a coordinate only back to its bound), feeding the L-rows' `pred` perturbation and P4-ZS-READ | consumers S:11862-11886, 11648-11652, 12138-12139 | [R]/[I] as before |
| SOC-5 | `soc-subproblem.md` | `x_soc := σ.clamp (x + p_soc)`; `ev_soc` there; `pred_df` the main step's (projected) | S:12134-12154 | [R] |
| RS-19 | `restoration-subsolve.md` | no longer needed for the parent box (RS-23 gives the exact box); the P3b discharge stays proved, unconsumed by the parent | S:8728-8775 (resume), the kept exit to re-anchor | [R] |
| **RS-23** (new) | `restoration-subsolve.md` | the hand-back clamp | S:8333-8343 | [R] |
| EV rows (points) | `model-evaluation.md` | the F1 trial at `σ.clamp (x + v)` (S:11653), the main trial at `xTrialB` (S:11879), the SOC trial at `σ.clamp (x + p_soc)` (S:12143) | as listed | [R] |
| Rg-B2 | `LINUX-WORKLIST.md` (P4-RG-B2) | [I] → PROVED-later along every run from an in-box start (B.5), needs BX-4′ | S:10472-10498 | — |

### B.3 New elementary statements

```lean
theorem add_stepP (x v : Vec σ.n) : x + stepP σ x v = σ.clamp (x + v)
theorem stepP_of_not_chg {x v : Vec σ.n} (h : ¬ Chg σ x v) : stepP σ x v = v
theorem clamp_of_inBox (hce : ClampExact B) (hy : InBoxε B 0 y) : σ.clamp y = y
theorem xTrialB_inBox (hcl : ClampSpec B) (hx : InBoxε B 0 x) (z : Bool) (v : Vec σ.n) :
    InBoxε B 0 (xTrialB σ z x v)
/-- The projection keeps the step box at every tolerance: a clamped coordinate moves from `v_i`
to the box bound minus `x_i`, which BX-1 puts inside `[lo_i, up_i]`. -/
theorem stepP_inStep (hce : ClampExact B) (hb : BuildBox B ctx x) (hδ : 0 ≤ δ)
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

### B.4 The box chain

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
or, on a zeroing, `x` itself. The old form's "no pre-state hypothesis" is FALSE at `d172481b1`:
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

Why: the failure-step commit is `σ.clamp (x + v)` (F12, S:11648-11649), from any pre-state.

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
reviewed): `resume_inBox`, `rollback_inBox`, `box_step`, `box_term`, `box_reach`,
`box_reach_boxTol`, `box_run_prefix`, `hFull_le_reach` (SqpDriverBox), and in P3b `sub_box_reach`,
`returned_inBox`, `subChain_inBox`, `rs19_of_subRefines`, `box_reach_depth1`,
`box_reach_depth1_head` (SqpDriverDepth1). The internal helpers `accept_inBox_of`, `xT_inBox`,
`qsE_step`, `runMajor_box`, `box_step_of`, `box_reach_of` change their proofs. `box_reach_boxTol`
and `hFull_le_reach` are superseded by `box_reach_exact` and `h_eq_full_reach` and are relabelled
so.

| Statement | New/changed | Class |
|---|---|---|
| `accept_inBox` | changed | PROVED-later (reads BX-3, BX-4, BX-5, BX-6, QP-15, all [R]) |
| `accept_inBox_exact` | changed | PROVED-later (as above) |
| `failureStep_inBox_exact` | changed (renamed) | PROVED-later (BX-3) |
| `box_reach_exact` | changed | [C] on `hx` |
| `resume_inBox_exact` | new | PROVED-later (RS-23 [R]) |
| `h_eq_full_reach` | new | [C] on `hx` |
| the ε-statements listed | unchanged text | as before (PROVED 2026-12-17; proofs to be re-run) |

### B.5 Rg-B2

```lean
/-- B2 never fires from an in-box state (BX-4′). -/
theorem b2_none_of_boxInv (hbc : BoxConform B cfg s a) (hs : BoxInv B 0 s) : a.b2 = none
/-- **Rg-B2 along every run from an in-box start** (was [I], pending P4-RG-B2). -/
theorem rgB2_reach {s₀ s : DState σ} (hcl : ClampSpec B) (h15 : QP_15 O) (hr : RS_23 B O)
    (h0 : Init cfg s₀) (hx : InBoxε B 0 s₀.x) (hreach : ReachBox B cfg O s₀ s)
    (hb : MajorBox B cfg O c s r) : ∀ a, BoxConform B cfg s a → a.b2 = none
```

`b2_none_of_boxInv`: the prelude's `x` is `s.x` or the watchdog's `w.bx`, both in the box under
`BoxInv B 0 s`. In IEEE the claim is exact: B2's `outside_box_by_rounding` needs a coordinate
strictly outside (F28), and every iterate is exactly inside (BX-6).

| Statement | Class |
|---|---|
| `b2_none_of_boxInv` | PROVED-later (BX-4′ [R]) |
| `rgB2_reach` | [C] on `hx` |

Consequence: `RegimeU`'s B2 clause and `Regime`'s `boxProject` clause hold along every run from an
in-box start, so P4's Rg-B2 hypothesis is discharged there. A start left off the box under
`project_start_point = false` is the one way B2 can fire (major 0 only).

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
- **`boxTol`, `runTol`**: kept, relabelled "the 0.2.1 tolerances": at `d172481b1` the exact box
  holds, and they are upper bounds read only by the unchanged ε-statements.
- **`failureStep_inBoxTol`**: renamed (B.4).
- **The P3 "box FINDING"** (notes `sqp-driver-p3p5-statements.md` §1.12) stays true of the
  engines and is now irrelevant to the commits.

### B.7 Witnesses (rules 5, 6) for Part B

- **`SqpDriverBoxModel` (`bxSig`, box `[0, 1]`).** The P2 run in the box: every QP step lies
  inside its step box, so `Chg` is false at every trial and `stepP = v`: the commits, widths and
  readings are UNCHANGED. New fields: `zeroed := false`, `predT/predF1/predFl :=` the recorded
  `pred` of the same answer. `RS_23` holds on the run's `Sub` answers (`xr ∈ [0, 1]`). `ClampExact`
  holds (the clamp is `min (max · 0) 1`). Applied: `accept_inBox_exact`, `box_reach_exact`,
  `h_eq_full_reach`, `resume_inBox_exact`, `b2_none_of_boxInv`, `rgB2_reach`.
- **The old F1 refutation major becomes a projection witness.** From `x = 1` with
  `p = feasTol/2`, the commit is now `clamp(1 + feasTol/2) = 1`: a failure-step commit whose step
  the projection CHANGED (`Chg` true, `stepP = 0`). Applied: `failureStep_inBox_exact`,
  `stepP_inStep`. Non-degenerate in the projection reading, still DEGENERATE in its QP reading (the
  answer is admitted, not produced). Its old numbers witness `exact_box_refuted_at_F1_v021`.
- **`SqpDriverDepth1Model` (`wSig`, `[0, 1] × [0, +∞)`).** The sub-major's step lies inside the
  box: unchanged readings; `ClampExact` holds.
- **`SqpDriverModel`, `SqpDriverP2Model`, `SqpDriverSr2Model`, `SqpDriverZeroTolWitness`,
  `SqpDriverP5Witness2D(Apply)`** (`cmSig`, `d2Sig`: `clamp := id`, no box). Every `Ans` literal
  gains the four Part B fields (`zeroed := false`, the preds copied); `stepP = v` by
  `stepP_of_not_chg` (`id` never changes the trial). No box theorem is applied to them.
- **New hypotheses, satisfiable:** `ClampExact` ([R], `bxSig`, `wSig`), `RS_23` ([R], the P2
  run), `hx` exact ([R] under `project_start_point`, F27; the witnesses start in the box), BX-4′
  ([R]).
- **Unexercised (rule 5):** a B2 move (no witness starts off the box; BX-4′ is read vacuously); a
  zeroing (`zeroed = true`, exercised in Part C); an SOC commit with a clamped SOC step; the slack
  reset (BX-5); a box with an infinite bound; the caller step limit (a step box tighter than
  `box − x`); `hessian_mode = kLbfgsDamped`, `qp_mode = kSsn/kIpqp` (the witnesses are
  mode-agnostic); a start left off the box under `project_start_point = false`.

---

## C. Part C: the refusal, the probe, the zero step

**Every statement of Part C is expected to change within v0.2.2** (C1, C2, C3, §0.3). The refusal
and failure-step statements are drafted against `d172481b1` as it stands.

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
/-- The zero-step test at d172481b1 (S:11909-11911): it reads the post-block `step_norm`, which
is `‖p'‖`, or `0` after a zeroing; both give the same truth value (`Zt 0` holds). -/
def ZeroStep (cfg : Cfg) (x : Vec σ.n) (q : QpOut σ) : Prop :=
  q.regionLimited = false ∧ ∃ v, q.p = some v ∧ Zt cfg (stepP σ x v)
```

Every reader passes `(optS cfg s a).x` (`optState` writes no `x`, so it is `(dispS cfg s a).x`):
`firstV` (L:1236-1240), `F1v` (L:1248-1251), `acceptKind` (L:1292), `Popt` (L:1587-1588),
`eqbHandoffZero`'s guard (L:1841), `restoreVerdict`'s `why` (L:1878-1880), D1.

The zeroing guard and the zero commit point:

```lean
/-- The code's zeroing guard (S:11867-11876): changed, not region-limited, raw within tolerance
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
  probe : Bool      -- `converges_with_answer(…, mj.qs)` (S:11084), read when the main test fired
  probeE : Bool     -- `converges_with_answer(…, *elastic_answer)` (S:11358)
  cutsR : Bool      -- `next_rung`'s `window_active ∨ step_inf > shrunk_radius(Δ)` on the
                    -- REFUSED (projected) answer (S:11155-11158)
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

/-- The dispatch answer after the refusal (S:11087-11091; QIA:242-300): status numError, prices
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
/-- `ladder_usable` after the elastic refusal (S:11365). -/
noncomputable def ladU (cfg : Cfg) (s : DState σ) (a : Ans σ) : Bool :=
  by classical exact a.lad.usable && !(decide (RefEl cfg s a))
/-- `projected_zero_commit` (one flag for both tiers, S:11085, 11359). -/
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

Every read of `a.qs` after S:11096 reads `qsD cfg s a`: `Pfail`/`Popt0`'s status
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

NEW (the refusal skip, S:11638; the rest reads `a.qs`, which equals `qsD` when not refused; the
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
(S:11407-11409).

The rows that tie the recorded bits:

```lean
/-- KM-7 [R] (S:10170-10276, 13787-13825). (a) the recorded `converged` is at least the test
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

/-- EQ-5 sharpened [R] (S:12694-12700 vs S:13801): the commit's lifted prices are `σ.lift` of the
routed answer's on the dispatch basis. -/
def EQ_5L (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.lamC = (σ.lift (dispS cfg s a).eqb (qsE' cfg s a).lamE, (qsE' cfg s a).lamI)

/-- EV-10 [Hyp] (NEW; EV-9 admits nondeterminism, so this is NOT a code fact): two evaluations
at the same point give bundles the convergence test reads alike. Needed because the zero commit
re-evaluates `x` (S:11879) and refreshes it (S:12685), while the probe read the bundle held. -/
def EvRep (σ : Sig) (x : Vec σ.n) (e e' : Vals σ) : Prop :=
  ∀ le li, σ.CT x e.bundle le li = σ.CT x e'.bundle le li

/-- QP-17 [R] (S:11867-11876): the recorded `zeroed` bit is the zeroing guard. -/
def QP_17 (cfg : Cfg) (s : DState σ) (a : Ans σ) : Prop :=
  a.zeroed = decide (ZeroesTrial cfg (dispS cfg s a).x (qsE' cfg s a) (pzFlag cfg s a))

/-- QP-16 [R] (S:11077-11096, 11151-11165; QIA:242-300): the refused answer's readings. On a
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
| **QP-10b** (new) | `qp-subproblem.md` | `region_limited_after_pins` on an answer equals QP-10's `regionLimited` of the same answer | S:7230-7249 vs S:7206-7226, 11545, 11553-11554 | [R] |
| **QP-16** (new) | `qp-subproblem.md` | the refusal transform `qsD` and the refused answer's readings `cutsR`, `fpR`, `seedR` | S:11077-11096, 11151-11165; QIA:242-300 | [R] |
| **QP-17** (new) | `qp-subproblem.md` | the zeroing guard ties `zeroed` | S:11862-11876 | [R] |
| QP-5 | `qp-subproblem.md` | `retryable` and `inBoxTol` read the POST-REFUSAL answer (projected step on a refusal); BX-2 as an iff on it | S:1314-1333; 11642, 11708-11709 | [R] |
| QP-14 | `qp-subproblem.md` | the raw `QpOut.pred` is read on no decision path (BX-7) | S:11651-11652, 11757-11758, 11885-11886 | [R] |
| EL-1 | `elastic-ladder.md` | `Eg` reads the post-refusal status and the kept counters | S:11119-11148, 11215-11221, 11282-11283 | [R] |
| **EL-11** (new) | `elastic-ladder.md` | the elastic probe and refusal at `h ≤ feasTol`: `ladU`; the candidate suppressed; the refused row's norm projected | S:11335-11371, 11400-11409 | [R] |
| **KM-7** (new) | `kkt-measurement.md` | `CT` shared by the top-of-loop test and the probe | S:10170-10276; 13787-13825; 9532-9550 | [R] |
| EQ-5 | `equality-basis.md` | sharpened to `EQ_5L` (`σ.lift` on the dispatch basis, shared with the probe); a reduced basis's lift runs a `K` solve | S:12694-12700; S:13801; EBC:1236-1272, 651-684 | [R] |
| **EV-10** (new) | `model-evaluation.md` | repeatability of the convergence test's reading at a re-evaluated point | S:11879, 12685 vs S:13807 | [Hyp] |
| EV-8 | `model-evaluation.md` | on a zeroing the trial is `x` itself, evaluated afresh and refreshed | S:11879, 12682-12685 | [R] |
| SO rows | `second-order-probe.md` | every evaluation point `on_box`; `box_differenced_hv` zeroes the coordinates passed as held, which the large tier passes as the strong ones only (C6 code item pending) | SO:222, 608, 711, 727, 736, 857-883, 1137-1161, 1415-1485; SOH:192-212 | [R] |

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
- **D3 `plain_commit_step_floor`** (P5Zero:310-315): statement text unchanged
  (`min cfg.Δmin cfg.qpFeasTol ≤ ‖s'.x - (optS cfg s a).x‖`); it reads the restated `HonestRL`
  (Part B) and the restated `ZeroStep`. Proof: `s'.x − x = stepP x v` (`add_stepP`, `zeroed`
  false at a plain commit), and `¬ZeroStep` gives `¬Zt (stepP …)` when not region-limited.
- **D4 `sr2_zero_dichotomy`**: statement text unchanged; its zero-step disjunct now includes the
  probe route, whose next major is the converged finish under C.5's hypotheses.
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

/-- A refused answer is never offered as a failure step (S:11638). -/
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
at ANY `h` on a certificate row refusal (`any_h_row_refusal`, S:11140-11148), and the refusal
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
/-- **The probe-pass zero commit** (S:11084-11085 or S:11358-11359, then S:11869-11876,
S:11983-11987, commit S:12682-12700): unless Z0 or the commit's stop poll, the leaf is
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
otherwise); (iii) no B2 move at major `k` (`hnoB2`; a fact past major 0 and at major 0 from an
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
| `plain_commit_step_floor` (D3), `sr2_zero_dichotomy` (D4) | text unchanged | as before ([C] for D4; D3 reads `HonestRL` [I]) |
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

### D.1 Independence of Parts A and B from Part C (checked)

**The check.** The Part C definitions are: `Zt`, `ProjZero`, `ZeroStep` (changed), `ZeroesTrial`,
`zeroPt`, `PZmain`, `RefMain`, `PassMain`, `qsD`, `RefEl`, `PassEl`, `ladU`, `pzFlag`, `qsE'`,
`F1pre` (changed), `KM_7`, `EQ_5L`, `EvRep`, `QP_16`, `QP_17`, `Sig.CT`, `Sig.lift`, and the `Ans`
fields `probe`, `probeE`, `cutsR`, `fpR`, `seedR`. A text search of §A and §B (2026-12-18) finds
none of the NEW names. The CHANGED names occur only as follows: `qsE'` twice, in the docstring and
comment of the interface `qsV` (below); `F1pre` twice, in the quoted `AnsOk` F1 clause, where it
is the pin's definition and Part B changes only the evaluation point (Part C later adds the
major's start state to the call). `ZeroStep` does not occur. Part A names no Part B definition
(`stepP`, `Chg`, `ClampExact`, `xTrialB`, `qsV`, `zeroed`, `predT`, `RS_23`, `BoxConform`: no
occurrence in §A).

**The interface.** Part B reads two names whose VALUE Part C fixes: `qsV` (defined in Part B as
`qsE a`, the 0.2.1 routed answer; Part C re-points it to `qsE'`) and the RECORDED bit
`Ans.zeroed` (defined in Part B; Part C's QP-17 ties it to the code's guard). Every Part B
statement holds for every value of these two names: the box proofs read only "the routed answer
has some step `v`" and "the trial point is `x` or the clamp".

**Proof dependence (disclosed).** Part B's proofs walk `runMajor`, whose cascade Part C edits (the
refusal split, the elastic refusal, the new guards). A Part C change therefore re-runs Part B's
proofs; it does not change Part B's statements, provided the trial point stays of the form
`xTrialB` and the failure-step commit stays a clamp. The one Part B lemma that touches the
cascade is `commitPoint_shape`.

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
  can commit that `x`, and B2 can fire at major 0 (the CHANGELOG exception, C7 code item pending).
- **C-G1 = C1, C-G2 = C2, C-G3 = C3** (§0.3), each expected to change within v0.2.2.
- **C-G4 (the shrink rung).** Not offered for a refused projected-zero step only when
  `Δ/2 ≥ ‖p'‖∞` (`refused_no_shrink`); at a radius below `2·qpFeasTol` it can be.
- **C-G5 (KM-7's caller row).** The probe's caller-unit gate reads `mj.caller_row` measured
  before B2 (F20); KM-7(c) is exact only when no B2 fired (`hnoB2`). `CT` as a function of
  `(x, bundle, λ)` assumes the caller row is a function of `x` and the bundle at the solve's
  fixed scaling.
- **C-G6 (EV-10).** Not a code fact: EV-9 admits a different bundle at each evaluation.
- **C-G7 (no probe-pass counter).** The probe route increments no counter (F30); until the
  pending counter exists, a trace cannot tell a raw-zero commit from a probe-route commit except by
  recomputing `ProjZero` (P4-ZS-READ, KM-7's trace).
- **C-G8 (the certified fallback).** The main refusal excludes the certified fallback above
  `feasTol` (S:11080), where the zero step is zero-elastic exhaustion instead; the refused
  fallback's ladder outcome is not yet marked unusable (C8 code item pending).
- **C-G9 (the held coordinates).** `box_differenced_hv` zeroes the strong coordinates only
  (F29); held-weak coordinates carry the projection's roundoff (C6 code item pending). Inside the
  restoration oracle; no theorem here reads it.
- **C-G10 (raw readings that remain).** `regionLimited`, `tr_active`, `cap_binding`, the census,
  F1's `‖v‖ > 0` and `next_rung`'s main-answer read on the elastic route are raw by design.
- **A-G1 (`hmem` after the watchdog revert)** is not a fact (A.4).
- **Unchanged gaps of the earlier batches** (FP-6 on the build's step box, FP-7, FP-9, the
  effective box, `FunnelStrategy` only, exception unwinding out of scope) stand.

### D.3 Found while writing these statements (corrections to the draft statements that preceded this note; that draft is not in the repository, and every item below is stated in full here)

1. **Row id collision.** The draft's new elastic row "EL-7" collides with the existing EL-7
   (projected duals, `elastic-ladder.md`). The new row is **EL-11**.
2. **`refused_routes` was false as drafted.** It omitted the failure exit (T12, reachable when
   the failure budget is spent: S:11803-11810) and the E3 route: a refused main answer can enter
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
   answer; the offer skips a refused answer (S:11638), so it always reads `a.qs`.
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
11. **`box_differenced_hv`** zeroes the strong coordinates only, not "held" ones (C-G9).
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
    (S:11140-11148), and the refusal keeps the answer's counters (QIA:275-276). So "at a feasible
    point: floor exit or G2" holds only when that route is not taken; `refused_feasible_routes`
    takes `a.eg = false` as a hypothesis, and the route is recorded under C2.

Anchors that differed from the draft: `project_step_onto_box` S:1400-1449 (not 1450);
`region_limited_after_pins` S:7230-7249; `release_step_limit_pins` S:7206-7226; the start clamp
S:4536-4539 in the block S:4510-4540 (S:4513 is the gate); `outside_box_by_rounding` S:3125-3144;
the hand-back S:8333-8343; the resume block S:8728-8775; B2 S:10464-10498; the SOC trial
S:12134-12154; the commit's SOC branch S:12659-12669 and direct branch S:12670-12703 (the draft had
one range 12659-12703); `EqualityBasis::lift` EBC:1236-1272, `solve_k` EBC:651-684; SOH:192-212;
`converges_with_answer`'s lift S:13801 (the draft had 13798-13800); the watchdog's call
S:9998-9999.

### D.4 Counts and next steps

| | Part A | Part B | Part C | Total |
|---|---|---|---|---|
| New theorems | 15 | 11 | 8 | 34 |
| Changed theorems | 2 (`resumeStep_widens`, `regime5_combined_count`) | 4 (`accept_inBox`, `accept_inBox_exact`, `failureStep_inBoxTol` → `failureStep_inBox_exact`, `box_reach_exact`) | 1 (`zero_step_leaf`) | 7 |
| Docstring or meaning only | 2 (`sq1_combined_count`, `sq1_combined_bound`) | 0 | 2 (`plain_commit_step_floor`, `sr2_zero_dichotomy`) | 4 |
| Retired (restated as historical) | 0 | 1 (`exact_box_refuted_at_F1` → `exact_box_refuted_at_F1_v021`) | 0 | 1 |
| Relabelled theorems | 5 (`gate_rebase_bound`, `gate_contract`, `gate_widen_iff`, `gate_uniform_iff` as facts of Eq. (13) alone; `reduction_run_never_widens` as the 0.2.1 resume) | 2 (`box_reach_boxTol`, `hFull_le_reach`, superseded) | 0 | 7 |
| Relabelled definitions | 0 | 3 (`EngineExactBox`, `boxTol`, `runTol`) | 0 | 3 |

By class, the 41 new and changed theorems: **PROVED-later 34**; **[C] 7**
(`regime5_combined_count`, `box_reach_exact`, `h_eq_full_reach`, `rgB2_reach`,
`refused_retryable`, `refused_no_shrink`, `passZero_next_converged`, the last titled a conditional
schema). New rows: **[R] 10** (BX-3′, BX-4′, BX-6, BX-7, RS-23, QP-10b, QP-16, QP-17, EL-11,
KM-7) and **[Hyp] 1** (EV-10). Changed rows (all [R]): RS-8, BX-1..BX-5, QP-3, QP-5, QP-14,
EL-1, EL-5, SOC-5, SOC-6, RS-19, EV-8, EQ-5 (→ `EQ_5L`), SO-3; the worklist item P4-RG-B2.
Part C's 8 new and 1 changed theorems, and its 6 new rows, are expected to change within v0.2.2.

Next steps after review: type-check every signature with `sorry` bodies in a scratch file outside
the repository; then Part A, Part B, Part C in that order, each with its witnesses; the final
anchor pass at the later code commit (§0.1).

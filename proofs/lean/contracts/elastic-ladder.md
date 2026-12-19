# Contract sheet: `Lad`, the elastic ladder's QP outcomes

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README "Independent review of the base sheets"). Abbreviations are in `README.md`.

**Bounds re-pin to `af040ad00` (UNREVIEWED (bounds re-pin statements, 2026-12-18)).** The rows marked so below are re-pinned to the final code pin `af040ad00` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`; final anchor pass done, README correction 40); every other row keeps pin `907091f84`.

## Scope

The elastic route of design §1.5.d (S:10916-11269). The entry guard `Eg` and the E1/T8/E2/E3
split are driver code the model transcribes. The ladder run itself (`run_elastic_ladder`,
S:2107-…, SI:1015) and the IPQP certified fallback's report (`mj.fallback_report`) are the
oracle. `elastic_project` (SER:221-261) is a function the model may transcribe or keep opaque. Its
two facts the model needs are rows EL-4 and EL-7.

## Lean signature (text, not compiled)

```lean
structure LadReport (n : ℕ) where
  usable    : Bool             -- report.usable (S:2404, 2416; EL-3)
  weightExh : Bool             -- report.weight_exhausted (S:2417; EL-6)
  pE        : Option (Vec n)   -- p_elastic: original-variable block (Zero(n) if not optimal, S:2374-2375)
  proj      : QpOut n          -- elastic_project(…): the answer routed on when usable (E3);
                               -- proj.status is the final rung's status (SER:225; EL-4)

def ladOracle : QpIn n → QpOut n → LadReport n → Prop   -- pre-dispatch input, the dispatch's answer
```

Aligned with `LadReport` and `Oracles.lad` (`SqpDriver.lean` §6) 2026-12-18 (review). The P0 text
had a `status` field, the flags `closed`, `reduced`, `promisesF`, a `work` pair, and the inputs
`window` and `fallback`; none has a Lean counterpart:

- the final rung's status is read only through `proj.status` (SER:225), and `closed`, `reduced`,
  `promisesF` only through `usable` (EL-3);
- the work is not modelled (as QP-8);
- the window `min(Δ, qp.trust_region_radius)` (S:11092) is a function of the input's `Δ` and the
  options, so it is not a separate argument;
- whether the ladder result came from the IPQP certified fallback is the dispatch answer's bit
  `QpOut.fallback` (S:10790), not an input: one relation covers both sources (EL-2), and it takes
  the PRE-dispatch input, which carries the pending rung (`Oracles.lad`'s docstring).

## C++ anchors (verified at `907091f84`)

Entry predicates: S:10916-10945, 11012-11018, 11079-11080. Ladder call: S:11092-11105. Stop
poll: S:11106-11108. Seams: S:11111-11120. Not usable: S:11126-11263. Usable: S:11265-11268.
Report: SI:910-958. Flags and `usable`: S:2395-2404, 2416; `weight_exhausted`: S:2417. Elastic build box: SER:63-76. `elastic_project`:
SER:221-261. Restoration trigger: FH:475-497.

**Scope of EL-5: `advanced.elastic_rung_engine = kWalk`** (the default, SOPT:240; scoped
2026-12-18 at the final review of the P3-P5 package). The rungs are solved by the walk, and EL-5's
[R] engine reading is the walk's terminal certificate. Under the experimental `kTier`
(SOPT:232-233), `solve_elastic_rung_on_tier` (S:1993-2037) hands each rung to the interior-point
kernel and marks it `kOptimal` by `ipqp_exit_is_a_usable_step` (S:2018-2020), with no box
certificate; EL-5 is not claimed there, and no P3-P5 statement covers a parent run under `kTier`.
The option is read only by `elastic_rung_tier` (S:12798-12808), for both ladder call sites (the
`kIpqp` arm's certified fallback and the direct ladder); the restoration sub-driver forces `kWalk`
(S:7651).

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| EL-1 | **Entry (transcribed).** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), UNREVIEWED (bounds re-pin statements, 2026-12-18): the tests read the POST-REFUSAL answer (QP-16) with its kept counters: `linearization_violated` S:11126-11128, `e2_termination_to_elastic` S:11129-11134, `bound_refusal_to_elastic` S:11147-11155 (its row-refusal branch fires at any `h`, S:11147-11148), `rungs_exhausted_to_elastic` S:11222-11228, entry S:11289-11290. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* `Eg := status = infeasible ∨ e2ToElastic ∨ boundRefusalToElastic ∨ rungsExhaustedToElastic`, with each predicate as at S:10916-10945 and S:11012-11018. Their inputs (completed 2026-12-18 at the review): the answer `mj.qs` (its status, its step through `qp_failure_is_retryable`, and the diagnostic counters `dep_blocker_terminations`, `zero_motion_cap_hits`, `dep_certificate_rejections`, `certificate_row_refusals`, `certificate_bound_refusals`, S:10921-10923, 10938-10945), `walk_owns_this_qp`, `stop_phase_on_qp_failure_`, `st.qp_failures_in_a_row`, the built subproblem `st.qp` (its box, read by `qp_failure_is_retryable`, S:10945, 11017), `linearization_violated` = `h(st.ev) + box_l1(st.x) > feasTol` (S:10916-10918), the options `common.feasibility_tol` and `advanced.max_consecutive_qp_failures`, and `next_rung()` (S:10948-10962) with its own inputs: `st.retry_rungs_used`, the answer's `tr_active` and step, `shrunk_radius(st.delta)`, `st.last_solve_warm_nonempty`, `walk_owns_this_qp`, the dependent/zero-motion counters and `qp.primal_regularization`. [R] | S:10916-10962, 11012-11018, 11079-11080 | yes: **TRACE @ S:11079, before the test** (so a major with `Eg` false is traced too): each of the four disjuncts and their inputs above (with REC-eg and REC-rung-in); the replay recomputes each predicate from its inputs and the options, not only the disjunction, and checks `row.ladder.entry` (S:11082-11086) on the majors that enter | E1, T8, E2, E3 |
| EL-2 | **The source of the report.** `report := fallback` if the IPQP fallback produced one, else `run_elastic_ladder(qp, seed = qs, window = min(Δ, qpRad))`. [R] | S:11092-11105; S:2126 | yes: **TRACE @ S:11109**: `mj.fallback_report` engaged at S:11098, and the delta of `st.out.counters.elastic_activations` across S:11098-11105; the replay asserts that the delta is 0 iff the fallback's ladder result was consumed and is at least 1 otherwise (`++elastic_activations` is inside `run_elastic_ladder`, S:2126, so a consumed result adds none). Restated 2026-12-18 at the review: the earlier check, `ladder.entry == kIpqpFallback` iff a fallback report was used, was near-tautological, since `entry` is computed from the same `mj.fallback_report` (S:11083) | E3 |
| EL-3 | **Usable means an optimal final rung plus a reason.** `usable ↔ status = optimal ∧ (closed ∨ reduced ∨ promisesF)`. `promisesF ↔ status = optimal ∧ pred(qp, pE) > 0`, where `pred` is `qn->predicted_decrease(qp, p_elastic)` when the quasi-Newton bridge is present (`hessian_mode = kLbfgsDamped`) and `predicted_decrease(qp, p_elastic)` otherwise (S:2401-2403; the quasi-Newton form added 2026-12-18 at the review). [R] | SI:913-921; S:2395-2404, 2416 | yes: **ASSERT @ S:11110**: `report.usable == (report.qp_status == kOptimal && (closed‖reduced‖promises_f))` | E1/T8/E2 vs E3 split |
| EL-4 | **A usable report is routed as an optimal QP answer.** `usable → proj.status = optimal`, because `elastic_project` copies the final rung's status (SER:225). So after E3 the major always enters §1.5.f and never §1.5.e. [R] | SER:225; S:11265-11268 | yes: **ASSERT @ S:11268**: `mj.qs.status == kOptimal` | the `Π_fail → ¬Eg` simplification in the label table; design §1.5.d E3 |
| EL-5 | **Box ∩ window, within the engine tolerance (relative).** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: as QP-3, no longer consumed by the box invariant (the E3 trial is projected, BX-6); re-purposed for the projection's perturbation. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* *Re-pinned to `907091f84` and RESTATED 2026-12-17 (P3 review fix round): the exact form is NOT supported. REVIEWED 2026-12-18 as restated, at `elastic_rung_engine = kWalk` (scope above).* The x-block bounds of every rung are `lo_i = max(qp.lower_i, c_i - w)` and `up_i = min(qp.upper_i, c_i + w)`, with `c_i = clamp(0, lower_i, upper_i)` and `w` = the window (no window when `w = ∞`) [R SER:63-76]; they only tighten the step box toward the clamped origin. On a usable ladder the projected step `proj.p = qs_e.x.head(n)` (SER:230) is off the step box by at most `εQP · max(1, |bound|, m)` per violated bound, `m` the elastic QP's own `‖x‖∞` (slacks included, and under `hessian_mode = kLbfgsDamped` the lift's auxiliaries too, the rung solve going through `QnLiftBridge::solve`, S:2011, 2190; so `m ≥ ‖pE‖∞`) (`EL_5 B εQP O`, `SqpDriverBox`; since the second review fix of 2026-12-17 QP-3 and SOC-6 take this same form); `εQP` as QP-3. [R] build and projection; [R] engine on the walk (the terminal certificate and the `kInexact` promotion, as QP-3; the rung window implies the reading, `rel_lower_of_tighter`), which holds when `advanced.elastic_rung_engine = kWalk`, the default (SOPT:240); under `kTier` the row is not claimed (scope above). | SER:63-76, 221-262; S:11265-11268; S:1993-2037, 12798-12808; SOPT:232-240 | yes: **ASSERT @ S:11110** (`907091f84`): the relative reading at `epsQP` on a usable ladder (FP-6 on top) | P3 (`SqpDriverBox`): `QpBox` → `accept_inBox` (E3's projection, through `qsE_step`) and the invariant theorems |
| EL-6 | **Weight exhaustion implies an optimal final rung.** `weightExh → status = optimal`: `run_elastic_ladder` sets `weight_exhausted = (qs_e.status == kOptimal && exhausted_exit)` (S:2417), and `elastic_project` copies that status into `proj` (SER:225). The driver reads it only through `elastic_step_requests_restoration` (S:11655-11657; FH:489-497). [R] (Re-cited 2026-12-18 at the review: SI:922-933 is the field's doc comment, not code.) | S:2417; SER:225; S:11647-11661; FH:475-497 | yes: **ASSERT @ S:11110**: `report.weight_exhausted → report.qp_status == kOptimal`, on every ladder result the driver reads. (Moved 2026-12-18 at the review from S:11268, which sits on the usable branch, where the conclusion already holds by S:2404, so it could never fail.) | the elastic restoration override (verdict micro-step); SE-1 N1 route predicate `onRoute k` |
| EL-7 | **Projected duals are zero unless the relaxation closed.** `proj.λ = 0` unless `closed`, and `trActive` is re-derived from the rung's bound states against the caller's bounds (SER:239-258). [R] | SER:232-258 | yes: **UNIT** on `elastic_project` with `carry_multipliers = false`: all of `lambda_e`, `lambda_i` and `z` are zero | C1 (`λ := qs.λ` on an E3 commit is 0 unless closed); QP-10 for E3 majors |
| EL-8 | **A non-usable ladder ends or continues the major only through E1, T8 or E2.** Its `pE` is used only as a restoration candidate `clamp(x + pE, l, u)`, when `pE ≠ 0` and `restoration_elastic_seed` (S:11154-11163). [R] | S:11126-11263 | yes: **TRACE**: labels `LADDER_RUNG`, `LADDER_FEASIBLE_EXIT`, `LADDER_RESTORATION/*` (see the labels file) | E1, T8, E2 |
| EL-9 | **Stop is polled once, after the ladder.** `stop_flag_set(qp_stop_)` after the ladder leads to T7 (S:11106-11108). The ladder itself has no other exit to the driver. [R] | S:11106-11108 | yes: **TRACE**: label `STOP/LADDER` | T7 |
| EL-10 | **Production scope.** The seams at S:11111-11120 force `usable := false` in the test build only. Since the relation already admits `usable = false` at any input, every seam behaviour is a relation behaviour. [R] The ladder body has three more test-build seams (completed 2026-12-18 at the review): `corrupt_elastic_rungs` (S:2209-2213; the corrupted answer is then demoted by the guard at S:2218), `off_rows_rungs` (S:2359-2364; it replaces a rung's step) and `report_reads_slacks_only` (S:2388-2390; it drops the rung residual from the violation bound). The same argument applies: each is compiled only under `HVEN_TESTING` and writes only the ladder's own output, and the rows are production-build statements, so none of them is claimed for a run with one of these seams armed. Totality and non-vacuity are as in QP-11. [I] | S:11111-11120; S:2209-2213, 2359-2364, 2388-2390 | **NOT ASSERTABLE** in its totality half (as QP-11). The seam half is a code-structure fact. | scope |
| EL-11 | **The elastic probe and refusal** (UNREVIEWED (bounds re-pin statements, 2026-12-18), pin `af040ad00`; expected to change within v0.2.2). Only when the ladder is usable and `row.violation_l1 ≤ common.feasibility_tol` (S:11345): the projected answer is tested with `projection_zeroes_step` (S:11361-11364); a passing probe (`converges_with_answer`, S:11365) sets `projected_zero_commit`; a failing one projects the elastic answer in place, sets `ladder_usable := false` (S:11374, `ladU`), and is counted; the refused row reads the projected norm (S:11409-11410) and the exhausted ladder offers no restoration candidate (S:11416-11418). Above `feasibility_tol` no test runs: a projected-to-zero elastic step is zero-elastic exhaustion (S:11942-11946). [R] | S:11342-11380, 11409-11418, 11942-11946 | yes: **TRACE @ S:11380**: the gate, the test's conjuncts, the probe's verdict, `ladder_usable` after; and @ S:11418 `have_p` | `RefEl`, `PassEl`, `ladU`, `qsE'`, E2's candidate, `zero_step_leaf` (bounds re-pin Part C) |

**Counts: 11 rows. 10 assertable, 1 not assertable.** (EL-11 added UNREVIEWED (bounds re-pin statements, 2026-12-18); they were 10 and 9. The draft name EL-7 for it was taken.)

## NOT promised (condition 4)

- **The ladder is usable**, or closes, or reduces the linearized violation.
- **NOT covered: `elastic_rung_engine = kTier`** (2026-12-18). A tier-solved rung is `kOptimal`
  on `ipqp_exit_is_a_usable_step` (S:2018-2020), with no box certificate, so EL-5's engine half
  is not established for it, and the P3-P5 statements do not cover a run with `kTier`.
- **`weightExh` means the step minimizes the linearized violation in the radius.** SI:928-932 says
  explicitly that it "is evidence, not a proof". This is why SE-1's route half stays a
  hypothesis (design §3c).
- **The elastic step reduces the true `h`**, or is accepted by the funnel.
- **`promisesF` means descent on `f`** at the trial. It is a model prediction only.
- **The route stays elastic at smaller radii.** This is the design §3c N1 route hypothesis. It is
  empirical and oracle-dependent, and it stays a named hypothesis.
- **`elastic = true` only after E3.** [R S:10790]: `elastic_applied` starts **true** whenever
  the IPQP fallback produced a report, even if `Eg` is false. That is a second source of
  `Maj.elastic`, not covered by design §1.5.d's E3 row.

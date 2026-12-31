# hven machine-trace schema v1

The JSON-lines event stream `hven::JsonLinesTraceSink` writes
(`include/hven/trace/json_lines_trace_sink.h`, `src/trace/json_lines_trace_sink.cpp`). **This document is the
schema.** It replaces `docs/trace-schema-v0.md` for every stream written from M8 on; v0 stays as the
schema of the frozen artifacts under `docs/notes/data/**` (v0 §8's pointer to this page is its only
change). The design is `docs/notes/2026-11-m8-tr1-trace-spec.md`; where this page and the code disagree,
the code (with its goldens) is the authority and this page is wrong.

Measured on MKL / Linux. A backend-dependent value read on Apple/Accelerate is **UNOBSERVED**, never
inferred (CLAUDE.md section 6). Counters and statuses in a stream are assertable; every wall-clock field
is informational (CLAUDE.md section 7).

`JsonLinesTraceSink::kSchemaVersion` is 1.

## 1. Envelope

Every line is one JSON object, `\n`-terminated. The first six keys, in this order:

| key | type | meaning |
|---|---|---|
| `v` | int | **1.** A reader rejects any other value. |
| `ev` | string | the record name (section 3) |
| `seq` | int | per SINK, from 1, +1 per line attempted |
| `sid` | int | per-sink ordinal of the enclosing depth-0 `solve.begin`, from 1 (0 before any begin). A solve that throws writes no `solve.end`; its `sid` has a begin and no end, and the next solve takes `sid + 1`. A reader treats that `sid` as an aborted solve, not a malformed stream. The engine tells the sink about the exit (`TraceSink::on_solve_abort()`, non-emitting, once per solve level that began), so the next solve on the same sink starts at `depth` 0 with no recovery call; there is no `reset_nesting`. |
| `depth` | int | enclosing SQP solves; 0 on the interior-point engine, whose restoration runs in place |
| `eng` | string `ipm`/`sqp` | which engine wrote the line |

## 2. Types, absence, text

v0 section 2 carries over: `{:.17g}` doubles; `"nan"`/`"inf"`/`"-inf"` strings for a non-finite
MEASUREMENT; int64 integers; lower-snake enum strings; RFC 8259 escaping; no `"unknown"`. Rules v1
tightens:

1. **A field the emitting site did not compute is `null`.** Never a default, sentinel or projection.
2. **No vector-valued field.** Vectors belong to the callback (`IterationPayload`).
3. **Units.** A double is on the caller's objective scale unless its row says "engine scale". Keys ending
   `_seconds` are wall-clock. Only `solve.end`,
   `ipm.phase.exit`, `ipm.kkt_analysis` and the SQP `iter` row's `diagnostics.sqp.elapsed_seconds` carry them, so a deterministic solve's stream is byte-reproducible once those keys are masked.
   `solver_initialized` carries no milliseconds on the wire; a byte comparison drops that one kind.

## 3. Records

| `ev` | eng | one per |
|---|---|---|
| `solve.begin` | both | accepted public call (refused arguments write nothing) |
| `iter` | both | iteration row |
| `message` | both | diagnostic occurrence |
| `solve.end` | both | normal return (an exception writes none; the sink is unwound by `on_solve_abort()`) |
| `ipm.phase.begin`, `ipm.phase.end`, `ipm.phase.exit` | ipm | phase that ran |
| `ipm.kkt_analysis` | ipm | `init_impl` |
| `qp.mode`, `ipqp.iter`, `ipqp.reg`, `ipqp.restart`, `ipqp.route`, `ipqp.certify`, `ipqp.escape`, `fallback.verdict` | sqp | as v0 sections 4.4-4.11; **bytes unchanged after the envelope** |

### 3.1 `iter`

`{envelope, core..., "ipm":{...}, "diagnostics":{"ipm":{...}}}` or `{envelope, core..., "sqp":{...},
"diagnostics":{"sqp":{...}}}`; exactly one engine block, and `diagnostics` holds exactly that engine's
object. C++: `IterationRecord { core; std::optional<IpmIterationInfo> ipm; std::optional<SqpIterationInfo>
sqp; IterationDiagnostics diagnostics; }` (`hven/solver/iteration_record.h`). The `ipm` / `sqp` block is
the STABLE block: the same type the iteration callback's `IterationEvent::ipm` / `::sqp` carries, frozen
with this schema. `diagnostics.ipm` / `diagnostics.sqp` (`IpmIterationDiagnostics` /
`SqpIterationDiagnostics`) is the unstable remainder of the row (M8; before it, every
key below sat in the one engine block).

**A row is the STATE at its point plus the STEP that REACHED it, on both engines** (IPOPT's and SNOPT's
iteration-log convention; M8). INTERIOR-POINT: The record of point k carries the residuals, objective, `mu`
and multiplier maxima AT x_k, and the step members of the attempt that ended at k: `step_norm`,
`accepted`, `soc`, `watchdog`, the `ipm` block's alphas, regularizations, inertia corrections and
line-search trials, and the diagnostics' `alpha_scale`, `alpha_*_boundary`, `regularization_primal_total`,
`proximal_primal`, `perturbed_pivots`, `merit`, `merit_penalty_*`, `first_rejected_trial`,
`theta_first_rejected`, `eval_exceptions`. A phase's first row has every step member `null`. STATE members
never shift: `rolled_back` (set on the row AT the restored point: the attempt ending here was undone) and
`factorizations` (the count when the point was reached). The callback event, the history row, the trace
line, `best_iterate` and the console line are built by one builder and carry the same values (identity 5).

SQP: the record of point k carries `f`, the residuals, `trust_radius` (the radius AT the point: the one
the next attempt's subproblem is solved at), `violation_l1`, `watchdog` (the watchdog restored this point),
`rolled_back` and `factorizations` (the count when the point was reached) as STATE, and as step members the
ATTEMPT that ended at k -- the subproblem solved at the previous record's point and the step test's verdict
on it: `tier`, `step_norm`, `accepted`, `soc`, every other `sqp` member and every `diagnostics.sqp` member but
`elapsed_seconds`. An ATTEMPT includes a rejected trust-region attempt and a failed QP: its record is the next
one, at the unchanged point, with the rejected verdict and `step_norm` 0. The first record of a solve (and of a
restoration phase) has every step member `null` (`tier` and `mode` are then the configured QP tier).
`step_norm` is `||x_k - x_(k-1)||_inf` over x in the caller's units, measured between the two records' points
(at depth 1, over the phase's x-block). `rolled_back` sits on the record AT the point a non-finite rollback
restored (as on the interior point); before 12b-2 the SQP set it on the abandoned point's row.

**The restoration hand-back (12b-2).** No row is inserted. The depth-0 record at the point P' a restoration
phase handed back carries, as its step members, the transition that reached P': `tier` `rest` (with
`recovering` false: the point itself is not in restoration), the triggering attempt's QP facts (`qp_status`,
`qp_inexact_reason`/`_disposition`, minor iterations, `elastic`, ...) and its own `verdict` (`restore` for the
funnel's request or an exhausted elastic ladder, `reject` at the radius floor), `accepted` `null`, and
`step_norm` = `||P' - P||_inf` over the whole phase. Read it as: the step that reached this point
was a restoration, entered because the attempt whose QP facts are shown failed. The phase's own rows keep
their structure: depth 1, their own `iteration` count from 0, the phase's first row stepless, and they are
emitted BEFORE the parent's record of P (the parent pushes P's row once the phase has returned).

**The terminal record (12b-2).** An attempt that ENDS the solve reaches no new point, so it would otherwise sit
on no record. One more record is pushed at the SAME point, exactly like a rejected attempt's record: the state
repeated, the terminating attempt's step members, `step_norm` 0, `accepted` not true. It is pushed on every
exit an attempt decides -- a subproblem failure (including the minor-iteration cap and a non-finite
subproblem), the trust-region floor, and a restoration phase that ends the solve or is refused (then `tier`
`rest` when a phase ran, with the triggering attempt's QP facts and verdict) -- and on no other:
not on convergence, a limit, a stop or a non-finite point, where no attempt was made from the last point (a
stop polled after an attempt was judged discards that attempt before anything is committed). It is one extra
history row on those exits only; `counters` (`major_iters` included) do not count it, and a callback's
`kStop` on its event is a no-op (the exit was already decided). The same holds at depth 1 for an attempt that
ends a restoration phase.

**The interior-point terminal record (12b-3).** The same rule on the interior point. Its loop computes the
attempt from x_k (factorization, inertia correction, direction, line search) before the exit test, so the
attempt's facts are stored with x_k and reach a record only as the NEXT record's step members. When the
attempt itself decides the exit, one more record is emitted at x_k: the state repeated, and as step members
that attempt -- its factorization facts (regularization, inertia corrections, perturbed pivots, evaluation
failures) and, when a line search ran, its line-search facts with the length taken (0) and `accepted` false.
The exits: a factorization the inertia correction could not fix with nothing left to try (`numerical_error`),
a factorization that left no numerics (`numerical_error`; no direction, so `step_norm` and the line-search
members are `null`), a non-finite direction (`diverging`; likewise `null`), a line search none of whose
trials could be evaluated (`numerical_error`, stop reason `evaluation_failure`), and a no-numerics
factorization or an un-evaluable line search that stops the solve at an acceptable iterate (`acceptable`). Convergence, a stalled stage, the
iteration cap, a restoration phase that ends locally infeasible, a stop and a non-finite point make none:
the state or a budget decided those exits (the attempt the cap's or a stall's iteration computed is
discarded unrecorded, as on the SQP). It is outside `iterations` and every counter; a callback's `kStop`
on its event is a no-op. One per phase at most, and emitted before a `return_best` substitution, so its
event describes the point the record does.

Core, in wire order:

| key | type | IPM | SQP | `null` when |
|---|---|---|---|---|
| `iteration` | int | per phase, restarts at 0 each phase; **not contiguous** (five `pop_back` sites) | history index; restarts at 0 per depth-1 sub-solve | never |
| `recovering` | bool | restoration active at this iterate | `depth >= 1` | never |
| `tier` | enum `bar`/`ipqp`/`ssn`/`walk`/`elastic`/`rest` | `bar`, `rest` while recovering | `rest` at depth 1 and on a hand-back record; `elastic` if the elastic tier supplied the attempt that ended at the point; else that attempt's dispatch arm (the configured arm on a first record) | never |
| `f` | double | `prim_obj / obj_scale` when the declared objective was measured | `SqpIterate::f` at depth 0 | recovering; phases that never evaluate it |
| `f_recovery` | double | `prim_obj` while recovering | `SqpIterate::f` at depth 1 | not recovering |
| `stationarity` | double | `kkt_inf` (the scaled problem's units: exactly what `converge_check` compares with `optimality_tol`) | `SqpKkt::stationarity` as measured on the engine's scaled problem (what the convergence test compares with `optimality_tol`) | never (`"nan"` if non-finite); IPM: 0 on a solve-equations phase's row outside restoration means not measured |
| `feasibility` | double | `max(econ_inf, icon_inf)` (each compared with `feasibility_tol`) | `SqpKkt::feasibility`, engine units (compared with `feasibility_tol`) | never |
| `complementarity` | double | `barr_inf` (compared with the effective complementarity tolerance) | `SqpKkt::complementarity` (rows and active bounds), engine units (compared with `optimality_tol`) | never |
| `step_norm` | double | inf-norm over x (slacks excluded) of the primal step that REACHED the point, `\|x_k - x_(k-1)\|_inf` up to rounding (IPOPT's `\|\|d\|\|` is the unscaled direction incl. slacks: a declared departure) | `\|x_k - x_(k-1)\|_inf` over x in the caller's units, measured between the two records' points: 0 after a rejected or failed attempt, the phase's displacement on a hand-back record (depth 1: the phase's x-block) | IPM: no line-searched step reached the point (a phase's first row; after a restoration dispatch, re-centre or non-finite direction). SQP: a first record only |
| `accepted` | bool | that step's line search accepted a trial | the attempt's `verdict` is an accept | no step (SQP: the attempt's QP did not solve to optimal, a hand-back record, a first record) |
| `soc` | bool | SOC supplied the step that reached the point | SOC supplied the attempt's step | a first row |
| `watchdog` | bool | the watchdog **armed** during the step that reached the point | the watchdog **restored** this point (state; never shifts) | IPM: a phase's first row; the meanings differ by engine |
| `rolled_back` | bool | the attempt ending at this row was undone: set on the row AT the restored point (state; never shifts) | the same: on the record AT the point a non-finite rollback restored | never |
| `factorizations` | int | the call's running KKT factorization count when the point was reached; a row a step reached exceeds the previous row's by exactly `1 + inertia_corrections` (both of that step's factorization) | the (sub-)solve's running `counters.factorizations` when the point was measured (the SOLVE'S TOTAL so far: `diagnostics.sqp.factorizations_delta` is the attempt's own) | never |
| `stationarity_caller` | double | `kkt_inf / obj_scale`: the caller's objective scale; `"nan"` on a solve-equations phase's row outside restoration, where the stationarity equation is absent and `stationarity` contributes zero to the tests if the bound dual terms are finite | on a column-scaled solve, `max_j s_j / (obj_scale * d_j)` over the per-variable residuals `s_j` of `SqpKkt::stationarity` (the caller-unit residual the stationarity guard reads); else `SqpKkt::stationarity / obj_scale` when row scaling is active, else as `stationarity` | never |
| `feasibility_caller` | double | `max(econ_inf, icon_inf)` (the IPM scales no rows: equal to `feasibility`) | feasibility of the caller's rows and box (row/column factors removed); equals `feasibility` on an unscaled solve | never |
| `complementarity_caller` | double | `barr_inf / obj_scale` | `SqpKkt::complementarity / obj_scale` when row scaling is active, else as `complementarity` | never |

**`stationarity`, `feasibility`, `complementarity` are the quantities the termination test compares with the
tolerances** (on the interior-point engine `feasibility` is the constraint rows alone; the test compares the violation of
the declared variable bounds with `feasibility_tol` too, and no `iter` key shows it): the scaled problem's own values, so a reader sees convergence against `optimality_tol` /
`feasibility_tol` (section 3.2) directly in the stream. On an interior-point solve with an `objective_scale` other than 1
or under `ipm.gradient_scaling`, `optimal` also needs `stationarity_caller` at most 1, `complementarity_caller` at most
1e-4, and each row and declared variable bound violated by at most 1e-4 in the caller's units. On an unscaled solve they equal the `_caller` keys. The `_caller`
keys are the same measures mapped back to the caller's units (`IterationRecord::stationarity_caller` and its two siblings) under every
scaling, the column layer included. The callback's `IterationEvent::stationarity` and its siblings are the SHARED diagnostics
(`SolveResult`'s definition, with its bound terms) of the same point, also in the caller's variables and units, so they are
not these keys: SQP `complementarity` there charges rows and bounds on both sides and at any distance, where the
engine's charges the feasible side of an active limit only. Under scaling the `_caller` keys are what the user's own check of the returned point would read, and can be
orders of magnitude from the tested value (an objective scaled up by 7e4 reads a tested stationarity 7e4 times the
caller's). `solve.end.convergence` is the engine measure of the returned point.

`ipm` block (`IpmIterationInfo`), in wire order: `phase`; `mu` (the barrier parameter the point was
evaluated under, in the CALLER's units: the engine's value divided by the objective scale; on a phase's first
row the start value, `ipm.barrier_initial / ipm.objective_scale` of `solve.begin`); `alpha_primal`, `alpha_dual`
(the lengths the step that reached the point actually took: `alpha_scale` times the fraction-to-the-boundary
maxima); `regularization_primal`; `regularization_dual` (that step's dual shift on either inertia path: the
proximal delta_c, or the classic ladder's shift when it engaged; 0 when none); `inertia_corrections`;
`line_search_trials`. `diagnostics.ipm` (`IpmIterationDiagnostics`), in wire order: `mu_internal` (the
engine-unit barrier parameter at the point); `alpha_scale`; `alpha_primal_boundary`, `alpha_dual_boundary`
(the fraction-to-the-boundary maxima of the step's direction); `regularization_primal_total`;
`proximal_primal`; `perturbed_pivots`; `barrier_objective_next_mu` (the barrier objective AT the point under
the barrier parameter of the step taken FROM it, i.e. the NEXT row's `mu`: the merit reference that step's
line search used; `null` when no line-searched step left the point); `feasibility_eq`; `feasibility_ineq`;
`merit` (at the trial the step's line search last tested: the point itself when the step was accepted);
`merit_penalty_1`; `merit_penalty_2` (that test's penalties); `max_multiplier_eq`; `max_multiplier_ineq`
(both on the caller's objective scale, like every price); `first_rejected_trial`; `theta_first_rejected`;
`eval_exceptions`. Across the two objects `null` when: a phase's first row (every step member); no
line-searched step reached the point (`alpha_*`, `line_search_trials`, `merit*`); a non-finite direction
(`inertia_corrections`); proximal mode off (`proximal_primal`); the backend does not report it
(`perturbed_pivots`, Accelerate **UNOBSERVED**); no rejection recorded (`first_rejected_trial`,
`theta_first_rejected`).

`sqp` block (`SqpIterationInfo`), in wire order: `depth`; `trust_radius`; `violation_l1`;
`regularization_dual`; `qp_solved`; `qp_status`; `qp_inexact_reason` and `qp_inexact_disposition` (strings, or
`null`; see below and `docs/qp-subproblems.md`); `qp_minor_iterations`; `active_set_size` (= `active_rows +
active_lower_sides + active_upper_sides`); `verdict`; `elastic`; `trust_region_binding`; `step_limit_binding`; `qp_second_order` (`"certified"`, `"convex"`,
`"indicated"`, `"unverified"` or `null`: the second-order evidence behind the attempt's QP answer, present when that
answer's effective status is `optimal` or its raw status was `inexact`; see `docs/qp-subproblems.md`).
`diagnostics.sqp` (`SqpIterationDiagnostics`), in wire order: `mode` (`ipqp`/`walk`/`ssn`);
`qp_factorizations`; `elastic_clamped`; `restoration_seed_used`; `ipqp_least_infeasible_primal`;
`ipqp_farkas_corroborated`; `active_set_delta`; `weak_active_rows`; `near_active_rows`; `active_rows`;
`active_lower_sides`; `active_upper_sides`; `switching_ratio`; `ladder` (M8); `predicted_decrease`; `f_trial`;
`h_trial`; `soc_f`; `soc_h`; `h_lin`; `qp_minor_iterations_total`; `qp_factorizations_total`;
`factorizations_delta`; `elapsed_seconds`; `qp_second_order_diagnostics` (`null` exactly when `qp_second_order` is,
else the object `{"formulation", "hessian_declared_convex", "convexity_basis", "indication",
"weak_working_members"}` in that order: `formulation` `"as_posed"` or `"quasi_newton_mixed_lift"`;
`convexity_basis` `"structural"` or `null`; `indication` `null` or `{"matrix", "diagonal",
"regularization_primal", "regularization_dual", "barrier_mu", "kept_tight_sides", "kept_tight", "inertia"}` with
`matrix` one of `"working_face_kkt"`, `"refined_face_kkt"`, `"ssn_generalized_jacobian"`, `"ipqp_proximal_kkt"`,
`diagonal` one of `"scalar_shifts"`, `"ssn_activity_weights"`, `"ipqp_barrier_weights"`, and `inertia` `null` or
`{"expected_positive", "expected_negative", "observed_positive", "observed_negative", "perturbed_pivots"}`; an
absent optional is `null`). The callback event's `sqp` block is the record's, value for value.
Every member but `depth`, `trust_radius`, `violation_l1` and `elapsed_seconds` describes the ATTEMPT that ended
at the record's point and is `null` on a first record (`qp_solved`, `elastic`, the binding flags,
`elastic_clamped`, `restoration_seed_used`, the active-set and work counts included). `null` when `qp_solved`
is not true: `verdict`,
`regularization_dual`, `qp_status`, `qp_minor_iterations`, `qp_factorizations`, `qp_inexact_reason`,
`qp_inexact_disposition`. `qp_status` is the EFFECTIVE status of the row's QP answer: an answer the QP solver
returned `inexact` has already been decided by the SQP engine and reads `optimal` (accepted) or `numerical_error`
(refused). `qp_inexact_reason` (`row_feasibility`, `multiplier_sign`, `stationarity`, `complementarity`,
`second_order_unverified`) and `qp_inexact_disposition` (`accepted`, `refused_multiplier_sign`, `refused_residual`,
`refused_curvature`) are present exactly when that same answer's raw status was `inexact`, `null` otherwise. `switching_ratio` is
`predicted_decrease / (0.999 * h^2)` at the row's point (KLV Eq. (10): `>= 1` selects an f-type trial), `null` on a row whose
subproblem did not solve to `kOptimal` (so a judged `qp_failure_step` row is `null`), and `"inf"`/`"-inf"`/`"nan"`
at `h == 0`. It is computed in ENGINE scale (the scaled `predicted_decrease` and `h`), so on a solve with row/objective scaling
active it does not reproduce from the caller-unit `predicted_decrease` and `violation_l1` of the same row. The two `ipqp_*` keys are
`null` unless the row is an IPQP escape row, which is observable as `ipqp_least_infeasible_primal != 0 ||
ipqp_farkas_corroborated` (the engine writes zero/false on every other row).

`ladder` is `null` unless the row's major ran an elastic ladder; then an object with `entry` (`verified_infeasible`
-- the main QP was verified infeasible in box and trust region; `working_set_termination` -- its working set ended
numerically at a violated iterate; `refused_certificate` -- its infeasibility certificate was refused;
`ipqp_fallback` -- the certified fallback's rung A), `main_status` (the main QP's status, before the ladder -- not necessarily the row's `qp_status`, see below;
on `ipqp_fallback` the interior-point tier's status at its escape),
`rung_status` (the final rung's; `inexact` where its answer was refused and only its step was taken; an
accepted inexact answer reads `optimal`), `rho` (the final rung's penalty), `rungs` (climbed above the first), `closed`,
`reduced`, `promises_f`, `slack_l1` (0 unless the final rung is optimal or inexact), `exhausted` (the ladder gave no
usable step: its final rung is neither optimal nor inexact, is neither `closed` nor `reduced` nor `promises_f`, or its step is zero once
projected onto the bounds; it does not say that the penalty is at its last value), then (I19-1) `rho_0` (the
surviving ladder's first penalty: after a certified fallback's floor retry that is the floor, not the first
attempt's value), `minor_iterations` and `factorizations` (the ladder's own QP work over every rung it
solved; a certified fallback's floor retry includes its first ladder). The same object is the `message`
`ladder` slot. `main_status` is the main QP's status BEFORE the ladder, which is not necessarily the row's
`qp_status`: on an exhausted ladder the row's `qp_status` is the MAIN QP's (equal to `main_status`); on a
usable ladder it is the status of the rung that supplied the step (normally `optimal`, also
where `rung_status` is `inexact`). So `qp_status:
"optimal"` with `ladder.main_status: "infeasible"` is a main QP that was infeasible and an elastic rung that
produced the step.

`reduced` is a fall of the linearized violation by at least `common.feasibility_tol`. In a solve whose main QPs the
internal active-set kernel solves alone, and in its restoration phase, it is a fall by more than 1e-6 min(1, r) of the
violation, r the trust radius, and `promises_f` keeps a ladder from being `exhausted` only at an iterate whose
rows are met to the tolerance in the solver's units. There `reduced` is read over all rows of the model. `slack_l1` is over the rows of the
subproblem, which are fewer where the equality basis has set rows aside.

**Binding flags (I19-1).** `trust_region_binding` is true when the trust RADIUS held at least one variable of the
step; `step_limit_binding` is true when a `caller_step_limit` pin did. Before that change this key (then spelled `tr_binding`) was the merged flag
(radius or cap); that merged value, `trust_region_binding || step_limit_binding`, is still the one the radius-growth rule, the
switching strategy and the zero-step test read, unchanged, but it is no longer exported under one key. The
active-side census (`active_lower_sides`, `active_upper_sides`, `active_set_size`) counts real bound activity
and leaves out both kinds of pin, so `trust_region_binding || step_limit_binding` is what separates a pinned variable from a
bound-active one there. The console code `b` keeps the merged meaning. Both flags are on `SqpIterationInfo` in the iteration callback.

**Row work (I19-1).** The row's `qp_minor_iterations` and `qp_factorizations` are the QP that SUPPLIED the step:
on a ladder row the rung that supplied the step (the last rung, or, under `elastic_last_optimal_rung`, the
retained earlier optimal rung), and on an exhausted ladder the final rung's counts (see `qp_status` above). The
total work the row cost is `qp_minor_iterations_total` / `qp_factorizations_total`: the QP minors and
factorizations charged since the previous row of the same solve and depth (main QP, a cap retry, every ladder
rung, the SOC re-solve), excluding the work a restoration phase folded into the solve (that phase writes its own
depth-1 rows). `factorizations_delta` is the change in the core `factorizations` (the solve's running total)
since the previous row, restoration work included; the two agree except across a restoration phase. The
first row of a solve counts from zero, so it carries whatever the solve charged before its first row.

**Trial diagnostics (I19-1).** All in the caller's units (objective divided by the objective scale; violations
in the caller's rows), all report-only: no decision reads them. `predicted_decrease` is the model's predicted objective
decrease for the QP step `p` (the quantity the switching test and the trust-region growth rule use; the
funnel's SOC test reuses it for the SOC point); `f_trial` and `h_trial` are the objective and l1 constraint
violation at `x + p`, and `predicted_decrease`, `f_trial`, `h_trial` are present exactly where `switching_ratio` is (the
row's QP solved to `optimal`). A trial the model could not evaluate has a NaN objective, written as the string `"nan"` (never `null`; `null` means
the quantity was not computed): `f_trial` and `soc_f` read `"nan"` and `h_trial` / `soc_h` reflect the unevaluable
bundle's violation (`"inf"` or `"nan"`). `soc_f` and `soc_h` are the same two at the second-order-correction point and are
`null` unless a SOC re-solve solved and its point was evaluated (the row's `soc` flag says the correction won the
step; `soc_*` can be present on a row where it did not). `h_lin` is the l1 violation the QP step leaves in the
linearized constraints, over all rows of the model (`sum |cE + JE p| + sum max(0, cI + JI p)`), also those that
the equality basis has set aside, so `h_old - h_lin` is the violation the model promised to remove; `null` only
when the step is not finite. Bound violations are not in `h_*`. Changed in 0.2.3, in what the released solver
records: before, `h_lin` was also `null` where the equality basis had set a row aside. The key and its type are
unchanged, and a reader must still accept `null` (a step that is not finite).

**Elastic activation.** A row's major ran an elastic ladder if and only if its `ladder` block is non-null (the
`elastic` flag marks the narrower case that an elastic solve supplied the step).

**Clock.** `elapsed_seconds` is seconds since the solve's entry on a monotonic clock, informational: it is wall-clock, so
mask it when comparing streams byte for byte. A depth-1 row counts from the nested solve's own entry.

Join rules (v0 section 7 carries over): QP-tier lines belong to the next `iter` record at the same depth; a
restoration-requesting row follows its nested solve(s); an IPM row joins its phase events on
(`ipm.phase`, `iteration`). The join key has ONE name on every record that carries it: `iteration` on the `iter`
record, on `message` (the requesting row) and on `ipm.phase.exit` (the selected row).

### 3.2 `solve.begin`

The declared problem's census, verbatim `ProblemStatistics`, then the options in force:
`variables`, `free_variables`, `lower_bounded_variables`, `upper_bounded_variables`, `boxed_variables`,
`fixed_variables`, `constraints`, `equality_rows`, `lower_bounded_rows`, `upper_bounded_rows`,
`range_rows`, `free_rows`, `absent_bounds`, `optimality_tol`, `feasibility_tol`, `max_iterations`,
`hven_version` (string). A nested (depth 1) begin repeats the parent's census.

`ipm`: `reduced_variables`, `equality_rows`, `inequality_rows`, `internal_fixed_rows`, `phases`,
`acceptable_iterations`, `barrier_initial`, `objective_scale`, `acceptable_stationarity_tol`, `acceptable_complementarity_tol`,
`acceptable_equality_tol`, `acceptable_inequality_tol`, `inertia_mode`, `restoration_mode`, `kkt_dimension`,
`kkt_nonzeros`. The four `acceptable_*_tol` keys are the values as set; the acceptable tier reads each as the
larger of it and its convergence tolerance.
`sqp`: `equality_rows`, `inequality_rows`, `qp_mode`, `working_set_algebra`, `hessian_mode` (`exact`/`lbfgs_damped`), `row_scaling`
(bool), `column_scaling` (`off`/`always`/`auto`). `qp_mode` is the option's value: it reads `walk` also
where the active-set kernel solves the subproblems, the default since 0.2.3.

### 3.3 `solve.end`

`status`; `stop_reason`; `message`; `iterations`; `returned_best_iterate`; `infeasibility_certified`; `f`;
`diagnostics` = `{stationarity, feasibility, complementarity}` (the DECLARED set, `SolveResult`);
`convergence` = the engine measures, byte-equal to the result struct's `convergence` (IPM:
`stationarity`, `complementarity`, `equality`, `inequality`, `feasibility`; SQP: `stationarity`,
`feasibility`, `complementarity`, `kkt_residual`); `work` = `{objective_evals, gradient_evals,
constraint_evals, jacobian_evals, hessian_evals, factorizations}`; `counters` (the engine counter tree,
generated from `HVEN_IPM_COUNTERS_FIELDS` / `HVEN_SQP_COUNTERS_FIELDS`, the stable core, then a
`diagnostics` object: for the SQP, `HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS` then `ssn`, `ipqp`,
`terminal_certificate` and `experimental` (the written experimental counters only, by
name); for the IPM, `experimental` alone; v0 section 5 describes the SQP tree's fields;
`recovery_depth_histogram` is a 5-integer array); `wall_seconds`.

`ipm`: `total_seconds`, `preprocessing_seconds`, `evaluation_seconds`, `kkt_seconds`, `print_seconds`,
`solver_initialization_seconds`, `other_seconds` (`IpmTiming`'s names), `phases_ran`, `kkt_analyses_total`, `factor_memory`, `factor_flops` (`null` when never
analysed).
`sqp`: `scaling_active`, `objective_scale`, `row_scale_min`, `row_scale_max`, `scaled_kkt_residual`,
`columns_active`, `column_spread`, `start_level_used`.

`stop_reason` is `to_string(StopReason)`'s spelling. M8 (declared): `subproblem_iteration_limit` is new
(SQP, beside `status` `stalled`: the last QP stopped at its minor-iteration cap), as is `trust_region_floor`
(SQP, beside `stalled`: the radius reached its floor at a feasible point whose rejected step promised less than
the objective's rounding floor), as is `restoration_stalled` (SQP, beside `stalled`: the restoration phase
made no progress over its stall window and handed back a point the resume tests refused), stat-guard adds `caller_stationarity_stalled` (SQP, beside `stalled` or, at a point whose
caller-unit stationarity passes at `acceptable_stationarity_tol`, as the origin of an `acceptable`:
a column-scaled solve whose caller-unit stationarity guard refused 10 consecutive scaled-converged
majors without its measure falling by 10%), ainf-fix adds `restoration_second_order_refuted` (SQP, beside `numerical_error`;
before 0.2.3 beside `infeasible`, uncertified: the second-order check found a lower-violation point no escape went to -- under exact second
derivatives by evaluation along a straight line or a curved path, under differenced ones as a
strictly lower-violation point within the local radius; `message` names the mode's claim and the
cause), and an SQP failure exit whose
returned point passes `termination`'s acceptable tier is written `status` `acceptable`, `stop_reason` `none`,
with the exit it came from named at the end of `message` (`exit restoration_refused`, ...).

The record is written by the public handle after it has finished the result, so it carries the
handle-derived fields. A depth-1 SQP end is written by the sub-driver and has `stop_reason`, `message`,
`diagnostics` and `work` all `null`.

### 3.4 `message`

Keys: `kind`, `severity` (`notice`/`warning`), `phase`, `iteration`, `a`, `b`, `k`, `s`, `p`, `n`, `z`,
`expected_p`, `expected_n`, `ladder`; a slot a kind does not use is `null`. `ladder` is the `diagnostics.sqp` object's `ladder`
object (section 3.1), set on `elastic_exhausted` only.

| `kind` | severity | payload |
|---|---|---|
| `solver_initialized` | notice | none on the wire (`a` is `null`; the console prints the milliseconds from the event) |
| `rank_deficiency` | warning | `phase`, `iteration` |
| `factorization_hard_error` | warning | `phase`, `iteration`, `k` = the backend's info code |
| `inertia_exhausted` | warning | `phase`, `iteration`, `k` attempts, `p`, `n`, `z`, `expected_p`, `expected_n` |
| `feasibility_stall` | warning | `phase`, `iteration`, `a` = theta now, `b` = theta at the last restoration entry |
| `phase_diverged` | warning | `phase` |
| `stop_skipping_phases` | notice | IPM. `phase`; `s` = `callback`/`token`: a callback's stop or the budget's stop token was honoured between phases, and the remaining phases are skipped |
| `restoration_entered` | notice | both engines. `a` = violation at entry (IPM theta, SQP `h`), `iteration` = the requesting row. Lines == `counters.restoration_entries` on the IPM; on the SQP the counter counts completed (measured) excursions, so lines == `restoration_entries` + the `restoration_exited` lines with `a` absent: the `s: non_finite` exit and the `s: interrupted` exit an exception out of the restoration phase writes (follow-up to resto-mono; both are paired and neither is counted) |
| `restoration_exited` | warning unless `s == resumed` | both engines; one per entered. `s` = `resumed`/`locally_infeasible`/`failed`/`non_finite`/`interrupted`; `a` = violation at exit (absent for `non_finite` on the SQP, and for an `interrupted` written by an exception out of the phase, where no point was measured; the `interrupted` of a consumer's stop carries it), `b` = the threshold judged against (IPM: 100x `feasibility_tol`; SQP: `feasibility_tol`). On the IPM `a` includes the slack residual, so `failed` can carry `a` above `b` where the point itself is within `feasibility_tol`; it does so too where the solve had evaluated a feasible point |
| `restoration_refused` | warning | SQP. `s` = `nested`/`entry_rule`/`budget`; written at both depths (a refusal inside a restoration sub-solve is `nested`) |
| `subproblem_failure` | notice while the solve continues, warning when it ends it | SQP, both depths. `s` = `iteration_limit`/`numerical_error`/`non_finite`; `k` = the driver's run of consecutive failures once the exit was handled. Lines == `qp_maxiter_exits + qp_numerical_exits + nonfinite_subproblems` (the spec's `- nonfinite_box_projections` does not apply: the projection precedes the guard and is not in `nonfinite_subproblems`) |
| `elastic_exhausted` | warning | SQP. `k` = rungs climbed above the first; `ladder` = the exhausted ladder's block |
| `inconsistent_equalities` | warning | SQP, depth 0, at most once: two-iterate evidence of an inconsistent redundant equality row; every row is handed back to the QPs and the solve continues (ainf-fix; it ended the solve before) |
| `start_point_clamped` | notice | SQP, depth 0, once, first message; `k` = `start_point_clamps` |
| `scaled_convergence_refused` | notice | SQP. `iteration`; lines == `scaled_convergence_refusals` |
| `stop_at_iteration` | notice | both engines, depth 0. `s` = `callback`/`token`, `iteration` = the row the stop landed on; at most one, and one iff `stop_reason` is `callback_stop` or `stop_requested` |
| `restoration_second_order` | warning when `s` is `escaped`/`refuted`, else notice | SQP, depth 0 (ainf-fix v3). One per would-be certificate of infeasibility that passed the first-order certificate gate, between its `restoration_entered` and `restoration_exited`; lines == `restoration_second_order_checks`. `s` = `passed`/`limited`/`stopped`/`escaped`/`refuted`, `a` = the violation `h` at the point, `b` = `h` at the lower point found (`escaped`/`refuted` only), `k` = the dimension of the critical cone's span. `passed` occurs under exact second derivatives, to the check's stated tolerance, and in either mode when `k` = 0 (a critical cone {0} is a first-order fact); `escaped`/`refuted` assert, under exact second derivatives, that a lower `h` was found by evaluation along a straight line or a curved path, and under differenced (quasi-Newton) ones only a strictly lower-violation point within the local radius confirmed at three shrinking scales; `stopped` includes a limit already in force when the check was due (no work done; a stop token and a callback's stop alike); `limited` includes a check that could not evaluate the model, after which the solve ends `numerical_error` with stop reason `evaluation_failure`, and one that found the multipliers not stationary, after which it ends `numerical_error` with stop reason `restoration_no_claim` |

### 3.5 Unchanged records

`ipm.phase.begin`/`ipm.phase.end` lose their `label` key (derivable from `entry`). `ipm.phase.exit` keeps
its v0 keys `prim_obj`, `econ_inf`, `icon_inf` and renames `kkt_inf` -> `stationarity`, `barr_inf` ->
`complementarity` (the G7 names, docs/migration-0.2.md), all **at engine scale**: the same residuals as the
`iter` record's `stationarity`/`complementarity` (since the scaled-measure change those are engine scale too; the `_caller` keys are divided by the objective scale). Its selected row's index is `iteration` (the join key) and its four phase clocks are `total_seconds`, `evaluation_seconds`, `kkt_seconds`, `print_seconds` (`IpmPhaseExitTraceEvent`'s members, `IpmTiming`'s names). `ipm.kkt_analysis` carries `kkt_dimension`, `kkt_nonzeros` (the join partners of `solve.begin.ipm`'s keys of the same names), `factor_mem`, `factor_flops`, `docompute`, `analysis_seconds`. The QP-tier records are v0's.

## 4. Identities a v1 stream satisfies (asserted in tests)

1. At depth 0, `history.size()` == the number of `iter` lines == the number of callback events, on both
   engines: `IpmResult::history` and `SqpResult::history` are those rows (`IterationRecord`), row for row,
   always built, with or without a sink. IPM: every record counted in `iterations` has one line and one event,
   and so has a phase's terminal record (12b-3), which `iterations` does not count, so `history.size()` ==
   `iterations` plus the number of phases that ended on an attempt (0 on a converged, capped or stopped solve). SQP: row 0 is the start point (no step reached it), and a stop or abort
   door pushes the stopped-at row without a step, so `history.size()` is read off `history`, never derived from
   `iterations`. A count, not a range: the IPM `iteration` index is not contiguous. The IPM non-finite evaluation
   abort used to be the one hole (since closed): it now writes its row and fires its event.
2. When `returned_best_iterate == false` and scaling is inactive, the final depth-0 `iter` core residuals
   (`stationarity`, `feasibility`, `complementarity`, and equally the `_caller` keys) equal `solve.end.convergence`'s.
   A row whose `stationarity <= optimality_tol`, `feasibility <= feasibility_tol` and `complementarity <= tolerance`
   is the row a converged solve stops on (the test is on these printed values). On the interior-point engine that
   needs one more thing the row does not print: the declared variable bounds within `feasibility_tol`.
   `solve.end.feasibility` includes them. With an `objective_scale` other than 1 the caller-unit bounds of section 3.1
   apply too.
3. `factorizations` on the last row <= `solve.end.work.factorizations`.
4. The message identities of spec 2.7, and v0's QP-tier identities.
5. One `IterationEvent` per depth-0 `iter` line, and ONE MEANING on every carrier: the callback event, the
   history row (`IterationRecord`), the trace `iter` line, `best_iterate` and the human console line are
   built from the same record by one builder per engine, so event k == row k == line k, member for member
   (`step_norm` and the engine block, bit for bit). INTERIOR-POINT (12b): record k is the state at x_k and
   the step that reached it; a phase's first record has every step member absent; for an accepted step
   `step_norm` equals `||x_k - x_(k-1)||_inf` over the iterates the callback reports (up to rounding), and
   `alpha_primal` == `alpha_scale * alpha_primal_boundary` (likewise dual). SQP: the event's `sqp` block
   equals the row's `sqp` block, member for member. SQP: record k is the state at x_k and the
   attempt that ended there; a solve's first record has every step member absent; `step_norm` equals
   `||x_k - x_(k-1)||_inf` over the iterates the callback reports, exactly, on every record but the first --
   0 after a rejected attempt, the phase's displacement on a restoration hand-back record. BOTH ENGINES
   (12b-2 SQP, 12b-3 interior point): an attempt that ENDS the solve (on the interior point, the phase) is on
   one more TERMINAL record at the same point -- event, row and line alike -- so the last record of a solve
   that failed on an attempt describes that attempt.
6. On every SQP `iter` row: `qp_inexact_reason` and `qp_inexact_disposition` are both `null` or both present;
   `qp_inexact_disposition == accepted` implies `qp_status == optimal`; any `refused_*` disposition implies
   `qp_status == numerical_error`; a `multiplier_sign` reason always has disposition `refused_multiplier_sign`.
   The engine asserts these on every row it builds (a Debug build checks every row the test suite produces).
7. On every SQP `iter` row: `qp_second_order` is `null` unless `qp_solved` is true; a
   `second_order_unverified` reason implies `qp_second_order == unverified`; `diagnostics.sqp.qp_second_order_diagnostics`
   is `null` exactly when `qp_second_order` is, and then its `convexity_basis` is non-`null` exactly when the label is
   `convex` and its `indication` non-`null` exactly when it is `indicated`; in 0.2.0 the label is never `certified`.
   Asserted by the engine like identity 6.
## 5. Reader contract

A reader rejects an unknown `v`; ignores unknown keys and unknown `ev`; does not rely on key order;
tolerates one malformed line at a truncation point; keeps a default arm on any enum switch. Inside the two
extensible regions of section 6.1 (`solve.end.counters` and `iter.diagnostics`) a reader also reads a missing key
as absent: a key there may be removed at a breaking release (section 6.1).

Golden streams for a reader's self-test (byte-exact, held by `TraceV1Fixtures.*`):
`tests/trace/golden/trace_v1/{ipm_complete,sqp_complete,ipm_aborted}.jsonl`. `dump_counters` (the text twin of
the `solve.end` `counters` object) is documented in `docs/migration-0.2.md`, section TR-E.

## 6. Freeze table

Allowed within v1: a new record, a new trailing key in a record or block, a new enum value. Each is
declared in this table and its golden lines re-derived. Anything else (rename, removal, retype, change of
meaning) is v2.

| change | date | record | note |
|---|---|---|---|
| v1 | M8 | all | initial freeze; `ipm.phase.exit` carries `stationarity`/`complementarity` (engine scale) in place of `kkt_inf`/`barr_inf` |
| none | M8 | `message` | the SQP kinds and the IPM `restoration_entered` and the other `restoration_exited` values are emitted; every kind, key and enum value was already in the v1 freeze, so no schema change |
| new trailing key | M8 | `iter`, `sqp` block | `switching_ratio` (double or `null`), after `active_upper_sides`; the `sqp` block's arity pin moves 23 -> 24. `solve.end.counters` (SQP) gains eight trailing keys after `payload_ignored`: `reject_funnel_ceiling`, `reject_f_armijo`, `reject_h_funnel`, `reject_qp_failed`, `reject_other`, `accepted_f_type`, `accepted_h_type`, `rejection_run_histogram` (a 5-integer array); the three golden lines are re-derived |
| new trailing key | M8 | `iter` `sqp` block; `message` | `ladder` (object or `null`), after `switching_ratio`; the `sqp` block's arity pin moves 24 -> 25. `message` gains the same `ladder` key after `expected_n`, `null` on every kind but `elastic_exhausted` (the `MessageTraceEvent` arity pin moves 14 -> 15); the exhausted row's `qp_status` is the main QP's. The golden `sqp_complete.jsonl` and the affected unit lines are re-derived |
| meaning change + new trailing keys (pre-tag) | M8 | `iter` | the core keys `stationarity`, `feasibility`, `complementarity` carry the scaled problem's measures, the quantities the termination tests compare with the tolerances (IPM: `kkt_inf`, `max(econ_inf, icon_inf)`, `barr_inf`, previously divided by the objective scale; SQP: the engine-unit `SqpKkt` measures, previously mapped to caller units). New trailing core keys after `factorizations`: `stationarity_caller`, `feasibility_caller`, `complementarity_caller` carry the former values. Equal to the former values on an unscaled solve. The v1 freeze has not been tagged (same ground as the key-spelling change below), so this is a pre-tag correction, not a v2. The golden `ipm_complete.jsonl`, `sqp_complete.jsonl` and `ipm_aborted.jsonl` lines are re-derived |
| meaning change + new trailing keys (pre-tag) | M8 | `iter` `sqp` block; `message` | `tr_binding` now means the trust RADIUS held the step (a `caller_step_limit` pin no longer counts): the old merged value is `tr_binding \|\| cap_binding`. The decision input is unchanged (an internal merged flag). New trailing `sqp`-block keys after `ladder`: `cap_binding`, `pred_df`, `f_trial`, `h_trial`, `soc_f`, `soc_h`, `h_lin`, `qp_minor_iterations_total`, `qp_factorizations_total`, `factorizations_delta`, `t_s` (wall-clock: mask it); the `sqp` block's arity pin moves 25 -> 36. The `ladder` object gains `rho_0`, `minor_iterations`, `factorizations` after `exhausted` (also in `message`). The v1 freeze has not been tagged (same ground as the scaled-measure change above), so a pre-tag correction, not a v2. The golden `sqp_complete.jsonl` and the affected unit lines are re-derived |
| none | M8 | `iter` | the `sqp` block key `dual_regularization` is spelled `regularization_dual`, the `ipm` block's key for the same quantity (one name for both engines, as the callback block already had); the v1 freeze has not been tagged, so a spelling in the freeze, not a v2 |
| meaning change (pre-tag) | M8 | `iter` | on a column-scaled SQP solve `stationarity_caller` divides each per-variable residual by its own column factor as well as the objective factor (before: by the objective factor only, so a column factor stayed in the value; hs033's fired start read 0.5 where the caller's residual was 1), and `feasibility_caller` is the caller-unit row-and-box measure also when the row layer is off (`kAlways`). Unscaled and row-only solves are unchanged; no golden line is column-scaled, so none moves |
| new trailing keys (pre-tag) | M8 | `iter` `sqp` block | `qp_inexact_reason` and `qp_inexact_disposition` (string or `null`), after `t_s`; the `sqp` block's arity pin moves 36 -> 38. `qp_status` keeps its meaning (the effective status); the two keys say what the QP solver itself returned and what the SQP engine decided (identity 6 of section 4). The golden `sqp_complete.jsonl` and the affected unit lines are re-derived |
| restructure (pre-tag) | M8 | `iter` | one iteration shape for both engines: the `ipm` / `sqp` object keeps only the callback's stable block (`IpmIterationInfo`, 8 keys; `SqpIterationInfo`, 14 keys, in the struct's order), and a new trailing `diagnostics` object holds the engine's remaining keys under `ipm` / `sqp` (`IpmIterationDiagnostics`, 15 keys; `SqpIterationDiagnostics`, 24 keys). No key is renamed and no value changes (the golden lines were re-derived and proven key by key); the arity pins become 8 / 14 and 15 / 24, and `IterationRecord`'s 19 -> 20. `diagnostics` is outside the freeze: its keys may change at any breaking release, never in a patch release |
| rename (pre-tag) | M8 | `solve.begin`, `solve.end`, `iter` | a key is the C++ member's name, and a duration is `<what>_seconds`; each key and its member renamed together. `solve.end`: `wall_s` -> `wall_seconds`; its `ipm` block `total_time_s`, `pre_time_s`, `func_time_s`, `kkt_time_s`, `print_time_s`, `solver_init_time_s`, `misc_time_s` -> `total_seconds`, `preprocessing_seconds`, `evaluation_seconds`, `kkt_seconds`, `print_seconds`, `solver_initialization_seconds`, `other_seconds` (`IpmTiming`'s names); its `sqp` block `obj_scale`, `col_spread` -> `objective_scale`, `column_spread`. `solve.begin`'s `ipm` block: `n_reduced`, `me`, `mi`, `max_acceptable_iterations`, `initial_mu`, `obj_scale`, `kkt_dim`, `kkt_nnz` -> `reduced_variables`, `equality_rows`, `inequality_rows`, `acceptable_iterations`, `barrier_initial`, `objective_scale`, `kkt_dimension`, `kkt_nonzeros`; its `sqp` block: `me`, `mi`, `ws_algebra` -> `equality_rows`, `inequality_rows`, `working_set_algebra`. `iter.sqp`: `tr_binding`, `cap_binding` -> `trust_region_binding`, `step_limit_binding`; `iter.diagnostics.sqp`: `t_s`, `pred_df` -> `elapsed_seconds`, `predicted_decrease`. The `iter` core keys are unchanged; their C++ members are renamed to them (`IterationRecord::stationarity` is now the tested value the key `stationarity` writes, `stationarity_caller` the caller-unit one; likewise feasibility and complementarity). No value changes, and no key moves position (the three golden files were re-derived and proven key by key: every changed line equals its predecessor under this map, values byte-identical) |
| meaning change + new keys (pre-tag) | M8 | `iter` (IPM) | ONE MEANING: an IPM row is the state at its point plus the step that REACHED it (IPOPT/SNOPT convention). Every IPM step member moves one row later (row k now holds what row k-1 held); a phase's first row has them `null`; `soc` and `watchdog` are `null` there (bool or `null`). `ipm.mu` is the barrier parameter AT the point in the CALLER's units (was: the engine-unit value of the step leaving the point); `ipm.regularization_dual` is the step's dual shift on either inertia path (was: proximal only); `factorizations` is the count when the point was reached. `diagnostics.ipm`: new `mu_internal` (first), `alpha_primal_boundary`, `alpha_dual_boundary` (after `alpha_scale`); `barrier_objective` -> `barrier_objective_next_mu` (unshifted: at the point, under the next row's mu); `merit_penalty_*` and `eval_exceptions` may be `null`. Arity pins: `IpmIterationDiagnostics` 15 -> 18, `IpmIterate` 35 -> 38. The callback event and `best_iterate` already reported the reaching step; their `alpha_*` become the lengths taken (were the fraction-to-boundary maxima), `mu` is unchanged in value except at a restoration exit, and an absent step is now absent (`step_norm` was 0). The console's IPM `step`, `alpha_pr`, `alpha_du`, `ls`, `lg(rg)`, `lgmu` columns and step codes move with the record (golden moves proven by script); the reader fixtures move only by the key changes |
| meaning change (pre-tag) | M8 | `iter` (SQP) | ONE MEANING on the SQP too: a row is the state at its point plus the ATTEMPT that ended there. Every SQP step member (`tier`, `step_norm`, `accepted`, `soc`, the `sqp` block but `depth`/`trust_radius`/`violation_l1`, `diagnostics.sqp` but `elapsed_seconds`) moves one row later; a solve's (and a restoration phase's) first row has them `null` -- `qp_solved`, `elastic`, `trust_region_binding`, `step_limit_binding`, `elastic_clamped`, `restoration_seed_used` (bool or `null`), `active_set_size` and the `diagnostics.sqp` counts (int or `null`) included. `step_norm` is the measured displacement `||x_k - x_(k-1)||_inf` in caller units (was: `||p||_inf` of the QP step leaving the point, the original step on a SOC row, the discarded step on a failed QP): 0 after a rejected attempt, the phase's displacement on the new restoration hand-back record (`tier` `rest`, the triggering attempt's facts). `rolled_back` moves from the abandoned point's row to the restored point's; `factorizations` is the count when the point was measured. `trust_radius`, `violation_l1`, `watchdog`, the residuals and `f` do not move. No key added or removed; no arity pin moves. An attempt that ENDS the solve is on a new terminal record at the same point (one extra row on those exits only). The console's SQP `step`, `qp_it`, `qp_fa`, `v`, `t` and codes `s b c d n r` move with the record (golden moves proven by script) |
| new rows (pre-tag) | M8 | `iter` (IPM) | an interior-point attempt that ENDS a phase (an uncorrectable or no-numerics factorization, a non-finite direction, an un-evaluable line search, or one of those stopping at the acceptable level) is on one more TERMINAL row at the same point, as on the SQP: one extra `iter` line, event and history row on those exits only; `iterations` and every counter unchanged. No key added, removed or renamed |
| rename (pre-tag) | M8 | `iter`, `message`, `ipm.phase.exit`, `ipm.kkt_analysis` | the last keys that were not their members' names, renamed with the members (the same rule). The join key gets ONE name everywhere: `iter` -> `iteration` on the `iter` record, on `message` (`MessageTraceEvent::iteration`, the requesting row) and on `ipm.phase.exit` (`IpmIterate::iteration`, the selected row), and the join rule is (`ipm.phase`, `iteration`). `iter` record: `step` -> `step_norm` (`IterationRecord::step_norm`). `ipm.phase.exit`: `total_s`, `func_s`, `kkt_s`, `print_s` -> `total_seconds`, `evaluation_seconds`, `kkt_seconds`, `print_seconds`. `ipm.kkt_analysis`: `kkt_dim`, `nnz`, `analysis_time_s` -> `kkt_dimension`, `kkt_nonzeros`, `analysis_seconds`. The record name `iter` is unchanged. No value changes and no key moves position (the three golden files were re-derived and proven key by key; 32 hand-written unit lines likewise) |
| new trailing key (pre-tag) | M8 | `iter` `sqp` block; `iter.diagnostics`; `solve.end.counters` | the second-order report: `qp_second_order` (string or `null`), after `step_limit_binding` in the stable `sqp` block (FROZEN); `qp_second_order_diagnostics` (object or `null`), after `elapsed_seconds` in `diagnostics.sqp` (DIAGNOSTIC, section 6.1); `solve.end.counters.diagnostics` (SQP) gains `qp_second_order_certified`, `qp_second_order_convex`, `qp_second_order_indicated`, `qp_second_order_unverified` after `point_memory_holds`. Arity pins move `SqpIterationInfo` 14 -> 15 and `SqpIterationDiagnostics` 24 -> 25; `IterationRecord` stays 20. No pre-existing key or value changes (the golden lines were re-derived and proven: every changed line equals its predecessor plus the new trailing keys) |

### 6.1 Extensible regions

A breaking release is defined in [stability.md](stability.md); a patch release is never one. Two
objects are outside the v1 freeze. (1) `solve.end.counters`: its core keys
change only at a breaking release, and every change is listed in that release's migration guide; its
`diagnostics` keys may change at any breaking release without a deprecation period, never in a patch
release; `diagnostics.experimental` is outside the compatibility promise: it may change or be removed in
any release, including a patch release. (2) `iter.diagnostics`: its keys may change at any breaking
release without a deprecation period, never in a patch release, and always with the matching change to
`IpmIterationDiagnostics` / `SqpIterationDiagnostics`. Inside both regions a reader ignores an unknown
key (as everywhere, section 5) and reads a missing key as absent.

`v` stays 1. The freeze is tagged at v0.2.0; any later change outside the two regions is v2.

## 7. v0 to v1 map

| v0 | v1 |
|---|---|
| `sqp.solve.begin`, `ipm.solve.begin` | `solve.begin`; `vars_free`/`vars_lower_only`/`vars_upper_only`/`vars_ranged`/`vars_fixed` -> `free_variables`/`lower_bounded_variables`/`upper_bounded_variables`/`boxed_variables`/`fixed_variables`; `n` -> `variables`; `me`/`mi` into the engine block; `kkt_tol`/`econ_tol`/`icon_tol`/`bar_tol`/`max_iters` -> `optimality_tol`/`feasibility_tol`/`max_iterations`; `init_mu` -> `ipm.initial_mu`; `max_acc_iters` -> `ipm.max_acceptable_iterations`; `acc_kkt_tol`/`acc_bar_tol`/`acc_econ_tol`/`acc_icon_tol` -> `ipm.acceptable_stationarity_tol`/`_complementarity_tol`/`_equality_tol`/`_inequality_tol` (the G7 names; the spec's map predates G7 and is aligned here); `wide_console` dropped |
| `sqp.major` | `iter` + `sqp`; `trial`, `kkt_residual` dropped; `mu` -> `sqp.regularization_dual`; `qp_minor_iters` -> `sqp.qp_minor_iterations`; `tr_radius` -> `sqp.trust_radius`; `soc_applied` -> `soc`; `watchdog_restored` -> `watchdog`; `elastic_applied` -> `sqp.elastic`; `elastic_rho0_ceiling_hit` -> `sqp.elastic_clamped`; `major` -> `iteration`; `step_norm` kept |
| `ipm.iter` | `iter` + `ipm`; `iter` -> `iteration`; `prim_obj` -> `f`/`f_recovery`; `kkt_inf` -> `stationarity`; `barr_inf` -> `complementarity`; `econ_inf`/`icon_inf` -> `ipm.feasibility_eq`/`_ineq`; `ls_iters` -> `line_search_trials`; `alpha_p`/`alpha_d`/`alpha_t` -> `alpha_primal`/`alpha_dual`/`alpha_scale`; `h_pert` -> `regularization_primal`; `h_pert_cum` -> `regularization_primal_total`; `h_facs` -> `inertia_corrections`; `prox_reg_primal` -> `proximal_primal`; `prox_reg_dual` -> `regularization_dual`; `p_pivots` -> `perturbed_pivots`; `barr_obj` -> `barrier_objective`; `merit_val` -> `merit`; `pen_par1`/`pen_par2` -> `merit_penalty_1`/`_2`; `max_e_mult`/`max_i_mult` -> `max_multiplier_eq`/`_ineq`; `first_rejection_iter` -> `first_rejected_trial`; `theta_at_first_rejection` -> `theta_first_rejected` |
| `ipm.restoration_exit_row` | removed; `message{kind: restoration_exited, s: locally_infeasible}` |
| `ipm.message` | `message`; `restoration_locally_infeasible` folds into `restoration_exited`; `interrupt_at_iteration` and `stop_requested_at_iteration` become `stop_at_iteration{s: callback/token}`; `interrupt_skipping_phases` and `stop_requested_skipping_phases` become `stop_skipping_phases{s: callback/token}`; `solver_initialized.a` is `null`; `iter` -> `iteration` |
| `sqp.solve.end`, `ipm.solve.end` | `solve.end`; `majors`/`iters` -> `iterations`; scaling keys -> `sqp` block; timing -> `ipm` block |
| `ipm.phase.begin`/`.end` | `label` dropped |
| `ipm.phase.exit` | `kkt_inf` -> `stationarity`, `barr_inf` -> `complementarity` (G7 names; still engine scale); `iter` -> `iteration`; `total_s`/`func_s`/`kkt_s`/`print_s` -> `total_seconds`/`evaluation_seconds`/`kkt_seconds`/`print_seconds` |
| `ipm.kkt_analysis` | `kkt_dim`/`nnz`/`analysis_time_s` -> `kkt_dimension`/`kkt_nonzeros`/`analysis_seconds` |
| QP-tier events | unchanged after the envelope |

## 8. Human trace

`ConsoleTraceSink` renders the same events as text: header, fixed-width `iter` lines, message lines,
footer. (There is no legend: the column reference is section 8.1; the printed `legend` block and `Format::legend` were removed in this freeze.) The formats, the tier/verdict/code letters and the verbosity ladder are in spec section 3 and are
pinned by `tests/trace/test_console_sink.cpp`. One-solve/one-thread contract: a sink serves one solve at a time on one thread (a restoration sub-solve shares it sequentially); nothing is synchronized. Decisions: the phase-line shapes follow spec 3.4's examples; the message folds `restoration_exited{s}` and `stop_at_iteration{s}` stand; the `Max iter` wording stands; the QP-tier `.` lines print at every depth at `kDetail`. Rungs: `kWarnings` warnings and the footer's `exit` line;
`kSummary` header, IPM phase lines (only on multi-phase solves) and the full footer; `kIterations` column headers,
 rows (restoration rows included) and notices; `kDetail` one condensed `.` line per QP-tier
event plus the IPM KKT-analysis and phase-exit lines. `Format{verbosity, color, timing}`: colour applies only
to the warning mark and the `exit` line.

### 8.1 Console column reference

The column header is reprinted at the first row, every 20 rows and after a message line. A `-` is a value that does not
exist at that row (no step reached the point, on both engines). Every `stat_scl feas_scl comp_scl` value is **the number the convergence
test compares with its tolerance**, in the scaled problem's units (`_scl`: the units the solver works in; on an unscaled
solve they are the caller's units). The tolerances are on the `tolerances` header line; a solve ends `Optimal` when
every column below that has a tolerance is at or under it (the IPM tests strictly under). The IPM tests one more
quantity, which no column shows: the violation of the declared variable bounds, against `feasibility_tol`
(`solve.end`'s `feasibility` includes it). With an `objective_scale` other than 1, or under `ipm.gradient_scaling`, it
also tests the measures in the caller's units against fixed bounds: stationarity 1, constraint violation 1e-4,
complementarity 1e-4. Caller-unit values are the
`*_caller` keys of the JSON `iter` record, not console columns.

Common to both engines:

| column | meaning | tested against |
|---|---|---|
| `iter` | iteration index. IPM: restarts at 0 per phase, not contiguous. SQP: history index, restarts at 0 per restoration sub-solve | |
| `t` | tier that supplied the step. IPM: `B` barrier, `R` restoration. SQP: `I` IPQP, `S` SSN, `K` active-set kernel, `W` walk, `E` elastic, `R` restoration. The `iter` key `tier` reads `walk` for both `K` and `W` | |
| `objective` | the objective in the caller's units; on a restoration row, the restoration objective | |
| `stat_scl` | stationarity: the inf-norm of the Lagrangian gradient (IPM: z-form dual infeasibility incl. bound multipliers), scaled units; 0 on a feasibility phase's row outside restoration: not measured | `optimality_tol` |
| `feas_scl` | feasibility: IPM `max(equality, inequality residual)`; SQP `max(\|cE\|, max(cI)+, bound violation)`, scaled units. A scaled SQP solve also requires the caller-unit feasibility (`feasibility_caller`) at or under `feasibility_tol` before it ends Optimal; a refusal is a `scaled_convergence_refused` notice | `feasibility_tol` |
| `comp_scl` | complementarity: IPM `max(s_i * lambda_i)` over slack and bound pairs; SQP the larger of `max_j \|lambda_j\| * max(0, -cI_j(x))` (one-sided: each multiplier against its row's feasible-side slack) and, since v0.2.3, the largest bound multiplier times the distance to the side it pays for, over the variables within `feasibility_tol` of that side; scaled units | IPM: `complementarity_tol` (default `optimality_tol`); SQP: `optimality_tol` |
| `step` | IPM: inf-norm of the primal step that REACHED this point (`\|x_k - x_(k-1)\|`; `-` on a phase's first row, where IPOPT prints 0: a printed 0 would read as a real zero-length step). SQP: of the step leaving it (`\|p\|`) | |
| `codes` | per-row flags; engine-specific, below | |

IPM only (every step column describes the step that REACHED the row, as IPOPT's columns do; restoration rows are
marked `R` in the `t` column where IPOPT suffixes the iteration with `r`): `lgmu` log10 of the barrier parameter the
point was evaluated under (engine units, as the tested columns); `alpha_pr`, `alpha_du` the primal and dual step
lengths taken; `ls` line-search backtracks; `lg(rg)` log10 of the total primal Hessian shift (`-` when none). Codes: `s`
second-order correction, `w` watchdog armed, `r` rollback, `k` backtrack, `i` inertia fix, `x` evaluation error, `m` reject.

SQP only: `radius` trust region; `h(l1)` l1 constraint violation (the globalization measure, not `feas_scl`); `qp_it`,
`qp_fa` QP minor iterations and factorizations; `v` verdict: `F` accept f-type, `H` accept h-type, `J` reject, `Q`
restore. Codes: `s` SOC, `w` watchdog restored, `r` rollback, `b` trust-region bound, `c` clamp, `d` restoration seed, `n`
QP not optimal.

Message lines: `!` marks a warning, `-` a notice. The JSON stream's `stationarity`, `feasibility`, `complementarity`
are the three tested columns; `solve.begin` carries `optimality_tol` and `feasibility_tol`.

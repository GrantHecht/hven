# Contract sheet: `Qp`, the QP subproblem dispatch (inexact)

Code pin `ef0cc6796`. P0 APPROVED (2026-12-14); P1 revisions UNREVIEWED. Abbreviations are in
`README.md`.

> **Q4 (determinism) is UNVERIFIED and UNUSED (condition C3).** Design §4's Q4, "equal inputs give
> equal outputs", is not a row of this sheet and no P1 or P2 statement may assume it. The dispatch
> reads engine hidden state outside the declared inputs (see "NOT promised"). Q4 stays out until
> P5 (the `CriticalityRun` extraction, HELD) re-opens, and then only restated over a `QpCtx` that
> includes that hidden state, with its own review.

## Scope

This oracle covers everything between the subproblem build and the elastic-route test, collapsed
into one call (design §1.5.c, §7 row 1):

- the tier dispatch: walk / SSN / IPQP, including the IPQP certified fallback (S:10384-10403);
- the walk solve and its inexact resolution (S:6920-6957, `resolve_qp_inexact` at S:6957);
- the optional cap retry and its inexact resolution (S:10544-10646, S:10564);
- the `HVEN_TESTING` seams (S:10661-10742; production excludes them, see QP-12);
- the stagnation box projection (S:10749-10756), a deterministic post-processing the model applies
  to the oracle's raw answer (QP-7).

It does **not** cover the subproblem build (B1, S:10130-10172: transcribed, with the build itself
opaque inside `QpCtx`), the SOC re-solve (`soc-subproblem.md`) or the elastic ladder
(`elastic-ladder.md`).

## Lean signature (text, not compiled)

```lean
inductive QpStatus | optimal | iterLimit | infeasible | numError | inexact

structure QpFlags where            -- QpSolution::counters.diagnostics, read only through `> 0`
  depBlocker zeroMotionCap depCertRej boundRefusal rowRefusal stagnation : ℕ

structure QpIn (n : ℕ) where
  lo up   : Fin n → ℝ∞     -- qp.lower / qp.upper in step coordinates (l - x, u - x),
                           -- tightened by the caller step limit (AES:837-838, S:6976-6995)
  Δ       : ℝ∞             -- overrides.trust_region_radius := st.delta (S:10286-10287)
  qpRad   : ℝ∞             -- opts.qp.trust_region_radius (validated ≥ 0, OC:164)
  feasTol : ℝ              -- common.feasibility_tol
  ctx     : QpCtx          -- OPAQUE: H, g, A, b; seed / haveSeed / pending rung / crash seed /
                           -- hot start; eqb; QN state; engine hidden state; iter; adaptive μ

structure QpOut (n : ℕ) where
  status   : QpStatus
  p        : Option (Vec n)    -- none ↔ qs.x mis-sized; a present p may still be non-finite
  trActive : Fin n → Bool      -- after the step-limit pins are folded in (S:11139)
  flags    : QpFlags
  walkOwns : Bool              -- mj.walk_owns_this_qp
  fallback : Option LadReport  -- mj.fallback_report (IPQP certified fallback)
  work     : ℕ × ℕ             -- minor iterations, factorizations (cap retry included)
  duals    : Duals             -- OPAQUE to routing; read only by the commit (C1)

-- The oracle is the conjunction of the rows below, and nothing else.
def qpOracle (i : QpIn n) (o : QpOut n) : Prop := QP_1 i o ∧ QP_2 i o ∧ … ∧ QP_10 i o
```

## C++ anchors (verified at `ef0cc6796`)

- Dispatch: S:10286-10403; `pending := none` at S:10405.
- Walk solve plus inexact resolution: S:6920-6957.
- Inexact rule: QIA:1-226 (banner QIA:4-50, `resolve_qp_inexact` at QIA:161), QIAC:144-175.
  Re-pin note (2026-12-16): between `f651ed1f8` and `ef0cc6796` the banner's QIA:27-29 were
  reworded (comment only: "second order unverified" is now glossed as "an H not known convex
  whose inertia read at the answer was not a clean agreement"). No row reads that clause, and
  QIA:10, 161, 196-221 and QIAC:144-175 are byte-identical (README correction 15).
- `predicted_decrease`: S:1218-1226; its quasi-Newton form
  `src/sqp/quasi_newton/qn_lift_bridge.cpp:133-143`; the driver's reads S:11229-11230,
  11326-11327, 11415-11416 (QP-14).
- Cap retry: S:10544-10646. Seams: S:10661-10742. Stagnation projection: S:10749-10756 → S:1354-1374.
- `QpStatus`: SST:54-60. `QpSolution`: QPP:216-282.
- `qp_failure_is_retryable`: S:1291-1310. `release_step_limit_pins`: S:7003-7024.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| QP-1 | After the cap retry, `status ≠ inexact`. Every `kInexact` answer is resolved to `optimal` (accepted) or `numError` (refused, multipliers cleared) before routing reads it. [R] for the walk (S:6957) and the cap retry (S:10564). [I] for the SSN and IPQP tier mappings and the IPQP fallback's cold walk, which resolves at S:2378 and S:2437. | S:6957, 10564; QIAC:144-175 | yes: **ASSERT @ S:10647** `mj.qs.status != QpStatus::kInexact` | the status match of `runMajor`; T8/T11 (`subproblem_failure_at_feasible_point_applies` excludes `kInexact`, S:1343-1346); Eg's three predicates (S:10768-10794, 10861-10867) |
| QP-2 | `status = optimal → p = some v`, so `v` has size `n` [I]. The code reads `x + qs.x` unguarded on this branch (S:11408). Finiteness is **not** promised (see NOT promised): a non-finite `v` makes the trial non-finite, and the judge then rejects it (FC:47-51). | S:11408, 11134 | yes: **ASSERT @ S:11407** `mj.qs.x.size() == st.n` | the optimal branch §1.5.f (A1–A6, X1–X3, Z0) |
| QP-3 | **Box.** `status = optimal ∧ p = some v → ∀ i, lo i ≤ v i ≤ up i` (`qp.lower`/`qp.upper`, i.e. `l - x ≤ v ≤ u - x` after any step-limit tightening). [R] for the construction (AES:837-838, 886-887; S:6976-6995). [I] for the engines: the QIA:10 banner says an inexact answer is "in the box", and the walk/SSN/IPQP internals were not read. Exactness in floating point is **not** established: see FP-6. | AES:837-838; S:6976-6995; QIA:10 | yes: **ASSERT @ S:10757**, an exact componentwise check on `optimal`. A failure by ulps is itself evidence for FP-6. | (a) SF-5 `hpres`: **P3, HELD**. None in P1/P2. |
| QP-4 | **Window.** `status = optimal ∧ p = some v → ∀ i, c i - w ≤ v i ≤ c i + w` wherever that window meets `[lo i, up i]`. Here `w = min Δ qpRad` and `c i = clamp 0 (lo i) (up i)`, so `c = 0` when `x` is in the box. [I]: the centring rule is read only in the two places that re-implement it (S:1354-1374 projection; SER:73-75 elastic build), not in the engines. | S:1354-1374, 10752; SER:73-75 | yes: **TRACE @ S:10757**: emit `max_i |v_i - c_i|` (a NaN-propagating max) and `w`; the replay asserts `max_i |v_i - c_i| ≤ w·(1 + tol)` with a stated relative tolerance `tol`. No ratio is formed: `w = 0` is a legal radius (`qp.trust_region_radius = 0` passes OC:164), where the assert is exact (`v = c`; a relative tolerance gives no slack there). `w` may be `+∞` (both radii infinite), where the bound holds for every non-NaN `v`. | none in P1/P2; P5 (HELD) `trial` |
| QP-5 | **Retryable is transcribed, not assumed.** `retryable o := status ∈ {numError, iterLimit, inexact} ∧ p = some v ∧ v finite ∧ ∀ i, lo i - feasTol ≤ v i ≤ up i + feasTol`. The oracle promises nothing about when it holds. [R] | S:1291-1310 | yes: **UNIT** on `qp_failure_is_retryable` (boundary at exactly `± feasTol`, NaN, mis-sized) | F1, F2, T10–T12, E1 (via `rungs_exhausted_to_elastic`); design finding 1 (F1 may leave the box by `feasTol`) |
| QP-6 | **Flags are naturals read only through `> 0`.** Every `flags` field is an `Index ≥ 0`. Routing reads each one only as `> 0` or `== 0`. [R] for the reads, [I] for non-negativity. | S:10749, 10769-10772, 10787-10792, 10807-10808, 11225-11226 | yes: **ASSERT @ S:10647**: each field `>= 0` | Eg (`e2ToElastic`, `boundRefusalToElastic`), F1 guard, `next_rung` |
| QP-7 | **Stagnation projection (transcribed post-processing).** If `walkOwns ∧ flags.stagnation > 0 ∧ status ∈ {numError, iterLimit} ∧ p = some v ∧ v finite`, then the model replaces `v` by its clamp onto `[lo, up] ∩ window(min Δ qpRad)`, centred at `c` as in QP-4. [R] | S:10749-10756, 1354-1374 | yes: **UNIT** on `project_onto_subproblem_box`; **ASSERT @ S:10756** that the post-image lies in the box | QP-5 (retryable reads the projected `v`); P3 (HELD) |
| QP-8 | **Work is non-negative.** `o.work.1 ≥ 0 ∧ o.work.2 ≥ 0`, so `qp_minor_iters` and `factorizations` are non-decreasing along a run [I: `Index` sign not asserted]. Consequence: `probe_exhausted` and `work_exhausted` (S:9994-10000) are absorbing once true. | S:10440-10441, 10585-10586, 9994-10000 | yes: **ASSERT @ S:10441** and **@ S:10586**: each added counter `>= 0` | T4 (lets the limit Bools be modelled as monotone rather than free) |
| QP-9 | **Frame.** The dispatch does not write `x`, `λ`, `ev`, `Δ`, the funnel state, `rejections_at_iterate`, `counted_run_at_iterate`, `qp_failures_in_a_row`, `retry_rungs_used`, `rollback`, `fs`/`full_step_funnel`, `st.resto`, `steps_accepted`, `seed` or `have_seed`. It does write `pending := none` (S:10405), `last_solve_warm_nonempty`, `crash_pending`, `last_dual_mu`, counters and opaque engine state. **[R] by a per-field write census** (P1, C1): every write of each listed field in S was enumerated (`st` is local to `solve_impl_body`, S:11921, so no other TU writes it; the only `SolveState&` parameter besides `st` is `drop_row_coordinate_carries`, which writes `have_seed`); none lies in S:10286-10756 or in the tier bodies S:6228-6910 (their aliases `seed`, `have_seed`, `ev`, `delta` at S:6232-6234, 6575-6578 are never assigned). | S:10286-10756; census sites S:8338-8753, 9448-9472, 9657-9710, 9962-9963, 10192-10193, 10233-10234, 12121-12218 | yes: **static check**: the per-field census in CI, re-run per re-pin; plus **ASSERT** a snapshot of the listed fields at S:10285, compared at S:10757 | every constructor after §1.5.c (it lets `runMajor` thread the DState unchanged through the oracle); P2: every theorem (the model's oracles write no `DState` field) |
| QP-10 | **`regionLimited` is transcribed.** `regionLimited := ∃ i, trActive i` after `release_step_limit_pins` folds caller step-limit pins into `trActive` (S:11139-11141). So `regionLimited` is **not** "the radius is active" alone. The oracle promises nothing about which `trActive` bits are set. [R] | S:7003-7024, 11137-11141 | yes: **TRACE @ S:11141**: `row.region_limited`, `row.radius_binding`, `row.cap_binding` | Z0/A4 (`zero` guard), C1 growth (`trust_region_grows` reads `tr_binding`), ctx.tr_active |
| QP-11 | **Totality.** For every input, either the oracle admits at least one output or the call throws (`route_through_ipqp_tier`'s `logic_error`, S:6685, or an engine exception). A throw maps to the exception terminal (S:11942-11952). [I] | S:6685, 11942-11952 | **NOT ASSERTABLE**: a statement about every input. Nothing in the code decides it. It is needed only so that `qpOracle` is not vacuous; P1's consistency model (rule 5) must exhibit a witness output. | rule 5 consistency model; the exception leaf |
| QP-12 | **Production scope.** The model is of the production build. Under `HVEN_TESTING`, the seam `perturb_restoration_walk_step` (S:10704-10714) edits an `optimal` answer's `x` and can break QP-3 and QP-4 in the test build. The other seams write only `status`, `x` on non-optimal answers, flags and counters. [R] | S:10661-10742 | yes: **replay configuration check**: a conformance replay that asserts QP-3 or QP-4 must run with that seam at 0 (its default) | scope of every QP row |
| QP-13 | **The retry rung is transcribed, not assumed.** `next_rung() = choose_retry_rung(in)` (S:10797-10812 → S:1316-1341) returns a rung **not in** `in.used = st.retry_rungs_used`, or `kNone`; `take_rung(r)` ORs `r` into `retry_rungs_used` (S:10816), and only S:8488, 11253, 11381 clear it. So a run of rung-taking majors at one iterate strictly grows the used set. [R] | S:1316-1341, 10797-10856, 8488, 11253, 11381 | yes: **UNIT** on `choose_retry_rung`: the result is never in `used`, and each rung's precondition | F2, E1, T10–T12 (`NF`); P2 ST-2 `rung_fresh`, `stay_run_bounded` |

| QP-14 | **`pred` is not finite when `p` is not a finite vector (transcribed arithmetic).** The driver's `pred_df = predicted_decrease(qp, p)` (S:1218-1226, or the quasi-Newton form at `qn_lift_bridge.cpp:133-143`) is `-(g·p + ½·quadratic)`, and both forms compute the dense linear term `g·p` over all of `p`. If some `p_i` is `±inf` or NaN, the product `g_i·p_i` is `±inf` or NaN for every double `g_i` (`0·inf = NaN`), and an IEEE sum with a non-finite summand is non-finite in any order; `½·x` and `-(x)` keep it non-finite. A mis-sized `p` throws (`invalid_argument`, the exception exit), so it never reaches a judge. Model: `q.p = none → q.pred.fin = none`, for the dispatch answer and for the ladder's projected answer `proj` (S:11415-11416 computes `pred_df` from whichever answer E3 left in `mj.qs`). [R] arithmetic; the size half rests on QP-2 [I]. | S:1218-1226, 11229-11230, 11326-11327, 11415-11416; `qn_lift_bridge.cpp:133-143` | yes: **UNIT** on `predicted_decrease` and `QnLiftBridge::predicted_decrease` with a `p` holding `inf`, `-inf`, NaN (and `g_i = 0` at that entry); **ASSERT @ S:11417**: `!mj.qs.x.allFinite() → !std::isfinite(mj.ctx.pred_df)` | the `accept` constructor through `accept_has_step` and `runMajor_cases` (P1): an accepted trial point exists |

**Counts: 14 rows. 13 assertable, 1 not assertable.**

## NOT promised (condition 4)

These are deliberately absent. A theorem that needs one carries it as a named hypothesis.

- **The QP returns a descent step** (`pred_df > 0`). The inexact rule allows any
  non-negative-curvature answer, and an infeasible iterate routinely pays `pred_df ≤ 0` (FH:173-184).
  This includes the weaker **"`pred_df ≥ 0` at `h = 0`"**. FH:180 states it for an exact
  minimizer, but the oracle is inexact and may return `numError`/`iterLimit` steps.
- **`p` solves the QP**, to any accuracy, or is a global or local minimizer of a nonconvex QP.
  Design Q5's "optimality of `p` is not required" stands.
- **`p` is finite** on `optimal`. The judge's non-finite guard handles a non-finite `p`.
- **`p ≠ 0`**, or `p` bounded away from 0.
- **`infeasible` means the linearization is infeasible.** The engine's Farkas certificate is not
  modelled, and `infeasible` may be returned at any input.
- **Any status at any input.** The oracle may fail (`numError`/`iterLimit`) at every major. That
  is why ST-2 needs the rung bound, not a "QP eventually succeeds" assumption.
- **Determinism** (design Q4: equal inputs give equal outputs). It is **not** included. The
  dispatch reads engine hidden state that is not in the declared input list: the algebra-retry
  and cap-retry engines (S:6941, 10558), the IPQP warm carry and staged seed (S:8973-8977), and
  the iteration-0 hot start (S:10348). Q4 is consumed only by P5 (HELD), and it must be restated
  over `QpCtx` including that hidden state before anyone relies on it. [I]
- **`trActive i ↔ |v i| = w`.** `trActive` is an engine report, and step-limit pins are folded
  into it (QP-10).
- **The cap retry improves the answer**, or changes the status.
- **Correlations between `walkOwns`, `fallback` and `status`.** For example, the model does not
  assume "fallback present → walk not run".
- **Multiplier sign or accuracy.** The duals are opaque, and the commit reads them only to set `λ`.

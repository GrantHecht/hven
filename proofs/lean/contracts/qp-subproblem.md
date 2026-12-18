# Contract sheet: `Qp`, the QP subproblem dispatch (inexact)

Code pin `ef0cc6796`. P0 APPROVED (2026-12-14); P1 revisions UNREVIEWED. Abbreviations are in
`README.md`.

> **Q4 (determinism) is UNVERIFIED and UNUSED (condition C3).** Design §4's Q4, "equal inputs give
> equal outputs", is not a row of this sheet and no P1 or P2 statement may assume it. The dispatch
> reads engine hidden state outside the declared inputs (see "NOT promised"). Q4 stays out. P5 (the
> `CriticalityRun` extraction) closed on 2026-12-18 without it: `TrialConformN` fixes the trial map
> only at the radii the run tried, and no P5 statement reads Q4 or QP-4. A later consumer would
> have to restate Q4 over a `QpCtx` that includes that hidden state, with its own review.

## Scope

This oracle covers everything between the subproblem build and the elastic-route test, collapsed
into one call (design §1.5.c, §7 row 1):

- the tier dispatch: walk / SSN / IPQP, including the IPQP certified fallback (S:10384-10403);
- the walk solve and its inexact resolution (S:6920-6957, `resolve_qp_inexact` at S:6957);
- the optional cap retry and its inexact resolution (S:10544-10646, S:10564);
- the `HVEN_TESTING` seams (S:10661-10742; production excludes them, see QP-12);
- the stagnation box projection (S:10749-10756), a deterministic post-processing. The model's
  `QpOut` is the answer after it, so it sits inside the oracle (QP-7).

It does **not** cover the subproblem build (B1, S:10130-10172: transcribed, with the build itself
opaque inside `QpCtx`), the SOC re-solve (`soc-subproblem.md`) or the elastic ladder
(`elastic-ladder.md`).

## Lean signature (text, not compiled)

```lean
inductive QpStatus | optimal | iterLimit | infeasible | numError | inexact

structure QpIn (n : ℕ) where       -- the input as the model passes it
  ctx      : QpCtx         -- OPAQUE: H, g, A, b; the step box lo/up (qp.lower / qp.upper in step
                           -- coordinates, l - x and u - x, tightened by the caller step limit,
                           -- AES:837-838, S:6976-6995) and qpRad (opts.qp.trust_region_radius,
                           -- validated ≥ 0 at OC:164), read only by QP-3 (P3) and QP-4 (unused);
                           -- crash seed; hot start; eqb; QN state; engine hidden state; iter;
                           -- adaptive μ
  Δ        : ℝ∞            -- overrides.trust_region_radius := st.delta (S:10286-10287)
  seed     : Seed          -- st.seed (OPAQUE)
  haveSeed : Bool          -- st.have_seed
  pending  : Option Rung   -- st.pending_rung, read before the S:10405 clear
-- feasTol (common.feasibility_tol) is a `Cfg` field, not an input.

structure QpOut (n me mi : ℕ) where  -- one answer, after the cap retry and the stagnation
                                     -- projection (QP-7)
  status        : QpStatus
  p             : Option (Vec n)  -- none ↔ qs.x mis-sized OR not all finite: one case, since
                                  -- `Vec n` is `Fin n → ℝ`; on `optimal`, none is excluded by
                                  -- assumption (QP-15)
  regionLimited : Bool            -- any(tr_active) after release_step_limit_pins (QP-10;
                                  -- S:11139-11141)
  walkOwns      : Bool            -- mj.walk_owns_this_qp
  fallback      : Bool            -- the IPQP certified fallback produced a ladder report
                                  -- (S:10655)
  certRefusals  : Bool            -- certificate_bound_refusals + certificate_row_refusals > 0
                                  -- (S:11225-11226; QP-6)
  depOrZero     : Bool            -- dep_blocker_terminations > 0 ∨ zero_motion_cap_hits > 0
                                  -- (S:10808-10809; QP-6)
  cuts          : Bool            -- window_active ∨ step_inf > shrunk_radius(Δ) (S:1320)
  pred          : ℝ∞ₙ             -- pred_df = predicted_decrease(qp, p) (S:1218-1226), recorded
                                  -- with the answer (QP-14)
  fp            : FP              -- the replay fingerprint RetryFingerprint (S:11287), OPAQUE
  seed          : Seed            -- the seed the answer leaves, OPAQUE
  lamE          : Vec me          -- the answer's multipliers; read only by the commit (C1)
  lamI          : Vec mi
-- Not modelled: the work counters (minor iterations, factorizations; QP-8); the raw diagnostic
-- flags (QP-6: routing reads them only through the Bools above, and `stagnation` is consumed
-- inside the oracle by QP-7); the engine's tr_active vector (QP-10: only `regionLimited`).
-- `retryable` (QP-5) also reads `inBoxTol`, a RECORDED bit of the major's `Ans`, not of `QpOut`.

-- The oracle is `Oracles.qp : QpIn → QpOut → Prop`. Of this sheet's 15 rows, `Oracles.Contract`
-- encodes QP-1 and QP-14 and nothing else. QP-15 is not a conjunct either: it is the premise
-- under which the model's `p = none` reading is faithful to the code (QP-15).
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
- The optimal branch's step reads (QP-15): `step_norm` S:11134; E3's `elastic_project` into
  `mj.qs` S:11114-11115; the zero-step test S:11439-11441 and its verdict S:11464-11466; the
  trial S:11408. `allFinite` on `qs.x` only at S:10751, 10803, 11039, 11323. Eigen's
  `lpNorm<Infinity>` is `cwiseAbs().maxCoeff()` (`dep/eigen/Eigen/src/Core/Dot.h:192-197`), and
  the default `maxCoeff()` is `maxCoeff<PropagateFast>()`, "undefined NaN propagation semantics"
  (`dep/eigen/Eigen/src/Core/DenseBase.h:431-440`).

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| QP-1 | After the cap retry, `status ≠ inexact`. Every `kInexact` answer is resolved to `optimal` (accepted) or `numError` (refused, multipliers cleared) before routing reads it. [R] for the walk (S:6957) and the cap retry (S:10564). [I] for the SSN and IPQP tier mappings and the IPQP fallback's cold walk, which resolves at S:2378 and S:2437. | S:6957, 10564; QIAC:144-175 | yes: **ASSERT @ S:10647** `mj.qs.status != QpStatus::kInexact` | the status match of `runMajor`; T8/T11 (`subproblem_failure_at_feasible_point_applies` excludes `kInexact`, S:1343-1346); Eg's three predicates (S:10768-10794, 10861-10867) |
| QP-2 | **Size on optimal.** `status = optimal → qs.x.size() = n` [I]. The code reads `x + qs.x` unguarded on this branch (S:11408). In the model `p = some v` means sized **and** finite (`QpOut.p`), so `status = optimal → p = some v` is QP-2 together with QP-15. A non-finite optimal step is **EXCLUDED BY ASSUMPTION (QP-15), NOT ROUTED**: the model has no path for it, and the code's optimal branch has no guard for it (QP-15's open defect). | S:11408, 11134 | yes: **ASSERT @ S:11407** `mj.qs.x.size() == st.n` | the optimal branch §1.5.f (A1–A6, X1–X3, Z0) |
| QP-3 | **Box, within the engine tolerance (relative).** *Re-pinned to `907091f84` and RESTATED 2026-12-17 (P3 review fix round); the exact-box form this row stated before is NOT supported.* `status = optimal ∧ p = some v →` every coordinate is off the step box `[lo, up]` (`qp.lower`/`qp.upper`, `l - x`, `u - x` after any step-limit tightening) by at most `εQP · max(1, |bound|, m)` on the side it violates, at SOME magnitude `m ≥ ‖v‖∞`, the certificate's `xmag` (`QP_3 B εQP O := … → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v`, `SqpDriverBox`; RESTATED again 2026-12-17, second review fix: the magnitude was `‖v‖∞` itself, which fails under the quasi-Newton lift; this is EL-5's form, so QP-3, EL-5 and SOC-6 share one). **Both `hessian_mode` values are covered.** `εQP = epsQP(qp.feasibility_tol, common.feasibility_tol) = max(10 · qp.feasibility_tol, 0.1 · common.feasibility_tol)` (`kCertificateRowFactor = 10`, terminal_certificate.h:97; `kInexactAcceptanceFraction = 0.1`, QIA:64); `1e-7` at the defaults, a sound upper bound, `10×` loose there: on every traced route the BOUND reading passes at `tau_p = 10 · qp.feasibility_tol` (`1e-8` at the defaults; see the promotion below). The scale's magnitude is the certificate's `xmag = ‖x‖∞` of the primal the ENGINE solves for (terminal_certificate.cpp:106). Under `hessian_mode = kExact` that is the STEP, not the iterate, so `xmag = ‖v‖∞`; under `hessian_mode = kLbfgsDamped` every main, retry, SOC and rung solve goes through `QnLiftBridge::solve`, which hands the engine the LIFTED problem (`engine.solve(lp, …)`, qn_lift_bridge.cpp:244-245, 254-256, 266-268; call sites S:7067-7070, 10693-10694, 11720-11721, 2011, 2190) whose auxiliary variables are boxed `±∞` (mixed_lift.cpp:216-219), so `xmag` is the lifted primal's norm, `≥ ‖v‖∞` (the step is its head, qn_lift_bridge.cpp:218-226); for the elastic QP it includes the slacks (EL-5). [R] construction: `seam.build_subproblem` (AES:837-838, via S:13466) and `build_subproblem_without_hessian` (AES:886-887, via S:7212 and S:13475); `detail::build_subproblem` (S:1203-1233) is not called by the driver. [R] engine, `qp_mode = kWalk` (default): the enforced terminal certificate, `bound_worst <= kCertificateRowFactor · feasibility_tol` (terminal_certificate.cpp:89, 265-284, 409, 430; it reads the EFFECTIVE box, which implies this reading, `rel_lower_of_tighter`), which also gates an adopted terminal polish (walk_engine.cpp:2413-2477); the `kInexact` promotion (QIAC:151-163), for the main QP, the retry (S:10693-10700), the SOC and the rungs: its gate is `cert.bound <= b.row` (QIAC:92) with `b.row = max(10 · qp.feasibility_tol, 0.1 · common.feasibility_tol)` (QIAC:65-66), but the second term is unreachable for the bound reading. Whenever `bound_worst > tau_p` the certificate's reason is `kRowStructural` or `kBound` (terminal_certificate.cpp:428-431; `kRowStructural` outranks `kBound`), neither of which `certificate_reason_is_inexact` admits (terminal_certificate.h:186-191), so the walk returns `kNumericalError`, not `kInexact` (walk_engine.cpp:454-458; its other `kInexact` exits, walk_engine.cpp:2587-2590 and 2634-2638, are a held certificate and the same reason gate, walk_engine.cpp:4913); the IPQP tier never returns `kInexact` (ipqp_engine.cpp:852), nor does the SSN tier. A promoted answer's bound reading is therefore at most `tau_p`, as a certified one's is. [R] engine, `kSsn`/`kIpqp` face refinement: `refine_on_face` gates `eqp.x` at `lo_eff - feasibility_tol` absolute (walk_engine.cpp:375-388) and returns it unclamped (:505), which implies the relative form because the scale is `>= 1` and `εQP >= 10 · qp.feasibility_tol >= qp.feasibility_tol` (`inStepRel_of_inStep`, `qpFeasTol_le_epsQP`). [I] the SSN tier's own `optimal` answer kept when its refinement is refused (S:6487 → 6565; S:12920 → 12966): its box reading is the Fischer-Burmeister test at `fb_tol = min(common.optimality_tol, common.feasibility_tol)` (ssn_engine.cpp:250; S:12693), absolute, so this row holds there at `max(εQP, fb_tol)`, not at `εQP`. No route projects, and the driver guard checks size and finiteness only (S:10893; QIAC:322-331). Exactness is the named hypothesis `EngineExactBox`, not this row. FP-6 on top. | AES:837-838, 886-887; S:7101-7120, 7212, 10893, 13466, 13475; terminal_certificate.cpp:89, 106, 265-284, 409, 428-431, 430; terminal_certificate.h:186-191; QIAC:65-66, 92, 151-163; walk_engine.cpp:375-388, 454-458, 505, 2413-2477, 2587-2590, 2634-2638, 4913; ipqp_engine.cpp:852; qn_lift_bridge.cpp:218-226, 244-245, 254-256, 266-268; mixed_lift.cpp:216-219; S:7067-7070, 10693-10694, 11720-11721 | yes: **ASSERT @ S:10908** (`907091f84`), the relative reading at `epsQP` on `optimal` (LINUX-WORKLIST); a TRACE of the scale per answer | P3 (`SqpDriverBox`): `QpBox` → `accept_inBox`, `resume_inBox`, `box_step`, `box_term`, `box_reach`, `box_reach_boxTol`, `box_run_prefix`, `hFull_le_reach`; P3b `sub_box_reach`, `returned_inBox`, `box_reach_depth1`. None in P1/P2. |
| QP-4 | **Window.** `status = optimal ∧ p = some v → ∀ i, c i - w ≤ v i ≤ c i + w` wherever that window meets `[lo i, up i]`. Here `w = min Δ qpRad` and `c i = clamp 0 (lo i) (up i)`, so `c = 0` when `x` is in the box. [I]: the centring rule is read only in the two places that re-implement it (S:1354-1374 projection; SER:73-75 elastic build), not in the engines. | S:1354-1374, 10752; SER:73-75 | yes: **TRACE @ S:10757**: emit `max_i |v_i - c_i|` (a NaN-propagating max) and `w`; the replay asserts `max_i |v_i - c_i| ≤ w·(1 + tol)` with a stated relative tolerance `tol`. No ratio is formed: `w = 0` is a legal radius (`qp.trust_region_radius = 0` passes OC:164), where the assert is exact (`v = c`; a relative tolerance gives no slack there). `w` may be `+∞` (both radii infinite), where the bound holds for every non-NaN `v`. | none: P5 closed (2026-12-18) without it (`TrialConformN` fixes the trial map only at the tried radii) |
| QP-5 | **Retryable is transcribed, not assumed.** `retryable o inBoxTol := status ∈ {numError, iterLimit, inexact} ∧ p.isSome ∧ inBoxTol`. `p.isSome` is exactly the code's `qs.x.size() == n && qs.x.allFinite()` (S:1301), since `p = none` covers both failures. `inBoxTol` is the RECORDED `Ans` bit for the code's last conjunct `∀ i, lo i - feasTol ≤ v i ≤ up i + feasTol` (S:1304-1308; P3 opens it). The oracle promises nothing about when it holds. [R] | S:1291-1310 | yes: **UNIT** on `qp_failure_is_retryable` (boundary at exactly `± feasTol`, NaN, mis-sized) | F1, F2, T10–T12, E1 (via `rungs_exhausted_to_elastic`); design finding 1 (F1 may leave the box by `feasTol`) |
| QP-6 | **Flags are naturals read only through `> 0`.** Every `qs.counters.diagnostics` field routing reads is an `Index ≥ 0`. Routing reads each one only as `> 0` or `== 0`. So the model records them as Bools: `certRefusals` (S:11225-11226) and `depOrZero` (S:10808-10809); `stagnation_stops` is consumed inside the oracle by QP-7. [R] for the reads, [I] for non-negativity. | S:10749, 10769-10772, 10787-10792, 10807-10808, 11225-11226 | yes: **ASSERT @ S:10647**: each field `>= 0` | Eg (`e2ToElastic`, `boundRefusalToElastic`), F1 guard, `next_rung` |
| QP-7 | **Stagnation projection (post-processing inside the oracle).** If `walk_owns_this_qp ∧ stagnation_stops > 0 ∧ status ∈ {numError, iterLimit} ∧ qs.x` is sized and finite (`p = some v`), the code replaces `v` by its clamp onto `[lo, up] ∩ window(min Δ qpRad)`, centred at `c` as in QP-4. The model's `QpOut` is the post-image: the projection is not a separate model function, and `stagnation_stops` is not a `QpOut` field. [R] | S:10749-10756, 1354-1374 | yes: **UNIT** on `project_onto_subproblem_box`; **ASSERT @ S:10756** that the post-image lies in the box | QP-5 (`retryable` and its `inBoxTol` read the projected `v`); P3 (HELD) |
| QP-8 | **Work is non-negative.** The dispatch's added minor iterations and factorizations are `≥ 0` (code counters; the model does not carry work in `QpOut`), so `qp_minor_iters` and `factorizations` are non-decreasing along a run [I: `Index` sign not asserted]. Consequence: `probe_exhausted` and `work_exhausted` (S:9994-10000) are absorbing once true. | S:10440-10441, 10585-10586, 9994-10000 | yes: **ASSERT @ S:10441** and **@ S:10586**: each added counter `>= 0` | T4 (lets the limit Bools be modelled as monotone rather than free) |
| QP-9 | **Frame.** The dispatch does not write `x`, `λ`, `ev`, `Δ`, the funnel state, `rejections_at_iterate`, `counted_run_at_iterate`, `qp_failures_in_a_row`, `retry_rungs_used`, `rollback`, `fs`/`full_step_funnel`, `st.resto`, `steps_accepted`, `seed` or `have_seed`. It does write `pending := none` (S:10405), `last_solve_warm_nonempty`, `crash_pending`, `last_dual_mu`, counters and opaque engine state. **[R] by a per-field write census** (P1, C1): every write of each listed field in S was enumerated (`st` is local to `solve_impl_body`, S:11921, so no other TU writes it; the only `SolveState&` parameter besides `st` is `drop_row_coordinate_carries`, which writes `have_seed`); none lies in S:10286-10756 or in the tier bodies S:6228-6910 (their aliases `seed`, `have_seed`, `ev`, `delta` at S:6232-6234, 6575-6578 are never assigned). | S:10286-10756; census sites S:8338-8753, 9448-9472, 9657-9710, 9962-9963, 10192-10193, 10233-10234, 12121-12218 | yes: **static check**: the per-field census in CI, re-run per re-pin; plus **ASSERT** a snapshot of the listed fields at S:10285, compared at S:10757 | every constructor after §1.5.c (it lets `runMajor` thread the DState unchanged through the oracle); P2: every theorem (the model's oracles write no `DState` field) |
| QP-10 | **`regionLimited` is transcribed.** `regionLimited := ∃ i, trActive i` after `release_step_limit_pins` folds caller step-limit pins into `trActive` (S:11139-11141). So `regionLimited` is **not** "the radius is active" alone. The model records only `regionLimited`, not the `trActive` vector. The oracle promises nothing about which `trActive` bits are set. [R] | S:7003-7024, 11137-11141 | yes: **TRACE @ S:11141**: `row.region_limited`, `row.radius_binding`, `row.cap_binding` | Z0/A4 (`zero` guard), C1 growth (`trust_region_grows` reads `tr_binding`), ctx.tr_active |
| QP-11 | **Totality.** For every input, either the oracle admits at least one output or the call throws (`route_through_ipqp_tier`'s `logic_error`, S:6685, or an engine exception). A throw maps to the exception terminal (S:11942-11952). [I] | S:6685, 11942-11952 | **NOT ASSERTABLE**: a statement about every input. Nothing in the code decides it. It is needed only so that `qpOracle` is not vacuous; P1's consistency model (rule 5) must exhibit a witness output. | rule 5 consistency model; the exception leaf |
| QP-12 | **Production scope.** The model is of the production build. Under `HVEN_TESTING`, the seam `perturb_restoration_walk_step` (S:10704-10714) edits an `optimal` answer's `x` and can break QP-3 and QP-4 in the test build. The other seams write only `status`, `x` on non-optimal answers, flags and counters. [R] | S:10661-10742 | yes: **replay configuration check**: a conformance replay that asserts QP-3 or QP-4 must run with that seam at 0 (its default) | scope of every QP row |
| QP-13 | **The retry rung is transcribed, not assumed.** `next_rung() = choose_retry_rung(in)` (S:10797-10812 → S:1316-1341) returns a rung **not in** `in.used = st.retry_rungs_used`, or `kNone`; `take_rung(r)` ORs `r` into `retry_rungs_used` (S:10816), and only S:8488, 11253, 11381 clear it. So a run of rung-taking majors at one iterate strictly grows the used set. [R] | S:1316-1341, 10797-10856, 8488, 11253, 11381 | yes: **UNIT** on `choose_retry_rung`: the result is never in `used`, and each rung's precondition | F2, E1, T10–T12 (`NF`); P2 ST-2 `rung_fresh`, `stay_run_bounded` |
| QP-14 | **`pred` is not finite when `p` is not a finite vector (transcribed arithmetic).** The driver's `pred_df = predicted_decrease(qp, p)` (S:1218-1226, or the quasi-Newton form at `qn_lift_bridge.cpp:133-143`) is `-(g·p + ½·quadratic)`, and both forms compute the dense linear term `g·p` over all of `p`. If some `p_i` is `±inf` or NaN, the product `g_i·p_i` is `±inf` or NaN for every double `g_i` (`0·inf = NaN`), and an IEEE sum with a non-finite summand is non-finite in any order; `½·x` and `-(x)` keep it non-finite. A mis-sized `p` throws (`invalid_argument`, the exception exit). Model: `q.p = none → q.pred.fin = none`, where `p = none` covers both mis-sized and non-finite (`QpOut.p`), for the dispatch answer and for the ladder's projected answer `proj` (S:11415-11416 computes `pred_df` from whichever answer E3 left in `mj.qs`). [R] arithmetic; the size half rests on QP-2 [I]. On `optimal`, QP-15 excludes `p = none` by assumption, so this row does not route a non-finite optimal step; it is the row the Lean proof uses (`runMajor_sound` assumes it), and it holds with or without QP-15. | S:1218-1226, 11229-11230, 11326-11327, 11415-11416; `qn_lift_bridge.cpp:133-143` | yes: **UNIT** on `predicted_decrease` and `QnLiftBridge::predicted_decrease` with a `p` holding `inf`, `-inf`, NaN (and `g_i = 0` at that entry); **ASSERT @ S:11417**: `!mj.qs.x.allFinite() → !std::isfinite(mj.ctx.pred_df)` | the `accept` constructor through `accept_has_step` and `runMajor_cases` (P1): an accepted trial point exists |
| QP-15 | **An optimal answer is sized and finite (ASSUMED; OPEN CODE DEFECT).** `status = optimal → p = some v`, i.e. `qs.x.size() = n` and every `qs.x(i)` is finite. This holds for the dispatch answer and for the ladder's projected answer `proj` that E3 installs in `mj.qs` (S:11114-11115). [I] **Status: an open code defect, not a checked fact.** The optimal branch has no finiteness guard: `allFinite` is read on `qs.x` only at S:10751, 10803, 11039 and 11323, all on failure or rung paths. The zero-step test (S:11439-11441) reads `row.step_norm = qs.x.lpNorm<Eigen::Infinity>()` (S:11134). That is `cwiseAbs().maxCoeff()` with Eigen's default `PropagateFast`, whose NaN semantics are undefined. So an optimal answer holding a NaN could pass the zero-step test and take the unjudged ZERO accept (S:11464-11466) instead of reaching the judge. The model has no such path: it reads that answer as `p = none`, so `ZeroStep` is false. **No QP path has been shown to return `optimal` with a NaN; this row assumes none does.** The projected answer reaches the same test through S:11134 after E3. The ladder's own `report.step_norm` (S:2334) is read at S:10998 only as a diagnostic on the ladder's restoration exit. **Planned fix (v0.2.1):** a code guard that treats an optimal answer whose `x` is mis-sized or non-finite as a QP failure **before** `step_norm` is read, so it takes the existing failure ladder. The guard covers the dispatch answer, the elastic projected answer and `pred_df`. *Placeholder: when that guard is merged, this row flips to "enforced by code" at the merged v0.2.1 sha (to be recorded here), its tag becomes [R], and the status sentence above is struck.* | S:11134, 11407-11408, 11439-11441, 11464-11466; S:11114-11115; S:2334, 10998; S:10751, 10803, 11039, 11323; Eigen `Dot.h:192-197`, `DenseBase.h:431-440` | yes: **ASSERT @ S:11407** `mj.qs.x.size() == st.n && mj.qs.x.allFinite()` (S:11407 follows E3, so it checks the projected answer too) | the model's reading of `p = none` for a non-finite answer (`QpOut.p`, `SqpDriver.lean`); the zero-step test (`ZeroStep` needs `p = some v`); QP-14 |

**Counts: 15 rows. 14 assertable, 1 not assertable.**

## NOT promised (condition 4)

These are deliberately absent. A theorem that needs one carries it as a named hypothesis.

- **The QP returns a descent step** (`pred_df > 0`). The inexact rule allows any
  non-negative-curvature answer, and an infeasible iterate routinely pays `pred_df ≤ 0` (FH:173-184).
  This includes the weaker **"`pred_df ≥ 0` at `h = 0`"**. FH:180 states it for an exact
  minimizer, but the oracle is inexact and may return `numError`/`iterLimit` steps.
- **`p` solves the QP**, to any accuracy, or is a global or local minimizer of a nonconvex QP.
  Design Q5's "optimality of `p` is not required" stands.
- **`p` is finite** on `optimal` is no longer in this list. It is now row QP-15: an [I] assumption
  with an open code defect. A non-finite optimal step is excluded by that assumption. It is not
  routed to the judge, and the code's zero-step test may not send it there (QP-15).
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
- **Multiplier sign or accuracy.** The multipliers `lamE`/`lamI` are unconstrained, and only the
  commit reads them, to set `λ`.

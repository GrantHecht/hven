# Contract sheet: `Qp`, the QP subproblem dispatch (inexact)

Code pin `907091f84` (v0.2.1 release candidate), re-pinned from `ef0cc6796` on 2026-12-17
(README correction 35). P0 APPROVED (2026-12-14); P1 revisions REVIEWED 2026-12-18 (second independent review; README "Second independent review: the P1 revisions"). Abbreviations are in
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

- the tier dispatch: walk / SSN / IPQP, including the IPQP certified fallback (S:10516-10535);
- the walk solve and its inexact resolution (S:7037-7082, `resolve_qp_inexact` at S:7082);
- the optional cap retry and its inexact resolution (S:10676-10781, S:10699);
- the `HVEN_TESTING` seams (S:10796-10886; production excludes them, see QP-12);
- the stagnation box projection (S:10900-10907), a deterministic post-processing. The model's
  `QpOut` is the answer after it, so it sits inside the oracle (QP-7).

It does **not** cover the subproblem build (B1, S:10262-10304: transcribed, with the build itself
opaque inside `QpCtx`), the SOC re-solve (`soc-subproblem.md`) or the elastic ladder
(`elastic-ladder.md`).

## Lean signature (text, not compiled)

```lean
inductive QpStatus | optimal | iterLimit | infeasible | numError | inexact

structure QpIn (n : ℕ) where       -- the input as the model passes it
  ctx      : QpCtx         -- OPAQUE: H, g, A, b; the step box lo/up (qp.lower / qp.upper in step
                           -- coordinates, l - x and u - x, tightened by the caller step limit,
                           -- AES:837-838, S:7101-7120) and qpRad (opts.qp.trust_region_radius,
                           -- validated ≥ 0 at OC:164), read only by QP-3 (P3) and QP-4 (unused);
                           -- crash seed; hot start; eqb; QN state; engine hidden state; iter;
                           -- adaptive μ
  Δ        : ℝ∞            -- overrides.trust_region_radius := st.delta (S:10418-10419)
  seed     : Seed          -- st.seed (OPAQUE)
  haveSeed : Bool          -- st.have_seed
  pending  : Option Rung   -- st.pending_rung, read before the S:10537 clear
-- feasTol (common.feasibility_tol) is a `Cfg` field, not an input.

structure QpOut (n me mi : ℕ) where  -- one answer, after the cap retry and the stagnation
                                     -- projection (QP-7)
  status        : QpStatus
  p             : Option (Vec n)  -- none ↔ qs.x mis-sized OR not all finite: one case, since
                                  -- `Vec n` is `Fin n → ℝ`; on `optimal`, none is excluded by
                                  -- the code's answer guard (QP-15, [R] since 69dd2182c)
  regionLimited : Bool            -- any(tr_active) after release_step_limit_pins (QP-10;
                                  -- S:11290-11292)
  walkOwns      : Bool            -- mj.walk_owns_this_qp
  fallback      : Bool            -- the IPQP certified fallback produced a ladder report
                                  -- (S:10790)
  certRefusals  : Bool            -- certificate_bound_refusals + certificate_row_refusals > 0
                                  -- (S:11376-11377; QP-6)
  depOrZero     : Bool            -- dep_blocker_terminations > 0 ∨ zero_motion_cap_hits > 0
                                  -- (S:10959-10960; QP-6)
  cuts          : Bool            -- window_active ∨ step_inf > shrunk_radius(Δ) (S:1343)
  pred          : ℝ∞ₙ             -- pred_df = predicted_decrease(qp, p) (S:1241-1249), recorded
                                  -- with the answer (QP-14)
  fp            : FP              -- the replay fingerprint RetryFingerprint (S:11438), OPAQUE
  seed          : Seed            -- the seed the answer leaves, OPAQUE
  lamE          : Vec me          -- the answer's multipliers; read only by the commit (C1)
  lamI          : Vec mi
-- Not modelled: the work counters (minor iterations, factorizations; QP-8); the raw diagnostic
-- flags (QP-6: routing reads them only through the Bools above, and `stagnation` is consumed
-- inside the oracle by QP-7); the engine's tr_active vector (QP-10: only `regionLimited`).
-- `retryable` (QP-5) also reads `inBoxTol`, a RECORDED bit of the major's `Ans`, not of `QpOut`.

-- The oracle is `Oracles.qp : QpIn → QpOut → Prop`. Of this sheet's 15 rows, `Oracles.Contract`
-- encodes QP-1 and QP-14 and nothing else. QP-15 is not a conjunct either: it is the code fact
-- (enforced by the answer guard since 907091f84) that makes the model's `p = none` reading of
-- an optimal answer unreachable.
```

## C++ anchors (verified at `907091f84`)

- Dispatch: S:10418-10535; `pending := none` at S:10537.
- Walk solve plus inexact resolution: S:7037-7082.
- Inexact rule: QIA:1-311 (banner QIA:4-50, `resolve_qp_inexact` at QIA:161), QIAC:151-173.
  Re-pin note (2026-12-16; its anchors are at those two pins): between `f651ed1f8` and `ef0cc6796` the banner's QIA:27-29 were
  reworded (comment only: "second order unverified" is now glossed as "an H not known convex
  whose inertia read at the answer was not a clean agreement"). No row reads that clause, and
  QIA:10, 161, 196-221 and QIAC:144-175 are byte-identical (README correction 15).
- `predicted_decrease`: S:1241-1249; its quasi-Newton form
  `src/sqp/quasi_newton/qn_lift_bridge.cpp:135-145`; the driver's reads S:11380-11381,
  11477-11478, 11566-11567 (QP-14).
- Cap retry: S:10676-10781. Seams: S:10796-10886. Stagnation projection: S:10900-10907 → S:1377-1397.
- `QpStatus`: SST:54-60. `QpSolution`: QPP:219-285.
- `qp_failure_is_retryable`: S:1314-1333. `release_step_limit_pins`: S:7128-7149.
- The answer guard (QP-2, QP-15): `demote_unusable_optimal_answer` on the major's answer at
  S:10893, after every producer; on each elastic rung at S:2200 and S:2218 (the source check
  `admit_qp_answer` at S:2202); on the SOC answer at S:11738. Its predicate
  `qp_answer_blocks_unusable` is QIAC:216-225, its take-back `take_back_qp_answer` QIAC:242-293,
  the function itself QIAC:314-320. The source checks at the kernels' returns: S:2015, 2467, 2529,
  6370, 6417, 6523, 6781, 6889, 7078, 10697, 11724, 12867, 12932. E3's projection
  `elastic_project` copies `head(n)` of the rung answer at SER:230.
- The optimal branch's step reads (QP-15): `step_norm` S:11285; E3's `elastic_project` into
  `mj.qs` S:11265-11266; the zero-step test S:11590-11592 and its verdict S:11615-11617; the
  trial S:11559. `allFinite` on `qs.x` at S:10902, 10954, 11190, 11474, and inside the guard. Eigen's
  `lpNorm<Infinity>` is `cwiseAbs().maxCoeff()` (`dep/eigen/Eigen/src/Core/Dot.h:192-197`), and
  the default `maxCoeff()` is `maxCoeff<PropagateFast>()`, "undefined NaN propagation semantics"
  (`dep/eigen/Eigen/src/Core/DenseBase.h:431-440`).

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| QP-1 | After the cap retry, `status ≠ inexact`. Every `kInexact` answer is resolved to `optimal` (accepted) or `numError` (refused, multipliers cleared) before routing reads it. [R] for the walk (S:7082) and the cap retry (S:10699). [I] for the SSN and IPQP tier mappings and the IPQP fallback's cold walk, which resolves at S:2468 and S:2530. | S:7082, 10699; QIAC:151-173 | yes: **ASSERT @ S:10782** `mj.qs.status != QpStatus::kInexact` | the status match of `runMajor`; T8/T11 (`subproblem_failure_at_feasible_point_applies` excludes `kInexact`, S:1366-1369); Eg's three predicates (S:10919-10945, 11012-11018) |
| QP-2 | **Size on optimal (ENFORCED BY CODE since `69dd2182c`).** `status = optimal → qs.x.size() = n`. [R] The answer guard `demote_unusable_optimal_answer` (S:10893) reads every block of a `kOptimal` `mj.qs` after every producer has run and before any consumer: a mis-sized or non-finite block (`qp_answer_blocks_unusable`, QIAC:216-225, which checks the sizes of `x`, the multipliers and the activity vectors) makes the answer `numError` (`take_back_qp_answer`, QIAC:242-293), so it takes the failure routing. E3's projected answer is sized `n` by construction (`elastic_project`, SER:230). So the trial `x + qs.x` (S:11559) reads a sized step on this branch. In the model `p = some v` means sized **and** finite (`QpOut.p`), so `status = optimal → p = some v` is QP-2 together with QP-15, both enforced by the same guard. | S:10893, 11559, 11285; QIAC:216-225, 242-293, 314-320; SER:230 | yes: **ASSERT @ S:11558** `mj.qs.x.size() == st.n` (a cross-check of the guard) | the optimal branch §1.5.f (A1–A6, X1–X3, Z0) |
| QP-3 | **Box, within the engine tolerance (relative).** *Re-pinned to `907091f84` and RESTATED 2026-12-17 (P3 review fix round); the exact-box form this row stated before is NOT supported. REVIEWED 2026-12-18 as restated (anchors corrected 2026-12-18).* `status = optimal ∧ p = some v →` every coordinate is off the step box `[lo, up]` (`qp.lower`/`qp.upper`, `l - x`, `u - x` after any step-limit tightening) by at most `εQP · max(1, |bound|, m)` on the side it violates, at SOME magnitude `m ≥ ‖v‖∞`, the certificate's `xmag` (`QP_3 B εQP O := … → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v`, `SqpDriverBox`; RESTATED again 2026-12-17, second review fix: the magnitude was `‖v‖∞` itself, which fails under the quasi-Newton lift; this is EL-5's form, so QP-3, EL-5 and SOC-6 share one). **Both `hessian_mode` values are covered.** `εQP = epsQP(qp.feasibility_tol, common.feasibility_tol) = max(10 · qp.feasibility_tol, 0.1 · common.feasibility_tol)` (`kCertificateRowFactor = 10`, terminal_certificate.h:97; `kInexactAcceptanceFraction = 0.1`, QIA:64); `1e-7` at the defaults, a sound upper bound, `10×` loose there: on every traced route the BOUND reading passes at `tau_p = 10 · qp.feasibility_tol` (`1e-8` at the defaults; see the promotion below). The scale's magnitude is the certificate's `xmag = ‖x‖∞` of the primal the ENGINE solves for (terminal_certificate.cpp:106). Under `hessian_mode = kExact` that is the STEP, not the iterate, so `xmag = ‖v‖∞`; under `hessian_mode = kLbfgsDamped` every main, retry, SOC and rung solve goes through `QnLiftBridge::solve`, which hands the engine the LIFTED problem (`engine.solve(lp, …)`, qn_lift_bridge.cpp:244-245, 254-256, 266-268; call sites S:7067-7070, 10693-10694, 11720-11721, 2011, 2190) whose auxiliary variables are boxed `±∞` (mixed_lift.cpp:216-219), so `xmag` is the lifted primal's norm, `≥ ‖v‖∞` (the step is its head, qn_lift_bridge.cpp:218-226); for the elastic QP it includes the slacks (EL-5). [R] construction: `seam.build_subproblem` (AES:837-838, via S:13466) and `build_subproblem_without_hessian` (AES:886-887, via S:7212 and S:13475); `detail::build_subproblem` (S:1203-1233) is not called by the driver. [R] engine, `qp_mode = kWalk` (default): the enforced terminal certificate, `bound_worst <= kCertificateRowFactor · feasibility_tol` (terminal_certificate.cpp:89, 265-284, 409, 430; it reads the EFFECTIVE box, which implies this reading, `rel_lower_of_tighter`), which also gates an adopted terminal polish (walk_engine.cpp:2413-2477); the `kInexact` promotion (QIAC:151-163), for the main QP, the retry (S:10693-10700), the SOC and the rungs: its gate is `cert.bound <= b.row` (QIAC:92) with `b.row = max(10 · qp.feasibility_tol, 0.1 · common.feasibility_tol)` (QIAC:65-66), but the second term is unreachable for the bound reading. Whenever `bound_worst > tau_p` the certificate's reason is `kRowStructural` or `kBound` (terminal_certificate.cpp:428-431; `kRowStructural` outranks `kBound`), neither of which `certificate_reason_is_inexact` admits (terminal_certificate.h:186-191), so the walk refuses with `kNumericalError`, not `kInexact` (its own refusal: the outcome `kRefuse`, walk_engine.cpp:4918, taken at walk_engine.cpp:2641-2661; corrected 2026-12-18: the lines cited here before, walk_engine.cpp:454-458, are the same refusal inside the face refinement `QpEngine::refine_on_face`, which starts at walk_engine.cpp:231); the walk's `kInexact` exits, walk_engine.cpp:2587-2590 and 2634-2638, are a held certificate and the same reason gate, walk_engine.cpp:4913; the IPQP tier never returns `kInexact` (ipqp_engine.cpp:852), nor does the SSN tier. A promoted answer's bound reading is therefore at most `tau_p`, as a certified one's is. [R] engine, `kSsn`/`kIpqp` face refinement: `refine_on_face` gates `eqp.x` at `lo_eff - feasibility_tol` absolute (walk_engine.cpp:375-388) and returns it unclamped (:505), which implies the relative form because the scale is `>= 1` and `εQP >= 10 · qp.feasibility_tol >= qp.feasibility_tol` (`inStepRel_of_inStep`, `qpFeasTol_le_epsQP`). [I] the SSN tier's own `optimal` answer kept when its refinement is refused (S:6487 → 6565; S:12920 → 12966): its box reading is the Fischer-Burmeister test at `fb_tol = min(common.optimality_tol, common.feasibility_tol)` (ssn_engine.cpp:251; S:12693; corrected 2026-12-18 from :250), absolute, so this row holds there at `max(εQP, fb_tol)`, not at `εQP`. No route projects, and the driver guard checks size and finiteness only (S:10893; QIAC:322-331). Exactness is the named hypothesis `EngineExactBox`, not this row. FP-6 on top. | AES:837-838, 886-887; S:7101-7120, 7212, 10893, 13466, 13475; terminal_certificate.cpp:89, 106, 265-284, 409, 428-431, 430; terminal_certificate.h:186-191; QIAC:65-66, 92, 151-163; walk_engine.cpp:231, 375-388, 454-458, 505, 2413-2477, 2587-2590, 2634-2638, 2641-2661, 4913, 4918; ipqp_engine.cpp:852; qn_lift_bridge.cpp:218-226, 244-245, 254-256, 266-268; mixed_lift.cpp:216-219; S:7067-7070, 10693-10694, 11720-11721 | yes: **ASSERT @ S:10908** (`907091f84`), the relative reading on `optimal`, ROUTE-AWARE (2026-12-18): at `epsQP` on every [R] route, and at `max(epsQP, fb_tol)` on the SSN tier's own answer kept when its refinement is refused, the route the TRACE records (LINUX-WORKLIST); a TRACE of the scale and the route per answer | P3 (`SqpDriverBox`): `QpBox` → `accept_inBox`, `resume_inBox`, `box_step`, `box_term`, `box_reach`, `box_reach_boxTol`, `box_run_prefix`, `hFull_le_reach`; P3b `sub_box_reach`, `returned_inBox`, `box_reach_depth1`. None in P1/P2. |
| QP-4 | **Window.** `status = optimal ∧ p = some v → ∀ i, c i - w ≤ v i ≤ c i + w` wherever that window meets `[lo i, up i]`. Here `w = min Δ qpRad` and `c i = clamp 0 (lo i) (up i)`, so `c = 0` when `x` is in the box. [I]: the centring rule is read only in the two places that re-implement it (S:1377-1397 projection; SER:73-75 elastic build), not in the engines. | S:1377-1397, 10903; SER:73-75 | yes: **TRACE @ S:10908**: emit `max_i |v_i - c_i|` (a NaN-propagating max) and `w`; the replay asserts `max_i |v_i - c_i| ≤ w·(1 + tol)` with a stated relative tolerance `tol`. No ratio is formed: `w = 0` is a legal radius (`qp.trust_region_radius = 0` passes OC:164), where the assert is exact (`v = c`; a relative tolerance gives no slack there). `w` may be `+∞` (both radii infinite), where the bound holds for every non-NaN `v`. | none: P5 closed (2026-12-18) without it (`TrialConformN` fixes the trial map only at the tried radii) |
| QP-5 | **Retryable is transcribed, not assumed.** `retryable o inBoxTol := status ∈ {numError, iterLimit, inexact} ∧ p.isSome ∧ inBoxTol`. `p.isSome` is exactly the code's `qs.x.size() == n && qs.x.allFinite()` (S:1324), since `p = none` covers both failures. `inBoxTol` is the RECORDED `Ans` bit for the code's last conjunct `∀ i, lo i - feasTol ≤ v i ≤ up i + feasTol` (S:1327-1331; P3 opens it). The oracle promises nothing about when it holds. [R] | S:1314-1333 | yes: **UNIT** on `qp_failure_is_retryable` (boundary at exactly `± feasTol`, NaN, mis-sized) | F1, F2, T10–T12, E1 (via `rungs_exhausted_to_elastic`); design finding 1 (F1 may leave the box by `feasTol`) |
| QP-6 | **Flags are naturals read only through `> 0`.** Every `qs.counters.diagnostics` field routing reads is an `Index ≥ 0`. Routing reads each one only as `> 0` or `== 0`. So the model records them as Bools: `certRefusals` (S:11376-11377) and `depOrZero` (S:10959-10960); `stagnation_stops` is consumed inside the oracle by QP-7. [R] for the reads, [I] for non-negativity. | S:10900, 10920-10923, 10938-10943, 10958-10959, 11376-11377 | yes: **ASSERT @ S:10782**: each field `>= 0` | Eg (`e2ToElastic`, `boundRefusalToElastic`), F1 guard, `next_rung` |
| QP-7 | **Stagnation projection (post-processing inside the oracle).** If `walk_owns_this_qp ∧ stagnation_stops > 0 ∧ status ∈ {numError, iterLimit} ∧ qs.x` is sized and finite (`p = some v`), the code replaces `v` by its clamp onto `[lo, up] ∩ window(min Δ qpRad)`, centred at `c` as in QP-4. The model's `QpOut` is the post-image: the projection is not a separate model function, and `stagnation_stops` is not a `QpOut` field. [R] | S:10900-10907, 1377-1397 | yes: **UNIT** on `project_onto_subproblem_box`; **ASSERT @ S:10907** that the post-image lies in the box | QP-5 (`retryable` and its `inBoxTol` read the projected `v`); no P3-P5 statement (P3 was HELD at P0; its proofs read no QP-7 fact: BX-2's `inBoxTol` is recorded on the projected `v`, as QP-5's) |
| QP-8 | **Work is non-negative.** The dispatch's added minor iterations and factorizations are `≥ 0` (code counters; the model does not carry work in `QpOut`), so `qp_minor_iters` and `factorizations` are non-decreasing along a run [I: `Index` sign not asserted]. Consequence: `probe_exhausted` and `work_exhausted` (S:10126-10132) are absorbing once true. The complete list of `factorizations` addends is LA-5's census (`linear-algebra.md`); QP-8 names only the dispatch's two. | S:10572-10573, 10720-10721, 10126-10132 | yes: **ASSERT @ S:10573** and **@ S:10721**: each added counter `>= 0` | T4 (lets the limit Bools be modelled as monotone rather than free) |
| QP-9 | **Frame.** The dispatch does not write `x`, `λ`, `ev`, `Δ`, the funnel state, `rejections_at_iterate`, `counted_run_at_iterate`, `qp_failures_in_a_row`, `retry_rungs_used`, `rollback`, `fs`/`full_step_funnel`, `st.resto`, `steps_accepted`, `seed` or `have_seed`. It does write `pending := none` (S:10537), `last_solve_warm_nonempty`, `crash_pending`, `last_dual_mu`, counters and opaque engine state. **[R] by a per-field write census** (P1, C1): every write of each listed field in S was enumerated (`st` is local to `solve_impl_body`, S:12092, so no other TU writes it; the other `SolveState&` holders are `drop_row_coordinate_carries`, which writes `have_seed` (S:9105), and `InterruptedSolveRecorder::state` (S:12115), which is used only during exception unwinding and is out of scope (README, "Exception unwinding is out of scope"); the second added 2026-12-18 at the second review); none lies in S:10418-10907, in the tier bodies S:6330-7027 or in `solve_with_walk` S:7037-7082 (the tier aliases `seed`, `have_seed`, `ev`, `delta` at S:6334-6336, 6686-6689 are never assigned). | S:10418-10907, 6330-7027, 7037-7082; census sites (the write sites of the listed fields; completed 2026-12-18 at the second review, which found the earlier list was not the census): S:5770, 5789-5796 (`prepare_solve`: the strategy and the aliases), 6190-6194, 7326-7404, 8470-8885, 9105, 9568, 9580-9604 (9588), 9742-9745, 9766-9781, 9789-9842, 10094-10095, 10324-10325, 10365-10366, 10412, 10967-11000 (`take_rung`), 11194, 11203-11204, 11403-11404, 11446, 11456-11457, 11531-11532, 11964-11965, 12035-12038, 12292-12393, 12398-12399, 12491-12492 | yes: **static check**: the per-field census in CI over the ranges above, re-run per re-pin; plus **ASSERT** a snapshot of the listed fields at S:10417, compared at S:10908 and, on the dispatch's stop exit, at S:10628 before `abandon_stopped_qp` (added 2026-12-18: the S:10908 compare is never reached there, and the `Major.stopDispatch` constructor relies on the same frame) | every constructor after §1.5.c (it lets `runMajor` thread the DState unchanged through the oracle); P2: every theorem (the model's oracles write no `DState` field) |
| QP-10 | **`regionLimited` is transcribed.** `regionLimited := ∃ i, trActive i` after `release_step_limit_pins` folds caller step-limit pins into `trActive` (S:11290-11292). So `regionLimited` is **not** "the radius is active" alone. The model records only `regionLimited`, not the `trActive` vector. The oracle promises nothing about which `trActive` bits are set. [R] | S:7128-7149, 11288-11292 | yes: **TRACE @ S:11292**: `row.region_limited`, `row.radius_binding`, `row.cap_binding` | Z0/A4 (`zero` guard), C1 growth (`trust_region_grows` reads `tr_binding`), ctx.tr_active |
| QP-11 | **Totality.** For every input, either the oracle admits at least one output or the call throws (`route_through_ipqp_tier`'s `logic_error`, S:6800, or an engine exception). A throw maps to the exception terminal (S:12113-12123). [I] | S:6800, 12113-12123 | **NOT ASSERTABLE**: a statement about every input. Nothing in the code decides it. It is needed only so that `qpOracle` is not vacuous; P1's consistency model (rule 5) must exhibit a witness output. | rule 5 consistency model; the exception leaf |
| QP-12 | **Production scope.** The model is of the production build. Under `HVEN_TESTING`, the seam `perturb_restoration_walk_step` (S:10848-10858) edits an `optimal` answer's `x` and can break QP-3 and QP-4 in the test build. The other seams write only `status`, `x` on non-optimal answers, flags and counters. [R] | S:10796-10886 | yes: **replay configuration check**: a conformance replay that asserts QP-3 or QP-4 must run with that seam at 0 (its default) | scope of every QP row |
| QP-13 | **The retry rung is transcribed, not assumed.** `next_rung() = choose_retry_rung(in)` (S:10948-10963 → S:1339-1364) returns a rung **not in** `in.used = st.retry_rungs_used`, or `kNone`; `take_rung(r)` ORs `r` into `retry_rungs_used` (S:10967), and only S:8620, 11404, 11532 clear it. So a run of rung-taking majors at one iterate strictly grows the used set. [R] | S:1339-1364, 10948-11007, 8620, 11404, 11532 | yes: **UNIT** on `choose_retry_rung`: the result is never in `used`, and each rung's precondition | F2, E1, T10–T12 (`NF`); P2 ST-2 `rung_fresh`, `stay_run_bounded` |
| QP-14 | **`pred` is not finite when `p` is not a finite vector (transcribed arithmetic).** The driver's `pred_df = predicted_decrease(qp, p)` (S:1241-1249, or the quasi-Newton form at `qn_lift_bridge.cpp:135-145`) is `-(g·p + ½·quadratic)`, and both forms compute the dense linear term `g·p` over all of `p`. If some `p_i` is `±inf` or NaN, the product `g_i·p_i` is `±inf` or NaN for every double `g_i` (`0·inf = NaN`), and an IEEE sum with a non-finite summand is non-finite in any order; `½·x` and `-(x)` keep it non-finite. A mis-sized `p` throws (`invalid_argument`, the exception exit). Model: `q.p = none → q.pred.fin = none`, where `p = none` covers both mis-sized and non-finite (`QpOut.p`), for the dispatch answer and for the ladder's projected answer `proj` (S:11566-11567 computes `pred_df` from whichever answer E3 left in `mj.qs`). [R] arithmetic; the size half rests on QP-2 [R]. On `optimal`, QP-15 (enforced by the answer guard) excludes `p = none`, so this row does not route a non-finite optimal step; it is the row the Lean proof uses (`runMajor_sound` assumes it), and it holds with or without QP-15. | S:1241-1249, 11380-11381, 11477-11478, 11566-11567; `qn_lift_bridge.cpp:135-145` | yes: **UNIT** on `predicted_decrease` and `QnLiftBridge::predicted_decrease` with a `p` holding `inf`, `-inf`, NaN (and `g_i = 0` at that entry); **ASSERT @ S:11568**: `!mj.qs.x.allFinite() → !std::isfinite(mj.ctx.pred_df)` | the `accept` constructor through `accept_has_step` and `runMajor_cases` (P1): an accepted trial point exists |
| QP-15 | **An optimal answer is sized and finite (ENFORCED BY CODE since `69dd2182c`).** `status = optimal → p = some v`, i.e. `qs.x.size() = n` and every `qs.x(i)` is finite. [R] **The dispatch answer:** the guard `demote_unusable_optimal_answer` (S:10893) runs after every producer of `mj.qs` (the walk, S:7078; the SSN tier with its face refinements, S:6370, 6417, 6523; the IPQP tier, S:6781, 6889; the cap retry, S:10697; the certified fallback's cold walks, S:2467, 2529) and before the stagnation projection (S:10900), `step_norm` (S:11285), the trial (S:11559) and the zero-step test (S:11590-11592). A `kOptimal` answer with a mis-sized or non-finite block (`qp_answer_blocks_unusable`, QIAC:216-225) becomes `numError`, keeps its `x` and has its multipliers zeroed (`take_back_qp_answer`, QIAC:242-293). It then takes the failure routing, never the unjudged ZERO accept (S:11615-11617). **E3's projected answer `proj`** (S:11265-11266): every rung answer is checked (S:2200, 2202, 2218) before the ladder reads it, and the ladder hands back only a checked rung answer (S:2276, 2331, 2429). `elastic_project` then copies the sized, finite `head(n)` of that answer (SER:230). **The SOC re-solve's answer** gets the same check (S:11738). So the model's `p = none` reading of an optimal answer is never exercised by the code: `ZeroStep` needs `p = some v`, and no optimal answer that reaches the optimal branch is mis-sized or non-finite. History: an [I] assumption and an open code defect at `ef0cc6796` (README correction 30); enforced by code since `69dd2182c`, read at pin `907091f84` (README correction 35). | S:10893, 2200, 2202, 2218, 11738; QIAC:216-225, 242-293, 314-320; SER:230; S:11265-11266, 11285, 11559, 11590-11592, 11615-11617 | yes: **ASSERT @ S:11558** `mj.qs.x.size() == st.n && mj.qs.x.allFinite()` (S:11558 follows E3, so it checks the projected answer too; a cross-check of the guard, expected never to fire) | the model's reading of `p = none` for a non-finite answer (`QpOut.p`, `SqpDriver.lean`); the zero-step test (`ZeroStep` needs `p = some v`); QP-14 |

**Counts: 15 rows. 14 assertable, 1 not assertable.**

## NOT promised (condition 4)

These are deliberately absent. A theorem that needs one carries it as a named hypothesis.

- **The QP returns a descent step** (`pred_df > 0`). The inexact rule allows any
  non-negative-curvature answer, and an infeasible iterate routinely pays `pred_df ≤ 0` (FH:173-184).
  This includes the weaker **"`pred_df ≥ 0` at `h = 0`"**. FH:180 states it for an exact
  minimizer, but the oracle is inexact and may return `numError`/`iterLimit` steps.
- **`p` solves the QP**, to any accuracy, or is a global or local minimizer of a nonconvex QP.
  Design Q5's "optimality of `p` is not required" stands.
- **`p` is finite** on `optimal` is no longer in this list. It is row QP-15, enforced by the code's
  answer guard since `69dd2182c` (history: an [I] assumption with an open code defect at `ef0cc6796`). A
  non-finite optimal answer is demoted to `numError` before the optimal branch reads it (QP-15).
- **`p ≠ 0`**, or `p` bounded away from 0.
- **`infeasible` means the linearization is infeasible.** The engine's Farkas certificate is not
  modelled, and `infeasible` may be returned at any input.
- **Any status at any input.** The oracle may fail (`numError`/`iterLimit`) at every major. That
  is why ST-2 needs the rung bound, not a "QP eventually succeeds" assumption.
- **Determinism** (design Q4: equal inputs give equal outputs). It is **not** included. The
  dispatch reads engine hidden state that is not in the declared input list: the algebra-retry
  and cap-retry engines (S:7059, 10690; corrected 2026-12-18 from S:7058, a comment), the IPQP warm carry and staged seed (S:9105-9109), and
  the iteration-0 hot start (S:10480). No statement consumes Q4: P5 closed on 2026-12-18 without
  Q4 or QP-4. A later consumer must restate it over `QpCtx` including that hidden state before
  relying on it. [I]
- **`trActive i ↔ |v i| = w`.** `trActive` is an engine report, and step-limit pins are folded
  into it (QP-10).
- **The cap retry improves the answer**, or changes the status.
- **Correlations between `walkOwns`, `fallback` and `status`.** For example, the model does not
  assume "fallback present → walk not run".
- **Multiplier sign or accuracy.** The multipliers `lamE`/`lamI` are unconstrained, and only the
  commit reads them, to set `λ`.

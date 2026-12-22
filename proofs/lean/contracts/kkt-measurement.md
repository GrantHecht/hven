# Contract sheet: KKT measurement and the feasibility gates

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README "Independent review of the base sheets"). Abbreviations are in `README.md`.

**Bounds re-pin to `af040ad00` (UNREVIEWED (bounds re-pin statements, 2026-12-18)).** The rows marked so below are re-pinned to the final code pin `af040ad00` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`; final anchor pass done, README correction 40); every other row keeps pin `907091f84`.

## Scope

`measure_kkt` (S:1289-1312) and the gate object `FeasibilityGates` (SI:630-652), which "the one
place the driver spells 'feasible by the convergence test'" (SI:626). Design §4 models
measurement as an uninterpreted **function** of `(Vals, x, λ)`, with the gates as uninterpreted
predicates subject to `within → engine_within`. This sheet lists what the model may assume
about that function. It is the only sheet whose object is a function rather than a relation,
because the measurement makes no model call (KM-1).

## Lean signature (text, not compiled)

```lean
structure Kkt where
  finite : Bool
  stat feas compl dualSign : ℝ∞ₙ     -- NaN-capable readings (FP-15)

opaque kktOf : EvBundle → Vec n → Vec me → Vec mi → Kkt          -- measure_kkt, a function
structure Gates where engine caller : ℝ∞ₙ; callerGuard : Bool
def Gates.within (g : Gates) (t : ℝ) : Prop := g.engine ≤ t ∧ (g.callerGuard → g.caller ≤ t)
-- `≤` on ℝ∞ₙ is false whenever either side is NaN (negation-safe), per SI:628-629.
```

## C++ anchors (verified at `907091f84`)

`measure_kkt` S:1289-1312; its body `evaluate_kkt_over_impl` S:720-803 (reached through
`evaluate_kkt` S:1283-1287 and `evaluate_kkt_over` S:807-823). Re-measure note: S:9111-9118. Measurement into the row: S:9364-9373.
`FeasibilityGates`: SI:623-652. `MajorState::feasibility_gates`: S:5646-5648. Convergence test:
S:10016-10118.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| KM-1 | **Pure function of what is in hand.** `measure_kkt(seam, ev, x, λe, λi)` reads the bundle already held and makes no model callback (S:9111-9118: "calls the model not at all"). So re-measuring after a state change (P5 at S:9795, polish at S:10087, HF at S:13432-13435) is a function application. [R] (upgraded 2026-12-18 at the review: the body was read. `measure_kkt` S:1289-1312 calls `evaluate_kkt` or `evaluate_kkt_over`, both of which reach `evaluate_kkt_over_impl` S:720-803, and on a scaled solve re-takes `dual_sign` through `caller_dual_sign`; these read only the bundle, `x`, the multipliers, the seam's bounds and scaling, and make no model call.) | S:720-803, 1283-1312, 9111-9118 | yes: **ASSERT @ S:9606**: a second `measure_kkt` on the same arguments compares bitwise equal, and the model's eval counters do not move | P1: `kkt` as a function in `Maj`; P5 re-measure (design §2.2 hazard row 8) |
| KM-2 | **Non-finite measurement is all-NaN.** `kkt.finite = false` implies every residual is NaN, never a 0.0 that would read as converged (S:9650-9655). A bundle with a non-finite value or gradient gives `kkt.finite = false`. [R] (both halves; the bundle half upgraded from [I] 2026-12-18 at the review). Both measure paths reach S:743, `out.finite = ev.all_finite && x.allFinite() && out.grad_lag.allFinite()`; S:744-750 then sets all four readings (`stationarity`, `feasibility`, `complementarity`, `dual_sign`) to NaN and returns; S:1302 re-takes `dual_sign` only when `k.finite`. The restoration read-back measures with the same function (S:8205-8206). *(2026-12-22, reviewed 2026-12-22 by an automated reader, which proposed most of the wording; the code AFTER a change that is decided and not merged yet, README item 42: at the restoration read-back the implication to NaN holds for all residuals if `rowsFin` is false. If only `objFin` is false, `feasibility` is measured from the constraints, and `stationarity` is NaN if the gradient is not finite. The bundle half is then about `rowsFin ∧ objFin` in the place of `kkt.finite`.)* **Not this row:** "a finite bundle gives a finite `h`". `h` is an l1 sum (S:678-692), and a sum of finite entries can overflow. Where a resume reads `h_r` as finite, that follows from the resume gate, not from KM-2: the feasible arm bounds every `\|cE_i\|` and positive `cI_j` by `feasTol` (S:8567), and the reduction arm bounds `h_r` by `rrr · h_in` (S:8576). | S:720-803 (743-751), 1302, 8205-8206, 9625, 9650-9656 | yes: **ASSERT @ S:9625**: `!mj.kkt.finite → isnan(stationarity) ∧ isnan(feasibility) ∧ isnan(complementarity)`; and `!st.ev.all_finite → !mj.kkt.finite`. The same check is owed at the restoration read-back, which this site does not cover: **ASSERT after S:8486** (before the S:8487 test) on `kkt_r` and `ev_r` (worklist KM-2b, added 2026-12-18) | N1/T1 guard (`¬kkt.finite`); T2 cannot fire on a non-finite point |
| KM-3 | **Gate semantics (transcribed).** `engine_within t ↔ engine ≤ t`; `within t ↔ engine_within t ∧ (¬callerGuard ∨ caller ≤ t)`, so `within → engine_within`; `no_worse_than` and `improves_on` as at SI:641-651. Every comparison is false on NaN (SI:628-629). [R] | SI:630-652 | yes: **UNIT** on `FeasibilityGates` (NaN on each side; `callerGuard` both ways) | T8/T11 (`feasFail`), T10/T13 (`trust_region_floor_exit`), R3, R5' (no-worse revert), HF gate |
| KM-4 | **The convergence predicate is transcribed.** `converged := stat ≤ optTol ∧ engine_within feasTol ∧ compl ≤ optTol ∧ dual_sign_within optTol` (S:10017-10020). It is then refused when a caller-unit gate is active and fails (S:10031-10036), and refused again by the caller-stationarity guard unless the polish is adopted (S:10057-10118). The gates themselves stay uninterpreted. [R] | S:10017-10118 | yes: **TRACE @ S:10171, before the exit test** (moved 2026-12-18 at the review from S:10179, which is inside the exit branch S:10171-10179, so a major that wrongly computed `converged = false` and did not exit was never traced): the row's `tested_*` readings and `converged`, on every major that reaches the exit test; the replay recomputes the four conjuncts from the row (tolerances from the options) | T2, T3/T4's `¬converged`, P7 polish |
| KM-5 | **Same point, same measure (rule 8).** The row's `violation_l1` is `constraint_violation_l1(st.ev)` at the point being measured (S:9372). It is the `hOld` every judge call reads (S:11391, 11564, 11829). The row's `tr_radius` is `st.delta` at measurement (S:9373). After the B2 bound projection (S:10324-10325 move `x` and `ev`; there is no re-measure), the judged `h_old` is still the pre-projection `violation_l1`, while `f_old` is the projected point's `st.ev.f` (added 2026-12-18 at the review; Lean `mainCtx` (`SqpDriver.lean` §11) already models this split, as design §2.2's B2 hazard). [R] | S:9364-9373, 11391, 11564, 11829 | yes: **TRACE @ every push**: `row.violation_l1` and `row.tr_radius`. The replay checks `tr_radius ≥ trust_region_min` (FP-1) and that `h_old` in the judge equals `violation_l1` | funnel lemmas (`hOld`), P2 (f) radius ≥ min via the row |
| KM-6 | **Measured readings are the tested readings.** `tested_stationarity/feasibility/complementarity` are copied from the same `kkt` the convergence test reads (S:9368-9370), and are re-taken after P5 and after a polish adoption (S:9796, 10097). [R] | S:9364-9370, 9796, 10097 | yes: **TRACE @ S:10171, before the exit test**, as KM-4 (moved 2026-12-18 from S:10179) | KM-4, the conformance replay |
| KM-7 | **One convergence test, read twice** (UNREVIEWED (bounds re-pin statements, 2026-12-18), pin `af040ad00`; expected to change within v0.2.2). The top-of-loop test before the polish (`convergence_conjuncts` S:10178 on `measure_kkt` (KM-1), the caller-unit gate S:10189-10194, the caller-stationarity guard S:10215-10223) and the probe `converges_with_answer` (S:13804-13834: the same conjuncts, gate and guard on `measure_kkt(seam, st.ev, st.x, lift(qs.λe), qs.λi)`, no polish) are one function `σ.CT x bundle λe λi`. Per major (`KM_7 cfg s a`): (a) a passing test before the polish gives the recorded `converged` (the polish only adds passes, S:10231-10259); (b) a passing test gives `kf` (KM-2); (c) the recorded probe bits are `CT` at the dispatch state's `x`, bundle and the answer's lifted prices. (c) is exact only when no B2 fired: the probe's caller gate reads `mj.caller_row`, measured before B2 (S:9532-9550, 13817). [R] | S:10170-10276, 13796-13834, 9532-9550, 9758 | yes: **TRACE @ S:11089, S:11365 and S:10178**: the probe's verdict and the test's verdict with their inputs; the replay recomputes both from one function | `passZero_next_converged`, `refused_*` (bounds re-pin Part C) |

**Counts: 7 rows. 7 assertable, 0 not assertable.** (KM-7 added UNREVIEWED (bounds re-pin statements, 2026-12-18); they were 6 and 6.)

## NOT promised (condition 4)

- **The residuals decrease** along accepted steps, or along any run.
- **`kkt.feasibility` and `h` agree.** `feasibility` is an inf-norm reading (rows and bounds,
  per SI:624 ("the engine-unit inf-norm") and [I] for the bound part). `h` is the l1 row measure (EV-4). They can rank two
  points differently, which is why the design's SE-1 `hforce` fails (design finding 3).
- **The caller-unit gate agrees with the engine gate** on a scaled solve.
- **`converged` is ever reached.**

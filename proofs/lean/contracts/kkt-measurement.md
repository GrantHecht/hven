# Contract sheet: KKT measurement and the feasibility gates

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). UNREVIEWED (P0). Abbreviations are in `README.md`.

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

`measure_kkt` S:1289-1312. Re-measure note: S:9111-9118. Measurement into the row: S:9364-9373.
`FeasibilityGates`: SI:623-652. `MajorState::feasibility_gates`: S:5646-5648. Convergence test:
S:10016-10118.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| KM-1 | **Pure function of what is in hand.** `measure_kkt(seam, ev, x, λe, λi)` reads the bundle already held and makes no model callback (S:9111-9118: "calls the model not at all"). So re-measuring after a state change (P5 at S:9795, polish at S:10087, HF at S:13432-13435) is a function application. [R comment; I body: `evaluate_kkt`/`evaluate_kkt_over` not traced] | S:1289-1312, 9111-9118 | yes: **ASSERT @ S:9606**: a second `measure_kkt` on the same arguments compares bitwise equal, and the model's eval counters do not move | P1: `kkt` as a function in `Maj`; P5 re-measure (design §2.2 hazard row 8) |
| KM-2 | **Non-finite measurement is all-NaN.** `kkt.finite = false` implies every residual is NaN, never a 0.0 that would read as converged (S:9650-9655). A bundle with a non-finite value or gradient gives `kkt.finite = false`. [R comment at S:9650-9655; I for the implication from the bundle] | S:9625, 9650-9656 | yes: **ASSERT @ S:9625**: `!mj.kkt.finite → isnan(stationarity) ∧ isnan(feasibility) ∧ isnan(complementarity)`; and `!st.ev.all_finite → !mj.kkt.finite` | N1/T1 guard (`¬kkt.finite`); T2 cannot fire on a non-finite point |
| KM-3 | **Gate semantics (transcribed).** `engine_within t ↔ engine ≤ t`; `within t ↔ engine_within t ∧ (¬callerGuard ∨ caller ≤ t)`, so `within → engine_within`; `no_worse_than` and `improves_on` as at SI:641-651. Every comparison is false on NaN (SI:628-629). [R] | SI:630-652 | yes: **UNIT** on `FeasibilityGates` (NaN on each side; `callerGuard` both ways) | T8/T11 (`feasFail`), T10/T13 (`trust_region_floor_exit`), R3, R5' (no-worse revert), HF gate |
| KM-4 | **The convergence predicate is transcribed.** `converged := stat ≤ optTol ∧ engine_within feasTol ∧ compl ≤ optTol ∧ dual_sign_within optTol` (S:10017-10020). It is then refused when a caller-unit gate is active and fails (S:10031-10036), and refused again by the caller-stationarity guard unless the polish is adopted (S:10057-10118). The gates themselves stay uninterpreted. [R] | S:10017-10118 | yes: **TRACE @ S:10179**: the row's `tested_*` readings and `converged`; the replay recomputes the four conjuncts from the row (tolerances from the options) | T2, T3/T4's `¬converged`, P7 polish |
| KM-5 | **Same point, same measure (rule 8).** The row's `violation_l1` is `constraint_violation_l1(st.ev)` at the point being measured (S:9372). It is the `hOld` every judge call reads (S:11391, 11564, 11829). The row's `tr_radius` is `st.delta` at measurement (S:9373). [R] | S:9364-9373, 11391, 11564, 11829 | yes: **TRACE @ every push**: `row.violation_l1` and `row.tr_radius`. The replay checks `tr_radius ≥ trust_region_min` (FP-1) and that `h_old` in the judge equals `violation_l1` | funnel lemmas (`hOld`), P2 (f) radius ≥ min via the row |
| KM-6 | **Measured readings are the tested readings.** `tested_stationarity/feasibility/complementarity` are copied from the same `kkt` the convergence test reads (S:9368-9370), and are re-taken after P5 and after a polish adoption (S:9796, 10097). [R] | S:9364-9370, 9796, 10097 | yes: **TRACE @ S:10179**, as KM-4 | KM-4, the conformance replay |

**Counts: 6 rows. 6 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **The residuals decrease** along accepted steps, or along any run.
- **`kkt.feasibility` and `h` agree.** `feasibility` is an inf-norm reading (rows and bounds,
  per SI:624 ("the engine-unit inf-norm") and [I] for the bound part). `h` is the l1 row measure (EV-4). They can rank two
  points differently, which is why the design's SE-1 `hforce` fails (design finding 3).
- **The caller-unit gate agrees with the engine gate** on a scaled solve.
- **`converged` is ever reached.**

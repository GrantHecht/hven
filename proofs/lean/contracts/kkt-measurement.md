# Contract sheet: KKT measurement and the feasibility gates

Code pin `f651ed1f8`. UNREVIEWED (P0). Abbreviations are in `README.md`.

## Scope

`measure_kkt` (S:1266-1289) and the gate object `FeasibilityGates` (SI:630-652), which "the one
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

## C++ anchors (verified at `f651ed1f8`)

`measure_kkt` S:1266-1289. Re-measure note: S:8979-8986. Measurement into the row: S:9232-9241.
`FeasibilityGates`: SI:623-652. `MajorState::feasibility_gates`: S:5550-5552. Convergence test:
S:9884-9986.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| KM-1 | **Pure function of what is in hand.** `measure_kkt(seam, ev, x, λe, λi)` reads the bundle already held and makes no model callback (S:8979-8986: "calls the model not at all"). So re-measuring after a state change (P5 at S:9663, polish at S:9955, HF at S:13227-13230) is a function application. [R comment; I body: `evaluate_kkt`/`evaluate_kkt_over` not traced] | S:1266-1289, 8979-8986 | yes: **ASSERT @ S:9474**: a second `measure_kkt` on the same arguments compares bitwise equal, and the model's eval counters do not move | P1: `kkt` as a function in `Maj`; P5 re-measure (design §2.2 hazard row 8) |
| KM-2 | **Non-finite measurement is all-NaN.** `kkt.finite = false` implies every residual is NaN, never a 0.0 that would read as converged (S:9518-9523). A bundle with a non-finite value or gradient gives `kkt.finite = false`. [R comment at S:9518-9523; I for the implication from the bundle] | S:9493, 9518-9524 | yes: **ASSERT @ S:9493**: `!mj.kkt.finite → isnan(stationarity) ∧ isnan(feasibility) ∧ isnan(complementarity)`; and `!st.ev.all_finite → !mj.kkt.finite` | N1/T1 guard (`¬kkt.finite`); T2 cannot fire on a non-finite point |
| KM-3 | **Gate semantics (transcribed).** `engine_within t ↔ engine ≤ t`; `within t ↔ engine_within t ∧ (¬callerGuard ∨ caller ≤ t)`, so `within → engine_within`; `no_worse_than` and `improves_on` as at SI:641-651. Every comparison is false on NaN (SI:628-629). [R] | SI:630-652 | yes: **UNIT** on `FeasibilityGates` (NaN on each side; `callerGuard` both ways) | T8/T11 (`feasFail`), T10/T13 (`trust_region_floor_exit`), R3, R5' (no-worse revert), HF gate |
| KM-4 | **The convergence predicate is transcribed.** `converged := stat ≤ optTol ∧ engine_within feasTol ∧ compl ≤ optTol ∧ dual_sign_within optTol` (S:9885-9888). It is then refused when a caller-unit gate is active and fails (S:9899-9904), and refused again by the caller-stationarity guard unless the polish is adopted (S:9925-9986). The gates themselves stay uninterpreted. [R] | S:9885-9986 | yes: **TRACE @ S:10047**: the row's `tested_*` readings and `converged`; the replay recomputes the four conjuncts from the row (tolerances from the options) | T2, T3/T4's `¬converged`, P7 polish |
| KM-5 | **Same point, same measure (rule 8).** The row's `violation_l1` is `constraint_violation_l1(st.ev)` at the point being measured (S:9240). It is the `hOld` every judge call reads (S:11240, 11413, 11665). The row's `tr_radius` is `st.delta` at measurement (S:9241). [R] | S:9232-9241, 11240, 11413, 11665 | yes: **TRACE @ every push**: `row.violation_l1` and `row.tr_radius`. The replay checks `tr_radius ≥ trust_region_min` (FP-1) and that `h_old` in the judge equals `violation_l1` | funnel lemmas (`hOld`), P2 (f) radius ≥ min via the row |
| KM-6 | **Measured readings are the tested readings.** `tested_stationarity/feasibility/complementarity` are copied from the same `kkt` the convergence test reads (S:9236-9238), and are re-taken after P5 and after a polish adoption (S:9664, 9965). [R] | S:9232-9238, 9664, 9965 | yes: **TRACE @ S:10047**, as KM-4 | KM-4, the conformance replay |

**Counts: 6 rows. 6 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **The residuals decrease** along accepted steps, or along any run.
- **`kkt.feasibility` and `h` agree.** `feasibility` is an inf-norm reading (rows and bounds,
  per SI:624 ("the engine-unit inf-norm") and [I] for the bound part). `h` is the l1 row measure (EV-4). They can rank two
  points differently, which is why the design's SE-1 `hforce` fails (design finding 3).
- **The caller-unit gate agrees with the engine gate** on a scaled solve.
- **`converged` is ever reached.**

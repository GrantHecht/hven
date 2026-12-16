# Contract sheet: `Pol`, multiplier proposals (stationarity polish, Hessian-free multipliers)

Code pin `ef0cc6796`. UNREVIEWED (P0). Abbreviations are in `README.md`.

## Scope

`polish_stationarity_multipliers` (called at S:9948-9951) and `hessian_free_multipliers` (called
at S:13230-13237). Design §4: these "only propose", and the driver's own measured test decides
adoption, so **no contract is needed beyond totality**. This sheet records the adoption tests that
make that true. They are transcribed driver code, not oracle promises.

## Lean signature (text, not compiled)

```lean
def polOracle : PolIn → Option (Vec me × Vec mi) × (factorizations : ℕ) → Prop  -- any output
def hfOracle  : HfIn  → Option (Vec me × Vec mi) × (factorizations : ℕ) → Prop  -- any output
```

## C++ anchors (verified at `ef0cc6796`)

Polish: S:9925-9986 (trigger S:9925-9940, budget S:9941-9943, adoption S:9954-9968, refusal
S:9970-9984). Hessian-free: S:13201-13257. T5 use: S:10220-10240.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| POL-1 | **Polish trigger (transcribed).** The polish runs only when `converged` (four conjuncts and the caller-unit gate), `column_units_ ≠ null`, the caller-stationarity guard refuses, and `polish_allowed` (no factorization ceiling, or below it). [R] | S:9899-9945 | yes: **TRACE @ S:9947**: `stationarity_polishes` delta per major | T2, P7 |
| POL-2 | **Adoption is decided by a re-measurement (transcribed).** A proposal is adopted iff `measure_kkt` at the proposal gives `stat ≤ optTol ∧ feas ≤ feasTol ∧ compl ≤ optTol ∧ dual_sign_within ∧ guard.accepted`. Adoption sets `λ := proposal` and `kkt := k`, and re-measures the row. **`x` is unchanged.** [R] | S:9954-9968 | yes: **ASSERT @ S:9967**: `st.x` unchanged across the block; `mj.kkt` equals a fresh `measure_kkt` | T2 (`converged` stays true only with adoption) |
| POL-3 | **No adoption refuses convergence.** Without adoption, `converged := false`, and the guard window may set `guard_stalled`, which becomes T4's `/GUARD` limit (S:9970-9984, 10038). [R] | S:9970-9984, 10038 | yes: **TRACE @ S:10047**: limit sub-label `/GUARD` only after a refusal with `guard_stalled` | T4 |
| POL-4 | **Hessian-free certificate gates and test (transcribed).** The certificate is attempted only in the main driver, when `kkt.finite`, `ev.all_finite`, the Jacobians are finite, a subproblem has been built, **H is the only non-finite block** (`!stored_values_finite(H)` with `g`, `be`, `bi`, `Ae`, `Ai` finite), the gates are within, and the work budget is left. The proposal is adopted iff `k.finite ∧ stat ≤ optTol ∧ compl ≤ optTol` (and the caller guard on a column-scaled solve). [R] | S:13204-13250 | yes: **UNIT**: a model with an infinite Hessian at a KKT point; expect label `HF_CERT` | T5 |
| POL-5 | **Work is counted.** Each call adds a non-negative factorization count (S:9952, 13234). [I: non-negativity] | S:9952, 13234 | yes: **ASSERT** each addend `>= 0` | LA-5 |

**Counts: 5 rows. 5 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **A proposal exists** (`some`), or is a KKT multiplier, or is unique.
- **The polish succeeds when the point is truly stationary.**
- **The Hessian-free certificate fires at every KKT point with a non-finite Hessian.**

# Contract sheet: `Pol`, multiplier proposals (stationarity polish, Hessian-free multipliers)

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README "Independent review of the base sheets"). Abbreviations are in `README.md`.

## Scope

`polish_stationarity_multipliers` (called at S:10080-10083) and `hessian_free_multipliers` (called
at S:13435-13442). Design §4: these "only propose", and the driver's own measured test decides
adoption, so **no contract is needed beyond totality**. This sheet records the adoption tests that
make that true. They are transcribed driver code, not oracle promises.

## Lean signature (text, not compiled)

```lean
def polOracle : PolIn → Option (Vec me × Vec mi) × (factorizations : ℕ) → Prop  -- any output
def hfOracle  : HfIn  → Option (Vec me × Vec mi) × (factorizations : ℕ) → Prop  -- any output
```

## C++ anchors (verified at `907091f84`)

Polish: S:10057-10118 (trigger S:10057-10072, budget S:10073-10075, adoption S:10086-10100, refusal
S:10102-10116). Hessian-free: S:13406-13462. T5 use: S:10352-10372.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| POL-1 | **Polish trigger (transcribed).** The polish runs only when `converged` (four conjuncts and the caller-unit gate), `column_units_ ≠ null`, the caller-stationarity guard refuses, and `polish_allowed` (no factorization ceiling, or below it). [R] | S:10031-10077 | yes: **TRACE @ S:10079**: `stationarity_polishes` delta per major | T2, P7 |
| POL-2 | **Adoption is decided by a re-measurement (transcribed).** A proposal is adopted iff `measure_kkt` at the proposal gives `stat ≤ optTol ∧ feas ≤ feasTol ∧ compl ≤ optTol ∧ dual_sign_within ∧ guard.accepted`. Adoption sets `λ := proposal` and `kkt := k`, and re-measures the row. **`x` is unchanged.** [R] | S:10086-10100 | yes: **ASSERT @ S:10099**: `st.x` unchanged across the block; `mj.kkt` equals a fresh `measure_kkt` | T2 (`converged` stays true only with adoption) |
| POL-3 | **No adoption refuses convergence.** Without adoption, `converged := false`, and the guard window may set `guard_stalled`, which becomes T4's `/GUARD` limit (S:10102-10116, 10170). [R] | S:10102-10116, 10170 | yes: **TRACE @ S:10179**: limit sub-label `/GUARD` only after a refusal with `guard_stalled` | T4 |
| POL-4 | **Hessian-free certificate gates and test (transcribed).** The certificate is attempted only in the main driver, when `kkt.finite`, `ev.all_finite`, the Jacobians are finite, a subproblem has been built, **H is the only non-finite block** (`!stored_values_finite(H)` with `g`, `be`, `bi`, `Ae`, `Ai` finite), the gates are within, and the work budget is left. The proposal is adopted iff `k.finite ∧ stat ≤ optTol ∧ compl ≤ optTol` (and the caller guard on a column-scaled solve). [R] | S:13409-13455 | yes: **UNIT**: a model with an infinite Hessian at a KKT point; expect label `HF_CERT` | T5 |
| POL-5 | **Work is counted.** Each call adds a non-negative factorization count (S:10084, 13439). [I: non-negativity] | S:10084, 13439 | yes: **ASSERT** each addend `>= 0`. These are this sheet's two calls only; the complete census of the solve's factorization addends is LA-5's ASSERT (`linear-algebra.md`, completed 2026-12-18), which covers these two sites and the ones they do not | LA-5 |

**Counts: 5 rows. 5 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **A proposal exists** (`some`), or is a KKT multiplier, or is unique.
- **The polish succeeds when the point is truly stationary.**
- **The Hessian-free certificate fires at every KKT point with a non-finite Hessian.**

# CONTRACT SHEET — EXACT FARKAS RECHECK (`exact_sum.{h,cpp}`, `walk_engine.cpp` `farkas_exact_exceeds` / `farkas_certifies`)

STATUS: group 11 — proved, STATEMENT REVIEWED (the lead's reviewed wording, faithfulness review at
`9b02b23b6`, NO BLOCKER). Formalized against `origin/m8-integration` @ `8b9280332`
(`exact_sum.{h,cpp}`, `walk_engine.cpp`); the shipped `ExactAccumulator` at `786a41b95` is
identical to the formalized one. Argued from the code, NOT formalized: the dense-model/sparse-walk
equivalence, input finiteness on a true result, the rounded filter, the floating-point `margin`,
V0 validation, the `< 2³¹` dimension limits.

## WHAT IS PROVED

All in EXACT integer arithmetic (ℕ/ℤ), with every C++ integer operation shown to stay inside its
type (`uint32_t`, `uint64_t`, `int64_t`) and every array index in range — so the unbounded
semantics proved is the machine's.

- The integer `ExactAccumulator` decodes finite binary64 words exactly — decoded `±m·2^e` equals
  the IEEE value, `m < 2⁵³`, `−1074 ≤ e ≤ 971`; inf/NaN are refused; `±0` give `m = 0`
  (`decode_val`, `decode_bounds`, `decode_none_iff`, `decode_negZero`).
- It places every product of one to three factors exactly (exact base-2³² multiplication, no
  `uint64_t` wrap, no out-of-bounds write; `carry_spec`, `mulDigits_spec`, `prodDigits_spec`,
  `shift_spec`, `place_index_le`).
- It normalizes without overflow for up to 2²⁵⁴ products (`int64_t`-safe, value-preserving,
  normal-form result; invariant maintained under `add_product` with normalization every 2³⁰
  products; `normalize_spec`, `inv_add`, `inv_normalize`, `top_digit_safe`).
- `sign()` returns the exact sign of the real sum of the products, for any run of ≤ 2²⁵⁴ valid
  calls of 1–3 finite factors (`sign_exact`, `accSign_exact`).
- `farkas_exact_exceeds`, modelled as a dense walk over finite inputs, returns true EXACTLY when
  every column with a nonzero exact coefficient `w_i` has its needed side usable
  (`|c| < infinite_bound`) and the exact certificate value exceeds the threshold:
  `S − T > 0` with `S = Σ_{w_i≠0} w_i c_i − y_Eᵀb_E − y_Iᵀb_I`, `T` the threshold double entered
  as the negated one-factor product (`exceeds_iff`).
- Composed with Theorem F(i): when `farkas_certifies` returns true with `y_I ≥ 0` (the clipped
  `y`) and a NON-NEGATIVE threshold `T ≥ 0`, the QP object it was given — its box and trust region
  included — has no real solution of its equality, inequality and box constraints
  (`certifies_infeasible`; only usable sides constrain `x`, so every point of the QP's box
  qualifies).
- Tolerance-relaxed form: rows satisfied within `ρ` are also excluded IF additionally
  `T ≥ Σ|y_E|ρ_E + Σ y_I ρ_I` (`certifies_infeasible_tol`). The code's rounded `10·margin` is NOT
  proved to satisfy this — the relaxed claim must not be cited from the shipped margin.

## UNDER WHICH HYPOTHESES

- Finite inputs: every decoded word is a finite double (decode refuses inf/NaN); the walk model's
  equivalence with the code assumes finite inputs. The finiteness of the inputs on a true result
  is ARGUED from the code, not formalized.
- Accumulator usage bounds: 1–3 factors per `add_product` (≤ 6 base-2³² digits before a multiply);
  at most 2²⁵⁴ products in one accumulation; the internal normalization cadence (every 2³⁰
  products) as coded.
- The dense walk model: the code's SPARSE walk is argued (not proved) equal to the dense model for
  finite inputs.
- For the infeasibility claim: `y_I ≥ 0` (guaranteed by the code's clipping) and `T ≥ 0`. `T` is
  non-negative UNLESS `feasibility_tol < 0` and `dual_regularization` is non-finite — a
  combination no validation is known to exclude; it is a REQUIRED hypothesis, not a theorem.
  *(2026-12-14: at the formalized pin `8b9280332` the statement above stands; as of `3834e933e`
  the hypothesis is GUARANTEED by the recheck's own refusal — `src/qp/walk/walk_engine.cpp:7084`,
  `if (!(threshold >= 0.0)) return false;` where `T` is formed — which fails closed on a negative
  or NaN threshold. The Lean theorems are unchanged; the hypothesis is discharged by construction
  at that commit.)*
- For the tolerance-relaxed claim only: `T ≥ Σ|y_E|ρ_E + Σ y_I ρ_I` (unproved for the rounded
  `10·margin`).
- No floating-point environment hypothesis: the certificate path is exact integer arithmetic (no
  FpEnvGuard dependence); only decoding requires the inputs to BE finite doubles.
- This module's exactness claims are per-accumulator-run; they do not depend on accumulation
  ORDER (any order of ≤ 2²⁵⁴ valid `add_product` calls is covered).

## WHAT THE CODE MUST GUARANTEE

- VALIDATION rejects what the theorems exclude: before citing infeasibility from
  `farkas_certifies`, guarantee `T ≥ 0` — reject `feasibility_tol < 0`, or non-finite
  `dual_regularization`, or check the computed threshold's sign directly. Today nothing is known
  to exclude the bad combination: this is the sheet's one open validation obligation.
  *(2026-12-14: CLOSED on the release line — as of `3834e933e` the recheck checks the computed
  threshold's sign directly, `src/qp/walk/walk_engine.cpp:7084`
  (`if (!(threshold >= 0.0)) return false;`), failing closed on `T` not `≥ 0`, NaN included; the
  refusal can only turn a certified outcome into a non-certified one, never the reverse. The
  obligation remains open only at the historical `8b9280332` pin.)*
- Keep the walk's finiteness refusals: a true result must only be reachable on finite inputs
  (the argued leg of the proof).
- Respect the accumulator limits: 1–3 finite factors per call, ≤ 2²⁵⁴ products, the 2³⁰
  normalization cadence; do not change limb counts, digit widths, or cadence without re-proof
  (the proofs are about the 204-digit layout as shipped).
- The rounded pre-filter may only ever REJECT (it is not formalized; soundness rests on the exact
  recheck being the one that accepts). Any change making the filter accept without the exact
  recheck voids the reviewed claim.
- Do not claim the tolerance-relaxed exclusion from the shipped `10·margin`; cite only the exact
  (ρ = 0) infeasibility unless the margin is separately proved to cover `Σ|y_E|ρ_E + Σ y_I ρ_I`.
- Keep the `< 2³¹` dimension limits and V0 validation (`kInvalidInput`) in force: the in-type /
  in-bounds integer proofs are stated for inputs those validations admit, and neither the limits
  nor V0 are formalized.
- The infeasibility claim is about the QP OBJECT HANDED TO the recheck (its box, trust region
  included): callers must not widen the claim to a different box or to the unclipped `y`.

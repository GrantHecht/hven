# CONTRACT SHEET — DESCENT CERTIFICATE MODULE (dense design §5.5, group 15; `descent_certificate.cpp` @ `8eb564cb5`)

STATUS: every result below is proved in Lean. The value-level results of `T_hi` (`OutwardOps`,
`landedOps` and their theorems, listed under CERT) are REVIEWED 2026-12-21 (independent statement
review @ `68a7aa137`; the statements and this sheet were read before they were committed; no blocking
finding; its notes were applied afterwards, in wording only, and the code pin below was completed).
For all the others the statement is REVIEWED (the groups 14–15 faithfulness
review at `79475b9bb`; the `FPModelR` isolation at `5303d13ea`, which that review predates, is
REVIEWED 2026-12-18 by the groups 5–10 re-scoped review at `ff233ad5b`: the two laws live only in
`FPModelR`, are used only in `axpy_coord_sound`, and no groups 9–14 theorem uses
`FPModelR`; two of those files name it in docstrings only); the
reviewed wording is the groups 14–15 PERMITTED WORDING paragraph — cite it with that paragraph's
scope: descent is proved under full symmetric-matrix and `h_max` hypotheses. The theorems are
formalized against the APPROVED TRANSCRIPTION of design §5.5 (errata G5, G6 applied).

CODE PIN, by commit and sha256:

- `src/qp/kernel/descent_certificate.cpp` @ `8eb564cb5`,
  `c9d0746df828d699b437fb38bbb4b1bab2ca924ef4b1659cd409038d10023a3e`
- `include/hven/detail/qp/kernel/descent_certificate.h` @ `7c240e7dd`,
  `8e28424d750160821fd6033c1f0b8fa2b1e8ae0986dee52e4608f18c0795543c`
- `src/qp/kernel/fp_outward.cpp` @ `8eb564cb5`,
  `43804e4cddd54555f9fe6b2454582dc6b82d73f9dadc0dfb59e1e5289921ac8f`
- `include/hven/detail/qp/kernel/fp_outward.h` @ `8eb564cb5`,
  `07f8451bfdcc8ede1e9ba75d7ddb9dcacadff3b69f5e61cd21450b726e58f611`

The comparison below was made at `8eb564cb5`. `descent_certificate.h` @ `7c240e7dd` differs from the
version compared (`88a650bf95bc4bbdcb204324f867cd43c60b16b16dc25e2a865596c6778fe37c`) only in a
comment, which now says that an overflow turned into a finite bound may still be certified.

NO LONGER IN THE LIBRARY: `certified_axpy`, `choose_step`, `certify_descent` and `bound_line_model`.
The kernel takes its steps without a proof of their descent, `rounded_step` forms the same point
without the deviation bound, and where slope and curvature are enclosed they come from exact sums.
What this sheet says of the step, of the step rule, of the descent test and of the line model holds
at the pin only. The enclosures of the gradient and of `H d` are still used.

At the pin the module existed and the solver did not call it.
The formulas of the code were compared with the transcription by reading; `add_up`, `mul_up`,
`mul_dn` and `T_hi` also by running the compiled code on edge values and random inputs, with no
difference found. This is not a proof. The code
walks the STORED entries of a sparse row (`r_j` = row length); the end-to-end theorem
`dense_descent_fp` has dense rows, so for a sparse `H` the module rests on the per-row theorems and
the modular descent theorem.

`α_s` AS WRITTEN IS REFUTED (`alphaSRaw_wrong_sign`, witness `alphaSRaw_neg_example` — a genuine
binary64 counterexample mechanism: any positive quotient `< η/2`); the proved form carries a clamp
at 0. The `r_j·η` necessity and the `Γ(r_j)`-insufficiency for `ε_g` are argued, not formalized
(per the `79475b9bb` relabel both are "used by the proof, necessity not shown"); the sufficiency
directions are proved.

## WHAT IS PROVED

- Claim AX, per coordinate: with `t_j = fl(α·d_j)`, `s_j = fl(x_j + t_j)`, and `x⁺_j` ANY real
  (snap, clamp, or `s_j` itself — all covered through `c_j`), the stored coordinate deviates from
  the ideal `x_j + α·d_j` by at most `δ_hi,j = (u ×up (|s_j| +up |t_j|)) +up η +up c_j`
  (`axpy_coord_sound`); `c_j = succ(|fl(x⁺_j − s_j)|)` bounds `|x⁺_j − s_j|` for EVERY real
  `x⁺_j`, the snap value included, with nothing assumed of it (`axpyC_ge`); a copied coordinate
  deviates by 0 (`axpy_copied`).
- The line-model bounds: `ε_g,j = (Γ(r_j+1) ×up (|g_j| +up a_j)) +up r_j·η` bounds the
  gradient-row loop's error and `ε_h,j = (Γ(r_j) ×up a_j) +up r_j·η` the curvature-row loop's
  (`rowGHat_err`, `rowHHat_err`); the true slope and curvature are enclosed,
  `γ = ∇q(x)ᵀd ≤ γ_hi` and `κ_lo ≤ κ = dᵀHd ≤ κ_hi`, for the computed
  `γ_hi = γ̂ +up E_dot(n,P_γ) +up dot_hi(ε_g,|d|)`,
  `κ_hi = κ̂ +up E_dot(n,P_κ) +up dot_hi(|d|,ε_h)`,
  `κ_lo = (κ̂ −dn E_dot(n,P_κ)) −dn dot_hi(|d|,ε_h)` (`gammaHi_sound`, `kappaHi_sound`,
  `kappaLo_sound`); the orientation transfers `γ̂ ≤ γ_hi` and `κ_lo ≤ κ̂` hold
  (`gammaHiF_ge_dotFl`, `kappaLoF_le_dotFl`).
- CERT and Theorem D-FP: errata G5's two-branch `P` is a true upper endpoint of `α²·κ_hi`, the
  underflowed `α ×dn α = pred(0) = −η` case INCLUDED — the flagged `α ×dn α` shape is SOUND as
  written, no guard needed, because the rounded product multiplies (never divides by) `κ_hi`
  (`certP_ge`). `0 < α` and `T_hi(α) < 0` imply `q(x⁺) < q(x)` EXACTLY for the stored `x`, `x⁺`
  and the QP's own `g`, `H` — modularly (`certified_descent_fp`) and end-to-end with EVERY input
  computed as designed: `ĝ`, `ε_g`, `ĥ`, `ε_h`, the `dot_hi` values, the AXPY `δ_hi`
  (`dense_descent_fp`; `denseGHat_err`, `denseHHat_err`, `dense_kappaLo_sound`).
- CERT WITH OVERFLOW: the modular theorem holds for operations on binary64 values that satisfy three
  facts, each for finite operands and a finite result: `a + b ≤ add_up(a, b)`,
  `a·b ≤ mul_up(a, b)`, `mul_dn(a, b) ≤ a·b` (`OutwardOps.certified_descent_fp`; then
  `q(x⁺) − q(x) ≤ T_hi`, `OutwardOps.certThi_ge`). It needs the result of every operation of `T_hi`
  to be finite (`CertFinite`). For the code's operations, modelled with a largest finite value and
  with infinities and NaN (`landedOps`, `landedOps_rules`), a finite `T_hi` implies all of these
  (`certFinite_of_total`), so `isfinite(T_hi)` and `T_hi < 0` are enough WITH THE OTHER HYPOTHESES
  of the modular theorem: `H` symmetric, `α > 0`, and true bounds `γ_hi`, `κ_hi`, `ε_g`, `ε_h`,
  `δ_hi`, `h_max` (`certified_descent_of_total`). The test does not check that the bounds are true.
- A CONCEALED OVERFLOW CAN BE CERTIFIED, and the certificate is then still true. `succ(−∞)` is
  `−DBL_MAX` and `pred(+∞)` is `DBL_MAX`, so an operation whose rounded result is infinite can
  return a finite bound (`landed_mulUp_conceals`, `landed_mulDn_conceals`). The certified
  instance in Lean, `concealed_overflow`, is EXACT ARITHMETIC with largest value 64, not a binary64
  execution. In binary64 (run on the compiled module, not proved): one variable, `H = 0`,
  `g = −2¹⁰⁰⁰`, `x = 0`, `d = 1`, `α = 2³⁰` is certified although `fl(α·γ_hi) = −∞` (the test
  `DescentCertFixture.OverflowingLineTermIsCertified` in `tests/qp/test_descent_certificate.cpp` @
  `7c240e7dd`). In the code this can happen at four operations of the descent test (`descent_certificate.cpp:423-425`):
  `α ×up γ_hi` below `−DBL_MAX`; `α ×dn α` above `DBL_MAX`; `(α ×dn α) ×up κ_hi` below `−DBL_MAX`;
  and the sum of the two line terms below `−DBL_MAX`.
- The computed step-rule inputs (errata G6): `α_D ≤ −2γ_hi/κ_hi` (`alphaD_le`); the GUARDED
  `α_s := max(0, (−γ_hi) /dn κ_hi)` satisfies `0 ≤ α_s ≤ −γ_hi/κ_hi` (`alphaS_bounds`);
  `α_c = fl(−γ̂/κ̂) ≥ 0` under `γ̂ ≤ 0 < κ̂` (`alphaC_nonneg`); branch (c)'s threshold dominates
  `2γ_hi/|κ_hi|` (`tauC_ge`); the computed `StepInputs` are Admissible, so every ideal step-rule
  property transfers — in particular a moving step `α > 0` returned by the rule certifies
  `q(x + αd) < q(x)` given true `γ_hi`/`κ_hi` bounds (`computedInputs_admissible`,
  `computed_stepRule_descent`).
- REFUTED: `α_s := (−γ_hi) /dn κ_hi` AS WRITTEN. When the positive quotient underflows to a
  rounded 0 (binary64: any value `< η/2`), `α_s = pred(0) = −η < 0`, violating `0 ≤ α_s`, and the
  rule can RETURN the negative moving step — a soundness defect (`alphaSRaw_wrong_sign`,
  `alphaSRaw_neg_example`).

## UNDER WHICH HYPOTHESES

- MODEL SCOPE: binary64 round-to-nearest-even with gradual underflow and an UNBOUNDED exponent;
  every theorem applies to a real execution ONLY when no floating-point operation overflows. The
  exception is the descent test `T_hi`, whose value-level theorems cover overflow (see CERT WITH
  OVERFLOW). The design's other non-finiteness refusals have no Lean counterpart (they only narrow
  the defined cases).
- The group-15 theorems, except the value-level ones, quantify over `FPModelR` — `FPModel` (groups
  9–14) EXTENDED by the two result-relative laws `fl_err_res` (`|fl(x) − x| ≤ u|fl(x)| + η/2`) and
  `fl_add_err_res` (`|fl(a+b) − (a+b)| ≤ u|fl(a+b)|`, doubles `a`, `b`). Their scope, in the
  approved wording: true of binary64 round-to-nearest-even with gradual underflow; FALSE under
  flush-to-zero / denormals-are-zero. (All other model laws also assume FTZ/DAZ cleared.) Platform
  assumptions, as stated with `FPModelR`: round-to-nearest-even with FTZ/DAZ cleared (`FpEnvGuard`;
  the guard's AArch64 half was compiled on one arm64 Mac, and one flush-to-zero and rounding check
  passed there); no x87 extended-precision evaluation; no FMA contraction or reassociation (a
  requirement on this module); no overflow.
- Finiteness / storedness: `x_j` stored doubles (Claim AX and `dense_descent_fp`); `g_j` stored
  doubles (`rowGHat_err`, `dense_descent_fp`).
- Dimension caps: `n + 1 ≤ 2²⁶` (dense end-to-end; `r_j + 1 ≤ 2²⁶` for `ε_g`, `r_j ≤ 2²⁶` for
  `ε_h`, `n ≤ 2²⁶` for the `E_dot` enclosures). Beyond them `Γ` is undefined — nothing is proved.
- `h_max`: `|H_ij| ≤ h_max` for all `i, j` and `0 ≤ h_max` (`certified_descent_fp`,
  `dense_descent_fp`).
- Step-rule orientation: `γ̂ ≤ 0` and `κ_lo ≤ κ̂` (the latter is a formula fact,
  `kappaLoF_le_dotFl`; the former is discharged in branch (b) by `γ̂ ≤ γ_hi < 0`,
  `gammaHiF_ge_dotFl`); the ratio test returns `α_max ≥ 0` (the ratio test itself is OUTSIDE this
  group).
- `CERT`'s gate: `α > 0` AND `T_hi(α) < 0`; the theorems cover only a finite
  `T_hi`. The finiteness clause of `CERT` is `isfinite(T_hi)`; the code's five other finiteness
  tests on `P`, the line term, the two sums and the second-order term are implied by it.
- Accumulations are the SERIAL loops as written: `dot_hi` is `s = add_up(s, mul_up(|a_k|,|b_k|))`,
  `Σup` is the serial `add_up` fold, the row loops are plain serial `s += fl(·)`; the gradient
  loop STARTS at `g_j` (hence `Γ(r_j+1)`), the curvature loop at `0.0` (hence `Γ(r_j)`).
  Reassociation or vectorization voids the proofs.
- AXPY is two separate operations (`fl(α·d_j)` then `fl(x_j + t_j)`), NO fma.

## WHAT THE CODE MUST GUARANTEE

- Runs under `FpEnvGuard` (round-to-nearest-even, FTZ/DAZ CLEARED, no traps). This is LOAD-BEARING
  beyond groups 9–14: the result-relative laws `fl_err_res`/`fl_add_err_res` are FALSE under
  FTZ/DAZ, so the AXPY bound Claim AX itself fails there.
- `α_s` MUST carry the clamp: `α_s = max(0, (−γ_hi) /dn κ_hi)` (equivalently refuse `α_s < 0`).
  Unclamped `α_s` is proved unsound (can return a negative moving step). With the clamp, `α_N = 0`
  maps to NoCertifiedStep inside the rule.
- Read `α_c` only under the rule's guards (`κ_lo > 0`, and in branch (b) `γ_hi < 0`): they are
  what discharges `γ̂ ≤ 0 < κ̂` for `α_c ≥ 0`.
- `α ×dn α` in `P` needs NO guard — keep it as written (proved sound, underflow included); do NOT
  "fix" it into a division shape (the refuted FROB-TRACK-FP/`c_hi` family).
- VALIDATION rejects what the theorems exclude: dimensions beyond the `2²⁶` caps, non-finite
  stored `x`/`g`. Implement the design's non-finite ⇒ NoCertifiedStep refusals (except
  for `α_c`, see IN THE STEP RULE) and `CERT`'s finiteness clause. Outside the descent test the
  refusals are the only cover for overflowed executions, which no theorem here covers.
- ALL INPUTS OF THE DESCENT TEST come from this module's own routines for the SAME `x`, `d`, `α`,
  `g` and `H`: `ĝ`, `ε_g` from `gradient_with_bound`, `ĥ`, `ε_h` from `hessian_product_with_bound`,
  the line model from `bound_line_model`, `δ_hi` (and `x⁺`) from `certified_axpy`, `h_max` from
  `hessian_entry_bound`, each with a successful return. `certify_descent` checks only that they are
  finite and of the right sign; it cannot see a stale or foreign input. This is the caller's duty.
- `h_max` computed as a true bound on `|H_ij|` (a max of absolute values).
- Exact operation shapes and serial order: two-op AXPY (no fma); `dot_hi`/`Σup` serial
  up-accumulation; gradient loop seeded with `g_j`, curvature loop with `0.0`; `Γ(r_j+1)` (not
  `Γ(r_j)`) in `ε_g`; `r_j·η` computed as `eta_times(r_j)` (exact for `r_j < 2⁵³`, needs no
  rounding direction); the `T_hi(α)` sum left-associated as transcribed.
- The ratio test (outside this group) must return a non-negative `α_max`.
- Keep the `+up η` and `+up r_j·η` absolute terms (the proofs consume them — necessity not shown
  by a formalized witness, and no theorem covers dropping them; only their coefficients carry
  slack).
- Reject non-finite INPUTS (an absent bound `±∞` and an absent blocker `α_max = +∞` are allowed).
- IN THE STEP, THE ROW LOOPS AND THE LINE MODEL: reject every execution in which an operation
  overflowed, before an outward operation, a clamp or a sign test can hide it. Such an execution is
  outside the theorems used there. By reading the code at the pin, an overflow there gives an
  infinity or a NaN that stays to a value the code tests (`:201`, `:216`, `:249`, `:278`,
  `:331-334`). This is an argument, not a theorem.
- IN THE STEP RULE: refuse a non-finite `2·(−γ_hi)`, `α_D` quotient or branch (c) threshold (`:363`,
  `:399`). An overflowed `α_c = fl(−γ̂/κ̂) = +∞` is NOT refused (`:380`): the comparison
  `α_c < α_D` fails and the rule uses `α_s`, which does not read `α_c`. The same argument, not a
  theorem.
- IN THE DESCENT TEST: test `isfinite(T_hi)`. The code does NOT refuse every overflowed operation
  there (see A CONCEALED OVERFLOW), and it need not: the finite bound is still on the right side.
  This rests on `succ(+∞) = +∞`, `succ(−∞) = −DBL_MAX`, `pred(v) = −succ(−v)`, NaN staying NaN, and
  on finite `δ_hi ≥ 0`, `h_max ≥ 0` and `α > 0`.
- Count the stored logical row terms correctly: `r_j` is the count of LOGICAL row terms with full
  symmetric coverage — a triangle-stored or otherwise sparse `H` must reconstruct the mirrored
  entries into the row walk — and `h_max` bounds every LOGICAL entry of `H`, not only the stored
  ones.
- The translation unit is compiled WITHOUT fast-math, reassociation, contraction or fma: any of
  them changes the operation shapes the proofs transcribe.
- The environment guard RESTORES the caller's floating-point environment on exit.
- Required tests: zero and subnormal ties; the normal/subnormal boundary; powers of two; the `α_s`
  counterexample (an underflowing positive quotient); CERT product underflow
  (`α ×dn α = pred(0) = −η`); FTZ/DAZ handling (the result-relative laws fail under FTZ/DAZ — the
  guard must clear them and the tests must prove it); overflow (a refused case, and a concealed one:
  `α·γ_hi` below `−DBL_MAX` with a finite `T_hi`; both are in
  `tests/qp/test_descent_certificate.cpp` @ `7c240e7dd`: `OverflowIsRefused`,
  `OverflowingLineTermIsCertified`); sparse-symmetry reconstruction.

# Contract sheet: `SO`, the restoration second-order certificate probe

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README "Independent review of the base sheets"). Abbreviations are in `README.md`.

**Bounds re-pin to `d172481b1` (UNREVIEWED (bounds re-pin statements, 2026-12-18)).** The rows marked so below are re-pinned to code pin `d172481b1` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`); every other row keeps pin `907091f84` until the final anchor pass at the code commit that follows `d172481b1` (README correction 40).

## Scope

`check_restoration_second_order` (SO2H:180-185; body in SO2C) as the restoration escape loop calls
it (S:8272-8444). In P1 the escape loop sits **inside** the restoration sub-solve oracle
(`restoration-subsolve.md`), because restoration stays a SUB-SOLVE ORACLE. So P1/P2 consume these
rows only through RS rows. The sheet exists so that RS-12/RS-13 have a stated basis, and so that a
later phase that opens the loop has its contract ready. P3b (`SqpDriverDepth1`, proved and
REVIEWED 2026-12-17) consumes SO-3 in ε-form for the escape restart's box; no other row of this
sheet is consumed by a proof.

## Lean signature (text, not compiled)

```lean
inductive SoLimit | none | work | time | stop
inductive SoOutcome
  | passed
  | refuted (xEsc : Vec n) (hEsc : ℝ)
  | limited (why : SoLimitedReason)
  | stopped (by : SoLimit)

structure SoIn where
  model : RestoBase        -- resto_base: the parent model, row-restricted when resto_rows is set
  x : Vec n; lamE lamI : …; feasTol statTol : ℝ; exact : Bool; facLeft : Option ℕ

def soOracle : SoIn → SoOutcome × (work : ℕ × ℕ × ℕ) → Prop
```

## C++ anchors (verified at `907091f84`)

SO2H:112-137 (enums), SO2H:139-155 (input), SO2H:157-178 (result), SO2H:180-185 (no-throw
contract). SO2C:538-548 (`box_room`), SO2C:693-744 (`confirm_and_escape`), SO2C:747-771
(`try_candidate`). Driver use: S:8272-8444.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| SO-1 | **Outcome enum.** Exactly one of `passed`, `refuted`, `limited`, `stopped`. [R] | SO2H:112 | **NOT ASSERTABLE** as a runtime check: a type fact that no run can violate. The compiler's `-Wswitch` already covers the driver's switch (S:8377-8401). (Reconciled 2026-12-18 at the review with `LINUX-WORKLIST.md`, which already listed SO-1 as not assertable; the P0 sheet counted it as assertable.) | RS-12 |
| SO-2 | **A refutation carries a strictly lower point.** `refuted xEsc hEsc → hEsc < h0`, where both are `h` **of `resto_base`** (row-restricted when `resto_rows` is set, S:7564-7571, 8279) evaluated by the probe (SO2C:737-742, 769). [R] | SO2C:737-742, 769; S:8279 | yes: **ASSERT @ S:8333**: `refuted → so.h_escape < so.h0 ∧ so.x_escape.size() == n` | RS-13 (escape restart point) |
| SO-3 | **A refutation's point is in the box (over ℝ).** *Re-pin to `af040ad00` (final pin; anchors re-read there in the fix round after the statement review), UNREVIEWED (bounds re-pin statements, 2026-12-18): every point the check evaluates is now `on_box` (SO:222; the composite difference SO:608, the probes SO:711, the undoubled escape SO:727, the doubling SO:736, the dense columns SO:878, the large tier's split difference SO:1486), so the escape point is in the box EXACTLY in IEEE. `box_differenced_hv` (SO:1424-1501; SOH:192-212) zeroes the coordinates passed as held; the large tier passes `held_all`, the strong-bound coordinates OR the held-weak ones (`held_bound`, SO:1054-1064; the union SO:1136-1144; the call SO:1156-1162), and the function throws `std::invalid_argument` unless its six arguments have one length (SO:1432-1438). At `d172481b1` the large tier passed the strong coordinates only and the sizes were not validated; `af040ad00` closed both.* `xEsc` is either `x + 4·t1·d` with `4·t1 ≤ t_box = box_room(d)` (SO2C:538-548, 698-701), or a point clamped to `[lo, up]` (SO2C:730). The bounds `lo, up` the checker reads are `resto_base`'s DECLARED box (`check.model = &resto_base`, S:8279), not the effective box `seam.lower()/upper()` (a declared bound beyond `common.infinite_bound` is not enforced, AES:28-30). The conclusion holds for the effective box too, because the declared box lies inside it (corrected 2026-12-18; REVIEWED 2026-12-18 as restated). [R over ℝ; I that `x` itself is in the box, which `box_room` needs to be non-negative; the FP rounding of `x + t·d` is a gap, FP-6] | SO2C:538-548, 698-741; S:8279-8280 | yes: **ASSERT @ S:8333**: `refuted ∧ lo ≤ x_r ≤ up → lo ≤ x_escape ≤ up` exactly, `x_r` the probe's base point (`check.x`, S:8280). A failure by ulps is FP-6 evidence. (In P3's ε-form the same site asserts `refuted ∧ x_r in the ε-box → x_escape in the ε-box`; LINUX-WORKLIST. The antecedent on `x_r` was added 2026-12-18.) | P3b (`SqpDriverDepth1`), in the ε-form `SO_3 B ε Esc` (stronger than this row: `x` only ε-close): `subChain_inBox`, `rs19_of_subRefines`, `box_reach_depth1`, `box_reach_depth1_head`; design §4 SO row ("to confirm [I]" is now [R] over ℝ) |
| SO-4 | **An evaluation failure is never a refutation.** *Restated 2026-12-18 at the review: the P0 text said every failed evaluation gives `limited kEvaluationFailed`, which overclaims.* Two cases. (a) A throw or a non-finite value in the base-point read, a Jacobian evaluation or a Hessian evaluation throws `EvalFailed`, caught as `limited kEvaluationFailed` (SO2C:204-215 Jacobian, SO2C:290-298, 841-842, 880-881, 1112-1118 Hessian, SO2C:1357-1358 base point, SO2C:1383-1384 the catch). (b) A probe value evaluation (`h_at`, SO2C:218-221) maps a throw or a non-finite `h` to `+inf` (`restoration_violation_l1`, SO2C:1412-1414); an infinite probe value fails every acceptance comparison (SO2C:707, 711-712, 732, 738), so it only drops the candidate (or ends the escape doubling at the last finite point) and the check goes on. In both cases the outcome is never `refuted` at a point whose evaluation failed. A decomposition failure gives `limited kNumerical` (LA-3). [R] | SO2H:121, 124, 180-183; SO2C:204-221, 290-298, 693-744, 841-842, 880-881, 1112-1118, 1357-1358, 1383-1384, 1400-1416 | yes: **UNIT** via `second_order_certificate_testing.h`: (a) an injected throw or non-finite value in the base-point or Jacobian evaluation yields `kLimited/kEvaluationFailed`; (b) an injected throw or non-finite value in a probe value evaluation never yields `kRefuted` with that point as `x_escape` (the candidate is dropped) | RS-12; LA-3 |
| SO-5 | **A limit in force at entry does no work.** If `poll() ≠ none` or `facLeft = some 0` at entry, the outcome is `limited kLimitInForce` with no callback or decomposition. [R] | SO2H:125-126, 180-183 | yes: **UNIT**: `factorizations_left = 0` returns `kLimited/kLimitInForce` and `res.factorizations == 0` | RS-12 (the loop cannot spin on an exhausted budget) |
| SO-6 | **Stopped maps to a phase status and ends the loop.** `stopped stop → rs.status := kInterrupted`, `stopped work → kWorkLimit`, `stopped time → kTimeLimit`, and the escape loop breaks (S:8413-8427). [R] | S:8413-8427 | yes: **TRACE @ S:8426**: the restoration message `verdict_s = "stopped"` plus `rs.status` | RS-9 (exit status set); ENV-2 |
| SO-7 | **Escape admission is driver-side.** An escape restart happens iff `refuted ∧ escapes_this_entry < max_restoration_escapes ∧ left > 0 ∧ xEsc evaluates finite with a finite Jacobian` (S:8332-8346, 8431-8443). Otherwise a refutation sets `second_order_refuted` and ends the loop. [R] | S:8332-8346, 8428-8443 | yes: **TRACE @ S:8435**: `escapes_this_entry` per entry, which the replay bounds by `max_restoration_escapes` | RS-13 |
| SO-8 | **Work is non-negative and folded.** `factorizations`, `full_evals`, `value_evals`, `hessian_evals` and `jacobian_evals` are added to the parent counters (S:8325-8331). [I: non-negativity] | S:8325-8331 | yes: **ASSERT @ S:8331**: each addend `>= 0` | LA-5 (work clock monotone) |
| SO-9 | **Throws only on a malformed call.** The probe throws `std::invalid_argument` only on a null model or mis-sized input (SO2H:184). The driver passes sized inputs (S:8278-8320), so in shipped runs this is the exception terminal only through a driver bug. [R for the documented throw; I that the driver never mis-sizes] | SO2H:184; S:8278-8320 | **NOT ASSERTABLE** as a postcondition: the absence of a throw over every reachable input. The exception leaf covers it. | exception leaf |

**Counts: 9 rows. 7 assertable, 2 not assertable.** (SO-1 reconciled to NOT ASSERTABLE 2026-12-18; it was 8 and 1.)

## NOT promised (condition 4)

- **The probe finds a lower point when one exists.** It is not complete: candidate and face
  budgets (SO2H:90-91), `kNotExhaustive`, `kUnconfirmed`, `kDifferencedNoProof`. No row says
  "not a local minimizer of h → refuted".
- **`passed` means a local minimizer of `h`.** It means "passed to the stated tolerance" (SO2H:54),
  and in differenced mode only for a cone of dimension 0.
- **`xEsc` lowers the parent's full-row `h`.** SO-2 is about `resto_base`'s `h`, which is the
  retained-row restriction when the equality basis reduces (S:7564-7571).
- **An escape leads to a resume**, or improves the next sub-solve's outcome.
- **`limited` is rare.** The model must allow `limited` at every call.

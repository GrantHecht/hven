# QP subproblems: statuses, inexact answers and how the SQP engine treats them

## What a QP subproblem is

Each major iteration of the SQP engine builds a quadratic program (QP) from the problem at the
current point: a quadratic model of the objective (the Lagrangian Hessian or its approximation),
the constraints linearized, the variable bounds, and the trust region. Its solution is the step
the iteration tries and, through the QP's multipliers, the next estimate of the problem's
multipliers. SQP uses the active-set kernel by default, including for the elastic rungs. Set
`sqp.active_set_kernel` to `false` in `SqpOptions::experimental` to use the active-set walk
with `qp_mode = kWalk`. With the key unset, a solve that sets another `qp_mode` gets that engine,
and one that sets an option only the walk has gets the walk, both as in 0.2.2
([which options](options-reference.md#sqp-engine-experimental-options-experimental)). The verdict on one QP solve is a `QpStatus`.

## The five `QpStatus` values

**`kOptimal`.** What it certifies depends on the QP engine that produced the answer:

- From the active-set walk, including the walk's face refinement of an SSN
  or IPQP answer, it is a checked first-order claim, except for an accepted `kInexact` answer
  (below). The answer passed the walk's optimality test, the terminal certificate: it is primal
  feasible, its multipliers have the right signs, it is stationary, complementarity holds, and, when
  the QP's Hessian is not known convex, the inertia reported by the factorization of the final
  working face agreed with the count a positive definite reduced Hessian gives. That agreement is
  evidence, not a proof (see [Second-order evidence](#second-order-evidence)). The other QP
  kernels can return `kOptimal` without it.
- From the active-set kernel it means that the kernel's own tests passed and so did the walk's
  terminal certificate, on the QP's data. The same kind of claim as the walk's.
- On an answer taken from the semismooth-Newton engine (`qp_mode` `kSsn`, or the SSN warm grade
  under `kIpqp`) without that face refinement, it means the engine ended `kOptimal` on its own
  exit test. No terminal certificate is run on it.
- On an elastic rung solved by the interior-point engine (`elastic_rung_engine` `kTier`), it means
  the SQP engine's usable-step test accepted the engine's exit. That test admits an exit whose
  IPQP certificate was downgraded, and an iteration-budget exit whose final inertia read was
  refused, with a downgraded certificate and residuals that meet the target. No terminal
  certificate is run on it.

An accepted `kInexact` answer is also reported as `kOptimal` (below). The SQP engine uses a
`kOptimal` answer to its main subproblem as its step.

**`kIterationLimit`.** What it means depends on the QP engine that produced the answer:

- From the active-set walk, the walk stopped without an answer: its iteration cap was reached, a
  stop was requested, its cycle-event budget was spent (it ends at its best point), or, with
  `qp.independent_working_set` on (the default), its stagnation reading ended an idle run, either
  with its drops spent or with nothing left to drop.
- On an elastic rung solved by the interior-point engine (`elastic_rung_engine` `kTier`), it is
  stamped on ANY exit the SQP engine's usable-step test refuses, including numerical, stall,
  indefinite and infeasibility-suspect escapes. There it does not mean the budget was spent.

The SQP engine treats a main subproblem's `kIterationLimit` as a failed subproblem (see below). A
main subproblem of the active-set kernel does not report it; a subproblem it gives no answer to is
`kNumericalError`.

**`kInfeasible`.** The QP solver found the subproblem's constraints inconsistent within the bounds
and the trust region. The SQP engine then relaxes the constraints (its elastic mode) and, failing
that, enters feasibility restoration. On the active-set walk and the active-set kernel, every
`kInfeasible` is proved: either a variable's bounds cross by more
than `feasibility_tol`, or a Farkas certificate's value has been verified in exact (integer) arithmetic against the
infeasibility margin, so the verdict is a proof about the data as given. Lean proves (statement reviewed) that when
the exact recheck accepts a certificate with a non-negative threshold, the QP it was given has no
real solution of its equality, inequality and box constraints; the recheck refuses a threshold
that is not non-negative. The tolerance-relaxed form is not proved (proofs/lean,
QpKernelProofs). This does not hold for
the semismooth-Newton kernel (`kSsn`): its `kInfeasible` is not put through the exact reading, and
its infeasible-suspect escape reports `kInfeasible` as a diagnosis from behaviour, never a
certificate. Under a caller-enabled flush-to-zero / denormals-are-zero mode the engines'
floating-point arithmetic treats subnormal data as zero; the exact reading decodes the stored bits,
so a walk `kInfeasible` remains sound.

**`kNumericalError`.** No usable answer: the multipliers are cleared. The SQP engine treats it as a
failed subproblem: it retries the QP, then tries the elastic mode, then restoration.

**`kInexact`.** The QP solver stopped at its own answer (finite, inside the bounds, with
multipliers), but the answer fails the QP's optimality test (for the walk, after its bounded
repairs). `QpInexactReason` says which condition failed first. Only the active-set walk,
its face refinement and the active-set kernel return `kInexact`; the other QP
kernels report a failure instead. Inside the SQP engine a `kInexact` answer never stays
`kInexact`: it is decided at once by the rule below, and reported as `kOptimal` (accepted) or
`kNumericalError` (refused).

## `kInexact` and its five reasons

The QP's optimality test reads its conditions in this order; the reason is the first one the
answer fails.

| `QpInexactReason` | spelling | what it means for the step |
|---|---|---|
| `kRowFeasibility` | `row_feasibility` | A constraint row is violated past the QP's feasibility tolerance, but by less than the solver's structural margin. The step is nearly feasible for the linearized constraints; it is usable when the violation is small against the SQP's own feasibility tolerance. |
| `kMultiplierSign` | `multiplier_sign` | A multiplier has the wrong sign past the QP's tolerance: the set of constraints the answer holds active is not the optimal one. The multipliers are not a usable estimate, and the SQP engine refuses such an answer, except on an elastic rung of the active-set kernel (below). |
| `kStationarity` | `stationarity` | The QP's stationarity residual exceeds its tolerance: the step is feasible and correctly signed but not quite optimal for the subproblem. Usable when the residual is small against the SQP's own optimality tolerance. |
| `kComplementarity` | `complementarity` | The complementarity gap exceeds its tolerance: a multiplier prices a constraint the answer does not sit on. Usable when the gap is small. |
| `kSecondOrderUnverified` | `second_order_unverified` | Every first-order condition holds, but the QP's Hessian is not known convex and the inertia read at the answer was not a clean agreement (perturbed pivots, unavailable evidence, or a count that does not sum), so nothing is known about its second order. Usable when the curvature along the step is not negative (one exception: condition 3 below). |

## When the SQP engine accepts an inexact answer as optimal

An inexact answer is **accepted**, and from then on is reported with status `kOptimal` and used as
an ordinary step (its multipliers adopted; the second-order correction and trust-radius growth
allowed), only when all four conditions hold, checked in this order:

1. **Multiplier signs.** The QP's own sign condition did not fail at all (whichever condition it
   reported first). The wrong-sign reading is at most 10 × `qp.optimality_tol`. And the answer's
   wrong-signed multipliers, measured in the problem's own units (for each inequality row
   |λ⁻| × max(1, the largest absolute entry of the row gradient), for each active bound the
   wrong-signed bound multiplier), are at most `common.optimality_tol`. Otherwise the answer is
   refused with disposition `refused_multiplier_sign`.
2. **Residuals.** Every first-order reading is within its bound, whichever one the QP reported
   first:
   - row and bound violation ≤ max(10 × `qp.feasibility_tol`, 0.1 × `common.feasibility_tol`);
   - stationarity ≤ max(10 × `qp.optimality_tol`, 0.1 × `common.optimality_tol`);
   - complementarity ≤ max(100 × `qp.feasibility_tol`, 0.1 × `common.optimality_tol`).

   Otherwise: `refused_residual`. These readings are relative: a row is divided by
   max(1, |b|, ‖a‖₁‖x‖∞), stationarity and the wrong-sign reading of condition 1 by
   s = max(1, ‖g‖∞, ‖Hx‖∞), complementarity by max(1, |objective|), all of the subproblem.
3. **Curvature.** When the subproblem's Hessian is not known convex and the walk's inertia read
   at the answer was not a clean agreement, the curvature along the answer (dᵀHd for the step d)
   is not negative. Otherwise: `refused_curvature`. This rule does not read the second-order
   label, and it is scheduled for replacement. It is not asked of the
   active-set kernel's main subproblem, second-order correction or check at an optimal end: the
   answer is then a step to try, with its multipliers, and says nothing about the second order by
   itself.
4. A reading that is not a number fails its condition.

At the defaults (`qp` tolerances 1e-9, SQP tolerances 1e-6) the residual bounds are 1e-7 for rows,
stationarity and complementarity, a decade under the SQP's own tolerances. Where the scales are
near 1, an accepted answer is invisible to the SQP's convergence tests. Where they are large its
defect can be larger by the same factor; the SQP's tests are made again at the new point, in
absolute terms, so they see it.

A **refused** answer is reported with status `kNumericalError` and its multipliers are discarded.
It is then handled as any failed subproblem: the retry, the elastic mode, then restoration. A
refused face refinement leaves the answer it was refining in place.

In the elastic ladder an answer of the active-set kernel that these limits refuse is also used, and
counted as accepted (one with a wrong sign is not counted), if by an estimate its step lowers the
subproblem's objective. The estimate prices the rows that the step closes with the answer's own
multipliers. Such a step is handed on only if it meets the linearized rows or lowers their
violation.

The active-set kernel applies the same limits to its own inexact answer before the driver sees it.
An answer refused there is a failed one of the kernel and moves none of the
`qp_inexact_refused_*` counters, in the main subproblem, an elastic rung and a second-order
correction alike.

The rule is applied at every place the SQP engine solves a subproblem: the main subproblem and its
retry, the interior-point QP's fallback, the second-order correction, each elastic rung, the face
refinement, and all of these inside restoration.

The decision is a `QpInexactDisposition`:

| `QpInexactDisposition` | spelling | effective `qp_status` |
|---|---|---|
| `kAccepted` | `accepted` | `kOptimal` |
| `kRefusedMultiplierSign` | `refused_multiplier_sign` | `kNumericalError` |
| `kRefusedResidual` | `refused_residual` | `kNumericalError` |
| `kRefusedCurvature` | `refused_curvature` | `kNumericalError` |

## Where you see it

- **The iteration callback and the trace.** `SqpIterationInfo::qp_inexact_reason` and
  `qp_inexact_disposition`, and the trace keys `iter.sqp.qp_inexact_reason` and
  `iter.sqp.qp_inexact_disposition` (a string, or `null`). They sit on the record AFTER the one
  whose point the QP was solved at -- the record of the point that attempt ended at, the
  convention of every step member (`docs/trace-schema-v1.md`, identity 5); the QP that ends a
  solve is on the solve's terminal record, at the same point. Both are present exactly when the QP answer the record reports was
  `kInexact`, and they describe the same answer as the record's `qp_status`, which is the effective status: `accepted` goes with `kOptimal`, every refusal with
  `kNumericalError`, and a `multiplier_sign` reason always goes with `refused_multiplier_sign`.
  On the interior-point QP's fallback route (the interior-point kernel's main subproblem failed
  and the elastic ladder answered it), the row's `qp_status` is the interior-point kernel's own
  status, which is never `kInexact`, so both fields are absent there. An inexact answer of one
  of the ladder's rungs is still decided by the rule above and counted in the diagnostics
  counters below.
- **The ledger.** `SolveRecord::inexact_reason`, on each QP-engine solve record: present exactly
  when the record's `status` is `kInexact`. The ledger records the QP engine's own status, before
  any SQP decision.
- **The diagnostics counters** of an SQP result. Accepted answers are counted once by reason
  (`qp_inexact_accepted_row_feasibility`, `_stationarity`, `_complementarity`,
  `_second_order_unverified`; there is no `multiplier_sign` acceptance, because the rule refuses a
  wrong sign) and once by site (`qp_inexact_accepted_main`, `_soc`, `_elastic`, `_face`), so the
  two groups sum to the same total. Refusals are counted by disposition
  (`qp_inexact_refused_multiplier_sign`, `_residual`, `_curvature`).

## Second-order evidence

Every QP answer carries a label of the second-order evidence behind it, `QpSecondOrder`
(`<hven/core/qp_second_order.h>`), and the label's provenance, `QpSecondOrderDiagnostics`. The
report is **reporting only**: no acceptance, routing, fallback, status or numerical decision of
any engine reads it, so it changes nothing the solvers do.

**Exactly one label is reported: the first that applies, in the order `certified` > `convex` >
`indicated` > `unverified`.** The four are evidence classes, not disjoint statements: a point on a
convex QP may also carry an agreeing factorization read, and it is reported `convex`. Only
`certified` would be a claim about the returned point; `convex` classifies the Hessian and
`indicated` a factorization read. Either can appear on an answer whose raw status was `kInexact`,
so neither implies first-order optimality: read the label together with the status.

| `QpSecondOrder` | spelling | what it means |
| --- | --- | --- |
| `kCertified` | `certified` | A proof, checked in outward-rounded or exact arithmetic, that the returned point is a local minimizer of the QP as perturbed by the reported tolerances. **No QP engine returns it.** The value exists so that a later release can produce it without breaking exhaustive switches. |
| `kConvex` | `convex` | The QP's Hessian was established positive semidefinite on ℝⁿ by the stated `QpConvexityBasis`. There is one basis, `kStructural`: every stored entry of `H` is finite, exactly `0.0` off the diagonal and `>= 0` on it (exact comparisons, no tolerance, no factorization). A first-order point of such a QP is a global minimizer. A caller's or the SQP engine's assertion of convexity is not a basis (below). |
| `kIndicated` | `indicated` | The inertia read from the factorization of one matrix (`QpIndication`) agreed with the count a positive definite reduced Hessian gives. Floating-point evidence about a *regularized* matrix: not a proof, and with weakly active constraints not even the right condition (below). On a working face with no free variable and no row the agreement is vacuous: nothing is factorized there. |
| `kUnverified` | `unverified` | None of the above. The default. |

A Lean model of the labeller (precedence kCertified > kConvex > kIndicated > kUnverified)
proves that `kConvex` with basis `kStructural` — every stored off-diagonal Hessian entry exactly
zero and every diagonal entry nonnegative, for finite entries — implies the Hessian is positive
semidefinite on ℝⁿ, so every exact first-order (KKT) point of that QP is a global minimizer;
`kConvex` does not by itself assert that the returned point is first-order optimal. `kIndicated`
carries no mathematical guarantee: Lean exhibits first-order points labelled `kIndicated` that are
not local minimizers, even when the inertia read is idealized as exact. In the model, the caller's
convexity declaration never changes the label. No code path produces `kCertified`.
(proofs/lean, QpKernelProofs).

**Who produces which label.** `convex` whenever `H` passes the structural test; otherwise:

- **Active-set walk.** `indicated` when the inertia read that decided the final working face was
  a clean agreement (`matrix` `working_face_kkt`, `diagonal` `scalar_shifts`, the two shifts that
  matrix carried — the dual shift reads `0` when a re-read without the dual shift decided);
  `unverified` otherwise. The walk's main exit keeps no inertia counts, so `inertia` is absent;
  `weak_working_members` is present; a count of 0 is no assurance (below). A `kInexact` answer
  with reason `second_order_unverified` is always `unverified`.
- **Face refinement** (the walk's refinement of an SSN or IPQP answer). `indicated` on
  `refined_face_kkt`, with the counts and the effective shifts; a refinement that fails carries
  the default report and is not the answer.
- **Semismooth-Newton engine.** Without its certification pass (bare): `unverified`, no inertia
  read. With it: `indicated` on `ssn_generalized_jacobian` when the read agreed; a read that
  neither agreed nor contradicted issues `kOptimal` labelled `unverified`. A deferred
  certification is unread until it is finished; a finish that fails leaves no answer.
- **Interior-point QP engine.** `indicated` on `ipqp_proximal_kkt` (with the barrier parameter and
  the kept-tight bound sides) when the final read was clean; an answer whose certificate was
  downgraded carries the basis alone, so `unverified` on a nonconvex QP.
- **Active-set kernel** (the default). `unverified`; no inertia read is made. With
  `sqp.certify_second_order`, a proof found at the check of an optimal end only removes the remark
  that nothing is proved; this label does not change.

`QpInertiaCounts::perturbed_pivots` is absent where the backend reports no perturbed-pivot count
(Apple Accelerate): absent means unknown, never zero.

On the walk's bordered (Schur-complement) path and in the interior-point engine, `matrix` and
`diagonal` describe the matrix that was read up to inertia, not entry for entry: the bordered
path's factorization can omit rows it removed as dependent, and the interior-point diagonal is
modified on the critical cone.

### What `indicated` does not mean

1. It is a statement about a regularized matrix in floating point, not about the QP.
2. When `weak_working_members > 0`, a positive definite reduced Hessian on the working face does
   not imply a local minimizer. A count of 0 is no assurance that it does: the count goes by the
   computed multipliers, and rounding can put one that is exactly zero above its limit
   ([known-limitations.md](known-limitations.md), "The walk releases weak members one at a time").
   Two examples of weak members on the box `[0, 1]²`, both at the origin with `g = 0`, so
   `Hx + g = 0` there and both bound multipliers are zero:
   - **L1**, `q(x) = −x₁x₂`. Releasing either bound alone moves along an axis, where `q ≡ 0`; but
     `q(t, t) = −t² < 0`.
   - **L2**, `H = [[1, −2], [−2, 1]]`, `q(x) = ½(x₁² − 4x₁x₂ + x₂²)`. Releasing either bound alone
     gives `q(t, 0) = q(0, t) = t²/2 > 0`; but `q(t, t) = −t² < 0`.

   Lean proves (statement reviewed) that at these two points the KKT conditions hold with both
   multipliers zero, that releasing either bound alone exposes no negative curvature (in the
   second example each single release shows strictly positive curvature), and that neither point
   is a local minimizer. The two Lean fixtures show that testing weak constraints one at a
   time—even with zero or strictly positive curvature on every single-release face—cannot certify
   the simultaneous-release face or local minimality. They may be cited as the mathematical
   limitation of the shipped one-at-a-time probe, but not as proof that the executable engine
   returns a false status. What the walk returns on them is recorded, per platform, in
   [known-limitations.md](known-limitations.md) ("The walk releases weak members one at a time") and pinned by
   `tests/qp/test_qp_second_order_limits.cpp`.
3. For the semismooth-Newton and interior-point engines the matrix read is not the KKT matrix of
   any working face (`ssn_generalized_jacobian`, `ipqp_proximal_kkt`). These engines give no
   count of weakly active constraints: `weak_working_members` is absent on their answers, which
   says nothing about whether there are any. Where the walk's face refinement has replaced such an
   answer, the count is the refinement's; it releases no weak member, and 0 is no assurance there
   either.
4. With `formulation` `quasi_newton_mixed_lift` the matrix is the quasi-Newton Hessian (quasi-Newton
   mode), not the QP the SQP engine posed: the active-set kernel is given the scalar matrix S and
   the two factors, the other engines the lifted problem.

### Declared convexity

`qp.hessian_known_convex` (a caller's assertion that `H` is positive semidefinite up to the
rounding of its entries, never verified; the SQP engine sets it in quasi-Newton mode on its QP
engines, the active-set kernel included) is **never credited**: an answer whose only convexity
ground is the assertion reads `indicated` or `unverified`, with `hessian_declared_convex` true. A
`kOptimal` answer labelled `unverified` is therefore possible.

### Where you see it

- **The iteration callback, the history and the trace.** `SqpIterationInfo::qp_second_order`
  (STABLE; trace key `iter.sqp.qp_second_order`, a string or `null`) and
  `SqpIterationDiagnostics::qp_second_order_diagnostics` (DIAGNOSTIC; trace key
  `iter.diagnostics.sqp.qp_second_order_diagnostics`, an object or `null`). Like every attempt
  member they sit on the record AFTER the one whose point the QP was solved at, or on the
  terminal record when that attempt ends the solve; an attempt no record follows is never
  exposed. Both are present exactly when the record's QP answer is `kOptimal` or its raw status
  was `kInexact` (a refused inexact answer keeps its report). `formulation` reads
  `quasi_newton_mixed_lift` when the attempt's QP carried the quasi-Newton Hessian: the lifted
  problem on the other engines, S and the two factors on the active-set kernel.
- **The ledger.** `SolveRecord::second_order` (STABLE) and `SolveRecord::second_order_diagnostics`
  (DIAGNOSTIC), present exactly when the record's raw `status` is `kOptimal` or `kInexact`. A
  ledger record describes the QP handed to the engine; in quasi-Newton mode that is the lifted QP,
  and its `formulation` still reads `as_posed` (the engine cannot know it was handed a lift). The
  active-set kernel writes no ledger record.
- **The diagnostics counters** of an SQP result: `qp_second_order_certified`, `_convex`,
  `_indicated`, `_unverified` (DIAGNOSTIC) count the public iteration records carrying each
  label, counted when the record is pushed, a restoration phase's records folded in.

## What to do about frequent inexact answers

Occasional accepted inexact answers are normal and cost nothing. Frequent refusals mean the SQP
engine is spending its retry, elastic and restoration machinery on subproblems the QP solver could
not finish cleanly. Two levers:

- **The QP tolerances** (`qp.feasibility_tol`, `qp.optimality_tol`). The acceptance bounds are
  the larger of a multiple of these and a tenth of the SQP's own tolerances, so loosening the QP
  tolerances toward a tenth of the SQP's admits more answers as accepted; tightening them makes the
  QP solver work harder before it stops.
- **The QP kernel** (`qp_mode`). Of these, only `kWalk` returns `kInexact` (the active-set walk,
  or the active-set kernel in its place). Another one reports a failure where the walk would
  report an inexact answer, so switching kernels changes the route rather than removing the
  difficulty; the walk still solves the elastic rungs by default and the interior-point kernel's
  fallback in the other modes.

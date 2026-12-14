# QP subproblems: statuses, inexact answers and how the SQP engine treats them

## What a QP subproblem is

Each major iteration of the SQP engine builds a quadratic program (QP) from the problem at the
current point: a quadratic model of the objective (the Lagrangian Hessian or its approximation),
the constraints linearized, the variable bounds, and the trust region. Its solution is the step
the iteration tries and, through the QP's multipliers, the next estimate of the problem's
multipliers. The QP is solved by the kernel `qp_mode` selects (the active-set walk by default).
The verdict on one QP solve is a `QpStatus`.

## The five `QpStatus` values

**`kOptimal`.** What it certifies depends on the QP engine that produced the answer:

- From the active-set walk (the default `qp_mode`), including the walk's face refinement of an SSN
  or IPQP answer, it is a certified claim, except for an accepted `kInexact` answer (below). The
  answer passed the walk's optimality test, the terminal certificate: it is primal feasible, its
  multipliers have the right signs, it is stationary, complementarity holds, and when the QP's
  Hessian is not known convex the certificate also reads its second-order check (what that check
  establishes: [the QP second-order status](#the-qp-second-order-status-placeholder)).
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

The SQP engine treats a main subproblem's `kIterationLimit` as a failed subproblem (see below).

**`kInfeasible`.** The QP solver found the subproblem's constraints inconsistent within the bounds
and the trust region. The SQP engine then relaxes the constraints (its elastic mode) and, failing
that, enters feasibility restoration. On the active-set walk (`qp_mode = kWalk`, the default) every
`kInfeasible` is proved: either a variable's bounds cross by more than `feasibility_tol`, or a
Farkas certificate's value has been verified in exact (integer) arithmetic against the
infeasibility margin, so the verdict is a proof about the data as given. This does not hold for
the semismooth-Newton kernel (`kSsn`): its `kInfeasible` is not put through the exact reading, and
its infeasible-suspect escape reports `kInfeasible` as a diagnosis from behaviour, never a
certificate. Under a caller-enabled flush-to-zero / denormals-are-zero mode the engines'
floating-point arithmetic treats subnormal data as zero; the exact reading decodes the stored bits,
so a walk `kInfeasible` remains sound.

**`kNumericalError`.** No usable answer: the multipliers are cleared. The SQP engine treats it as a
failed subproblem: it retries the QP, then tries the elastic mode, then restoration.

**`kInexact`.** The QP solver stopped at its own answer (finite, inside the bounds, with
multipliers), but the answer fails the QP's optimality test after the solver's bounded repairs.
`QpInexactReason` says which condition failed first. Only the active-set walk (the default
`qp_mode`) and its face refinement return `kInexact`; the other QP kernels report a failure
instead. Inside the SQP engine a `kInexact` answer never stays `kInexact`: it is decided at once
by the rule below, and reported as `kOptimal` (accepted) or `kNumericalError` (refused).

## `kInexact` and its five reasons

The QP's optimality test reads its conditions in this order; the reason is the first one the
answer fails.

| `QpInexactReason` | spelling | what it means for the step |
|---|---|---|
| `kRowFeasibility` | `row_feasibility` | A constraint row is violated past the QP's feasibility tolerance, but by less than the solver's structural margin. The step is nearly feasible for the linearized constraints; it is usable when the violation is small against the SQP's own feasibility tolerance. |
| `kMultiplierSign` | `multiplier_sign` | A multiplier has the wrong sign past the QP's tolerance: the set of constraints the answer holds active is not the optimal one. The multipliers are not a usable estimate, and the SQP engine always refuses such an answer. |
| `kStationarity` | `stationarity` | The QP's stationarity residual exceeds its tolerance: the step is feasible and correctly signed but not quite optimal for the subproblem. Usable when the residual is small against the SQP's own optimality tolerance. |
| `kComplementarity` | `complementarity` | The complementarity gap exceeds its tolerance: a multiplier prices a constraint the answer does not sit on. Usable when the gap is small. |
| `kSecondOrderUnverified` | `second_order_unverified` | Every first-order condition holds, but the QP's Hessian is not known convex and no trusted inertia verdict exists at the answer, so it may be a saddle point of the subproblem. Usable when the curvature along the step is not negative. |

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

   Otherwise: `refused_residual`.
3. **Curvature.** When the subproblem's Hessian is not known convex and no trusted inertia verdict
   exists, the curvature along the answer (dᵀHd for the step d) is not negative. Otherwise:
   `refused_curvature`.
4. A reading that is not a number fails its condition.

At the defaults (`qp` tolerances 1e-9, SQP tolerances 1e-6) the residual bounds are 1e-7 for rows,
stationarity and complementarity, a decade under the SQP's own tolerances, so an accepted answer
is invisible to the SQP's convergence tests.

A **refused** answer is reported with status `kNumericalError` and its multipliers are discarded.
It is then handled as any failed subproblem: the retry, the elastic mode, then restoration. A
refused face refinement leaves the answer it was refining in place.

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

## The QP second-order status (placeholder)

<!-- PLACEHOLDER (docs-v020): this section is reserved for the public four-way QP second-order
     status `QpSecondOrder { kCertified, kConvex, kIndicated, kUnverified }` (label STABLE;
     provenance DIAGNOSTIC), which replaces the internal yes/no "trusted inertia" reading in
     user-visible text. Its implementing commit writes this section. Until then nothing on this page
     states what a second-order reading proves about the answer. -->

*Reserved for the QP second-order status, which arrives with its implementation.*

## What to do about frequent inexact answers

Occasional accepted inexact answers are normal and cost nothing. Frequent refusals mean the SQP
engine is spending its retry, elastic and restoration machinery on subproblems the QP solver could
not finish cleanly. Two levers:

- **The QP tolerances** (`qp.feasibility_tol`, `qp.optimality_tol`). The acceptance bounds are
  the larger of a multiple of these and a tenth of the SQP's own tolerances, so loosening the QP
  tolerances toward a tenth of the SQP's admits more answers as accepted; tightening them makes the
  QP solver work harder before it stops.
- **The QP kernel** (`qp_mode`). Only the active-set walk returns `kInexact`. Another kernel
  reports a failure where the walk would report an inexact answer, so switching kernels changes the
  route rather than removing the difficulty; the walk still solves the elastic rungs by default and
  the interior-point kernel's fallback in the other modes.

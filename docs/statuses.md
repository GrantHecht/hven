# Statuses and stop reasons

Every solve returns a `SolveStatus` (`result.status`) and a `StopReason` (`result.stop_reason`),
both from `include/hven/core/solver_status.h`, whose comments are the authority. Inside the SQP
engine, each QP subproblem has its own verdict, a `QpStatus`, and what it certifies depends on
which QP engine produced it. Each enum value is spelled in the trace and the console by
`to_string` (lower snake case: `kIterationLimit` is `iteration_limit`). Compare enumerators or
spellings, never integers: the numbers of retired values are not reused.

## `SolveStatus`: the verdict on a solve

| Status | Interior-point | SQP | Meaning |
| --- | --- | --- | --- |
| `kOptimal` | yes | yes | The engine's convergence test passed at the returned point. Both engines measure the variable bounds as you declared them, not as `bound_relax_factor` moved them; with the experimental `ipm.relax_inequality_rows` on, the interior-point engine also measures the inequality rows as you declared them. On the interior-point engine, where the last phase that ran was a solve phase (`IpmPhase::kSolve`) in its solution mode (`advanced.solve_phase_mode = kSolveEquations`, the default; with `kOptimize` that phase tests optimality too), that test asks for feasibility and not for optimality, and for no distance from the variable bounds: the message says so, and `stationarity` and `convergence.stationarity` are NaN. That includes a `kSolve` phase after a `kOptimize` that ended `kAcceptable`. |
| `kAcceptable` | yes | yes | The point passes the engine's looser acceptable tier: the `termination.acceptable_*_tol` tolerances (default 1e-4 each, 100 times the default convergence tolerances; each tolerance in effect is the larger of the acceptable one and its convergence tolerance), met in your units when the solve is scaled, and in the scaled problem's units too, the SQP's feasibility excepted (below). The interior-point engine reports it after `termination.acceptable_iterations` (default 15) consecutive iterates inside those tolerances (the message gives the count), or when the iteration cannot continue from an iterate inside them (the message says what stopped it). On the SQP this happens only when a failure exit (a subproblem or restoration exit that would otherwise be `kNumericalError` or `kStalled`) lands on such a point. On a scaled SQP solve the returned multipliers are tested in your units, and feasibility (variable bounds included) is read in your units alone. There it is not given at a point returned with the multipliers of a restoration's own problem, so after a restoration that ended without a claim it is possible only at the point the solve stood at before that restoration, or at the recorded best iterate. The inequality multipliers' signs are held to `termination.acceptable_stationarity_tol`; on a scaled SQP solve the stationarity is read componentwise in your units, as the convergence test's caller-unit guard reads it; on an unscaled SQP solve the stationarity of the returned `x`, multipliers and `z` must be within the tolerance too, and so must, for each variable within `common.feasibility_tol` of the side its multiplier in `z` pays for, that multiplier times the distance to that side (`termination.acceptable_complementarity_tol`). The stop reason is then `kNone` and the message names the exit. Two further SQP cases, also with stop reason `kNone`: a converged point whose stationarity or complementarity exceeds `optimality_tol` at the returned multipliers, after negative inequality multipliers were set to zero, and is within the acceptable tolerances there; and, on a scaled solve, a converged point whose returned measures miss the convergence tolerances in your units and are within the acceptable ones. |
| `kIterationLimit` | yes | yes | The iteration cap was reached (`common.max_iterations`; per phase on the interior-point engine). `returned_best_iterate` says whether the best iterate was returned instead of the last (`common.return_best`). |
| `kInfeasible` | uncertified only | certified or not | See [below](#kinfeasible-certified-or-not). |
| `kStalled` | yes | yes | The iteration stopped making progress. On the interior-point engine the stop reason is then `kStageStalled`, also where restoration converged at a point that looks locally infeasible but could not be confirmed as such ([below](#kinfeasible-certified-or-not); the message says so), or `kNone` where restoration would have ended the solve `kInfeasible` although the solve had evaluated feasible points ([below](#kinfeasible-certified-or-not); the message says so). On the SQP it happens only with stop reason `kSubproblemIterationLimit`, `kTrustRegionFloor`, `kRestorationStalled` or `kCallerStationarityStalled`, or, with stop reason `kNone`, when the same QP subproblem came up again with no step judged since (below), where restoration would have ended the solve `kInfeasible` although the solve had evaluated feasible points ([below](#kinfeasible-certified-or-not); the message says so), or at a converged point whose stationarity or complementarity at the returned multipliers (negative inequality multipliers are set to zero in the result) exceeds `optimality_tol` and is outside the acceptable tier; the message says which one. The same, on a scaled solve, at a point whose returned measures do not pass in your units ([below](#what-a-status-does-and-does-not-guarantee)). |
| `kDiverging` | yes | never | Interior-point only: a residual or the search direction became non-finite; a component of the primal iterate exceeded 1e20 (experimental key `ipm.primal_divergence_test`, on by default); or a residual stayed past its `termination.divergence_*_tol` threshold for a window of iterations. With that key on, the stationarity and complementarity thresholds act only when set below their defaults. |
| `kNumericalError` | yes | yes | No usable answer. The stop reason says which exit; on the interior-point engine it is `kNone` where a factorization failed, and the message says so. |
| `kInterrupted` | yes | yes | The callback returned `CallbackAction::kStop` or `kStopReturnBest`, the stop token was triggered, or an exception escaped (then read `solver.last_result()`). |
| `kWorkLimit` | yes | yes | A deterministic work ceiling was reached: `common.max_factorizations`, or on the SQP `SolveBudget::max_minor_iterations`. |
| `kTimeLimit` | yes | yes | `common.time_limit_seconds` was reached. This is wall-clock, so it is not reproducible. |

Limits and stops are read at iteration boundaries. On the SQP engine a stop token, and with
the active-set kernel (the default) the time limit too, is also read inside a subproblem (not by the walk's
second-order correction or its retry after an iteration cap), and both are read inside the second-order check of a restoration. The point returned is the iterate the solve was on,
except with `common.return_best` and where a restoration was running
([below](#the-point-that-a-failed-restoration-returns)).

### SQP: the same QP subproblem again

A step within the no-motion tolerance is taken without being judged by the globalization. From the
last judged step on, the SQP (`qp_mode` `kWalk`) remembers every QP subproblem it leaves without a
judged step: the point, the multipliers, the trust radius, the regularizations and tolerances of the
QP, the warm start, the quasi-Newton matrix and, where equality rows are set aside as dependent,
which rows and the coefficients that read them from the others. Where the next one equals one of
them bit for bit, the multipliers are estimated again (below). If that does not end the solve, the
subproblem is solved once more, with nothing that a QP engine keeps from earlier subproblems
(factorizations, and the side of each constraint that one of them remembers beyond the warm start):
near a solution the answer can turn on them. That happens once until a step is judged again; at the
next subproblem that repeats, the solve ends `kStalled` with stop reason `kNone`. The message says
so and names what fails of the convergence test: the variable with the largest stationarity
residual, the size of the terms summed there and what double precision resolves of them (with a note
to rescale the objective or raise `optimality_tol` where that is no less than the residual), or else
the row or variable with the largest violation. That number is only reported; no test reads it. The
convergence test comes first, so a point that passes it is `kOptimal`. A retry after a failed
subproblem is not ended this way. A restoration phase applies the same rule to its own subproblems;
where it ends this way and no resume applies, the solve ends `kStalled`, and the message does not
name what fails: the numbers would be those of the restoration's own problem.

Where x stands (an unjudged step left it unchanged, or a subproblem came up again as above) and only
the stationarity fails, the multipliers are first estimated once more by least squares: those of
the equality rows and of the inequality rows that have one. They are adopted, and the solve ends
`kOptimal`, only if the whole convergence test, the bounds' complementarity included, passes at them;
otherwise the solve keeps its own. The factorization is counted, and none is made at
`common.max_factorizations`.

Every verdict, `kOptimal`, `kInfeasible` and a certified `kInfeasible` alike, speaks of your functions
as they are evaluated. Where cancellation dominates the computed value of a constraint, the constraint
can be reported violated at a point that satisfies it in exact arithmetic. A square written out, such
as `x^2 - 2*a*x + a^2` with a large `a`, is of this kind near `x = a`; `(x - a)^2` is not. With exact
second derivatives the SQP engine allows for this rounding before it reports `kInfeasible`; where too
little violation is left beyond it, the solve ends `kNumericalError` with `kRestorationNoClaim`, or
`kAcceptable` under the conditions of [its row](#solvestatus-the-verdict-on-a-solve), and the message
says that rounding is the reason. The allowance is derived for this case: every constraint with a nonzero multiplier, times
the sign of the multiplier, is convex and at most quadratic. For others it is an estimate. With a
quasi-Newton Hessian there is none. Where the exact second derivatives that the allowance needs cannot
be evaluated or are not finite, no verdict of infeasibility is given: the solve ends
`kNumericalError` with `kEvaluationFailure`.

### SQP: the reset of the quasi-Newton matrix

With `hessian_mode` `kLbfgsDamped`, each accepted step offers one update to the quasi-Newton matrix
(with `advanced.lbfgs_update_on_reject`, each rejected trial with finite values too). An update is
refused where the step is too short to measure, the values are not finite, or the curvature or
conditioning test fails. After 5 refused updates in a row the matrix is reset. Where it carries at
most `advanced.max_lbfgs_full_memory_dimension` variables (400 by default) and has taken an update
since the last reset, this reset keeps its diagonal (each entry at least `1e-8`, and at most `1e8`
times the start value), and the next update does not rescale the matrix. Otherwise it is set back to
its start value, a multiple of the identity. A diagonal is kept at most once until a full reset:
where the last reset kept it, this one sets the matrix back too. The start value is the largest
absolute entry of the first gradient of the Lagrangian over the first trust radius, and at least 1;
with an infinite radius it is 1. The upper limits of an update, on the scale of the matrix and in the
conditioning test, are `1e8` times it.

### `kInfeasible`: certified or not

`kInfeasible` means that the solve stopped at a point that still violates the constraints. It does
not prove that the problem has no feasible point: a solve from another start point may find one. On
a nonconvex problem it is a local statement about the returned point and its neighborhood. Even there
it can miss a way out: where a variable at its bound multiplies the only variable that would help, the
constraints do not change to first order in the helpful variable, and the first- and second-order
tests at the point see nothing, although a point that satisfies the constraints may be near.

The message then begins with "locally infeasible", the usual term in nonlinear programming: with the
multipliers that the solve found, the point is stationary for the constraint violation, within the
tolerances given in the list at the end of this section. That is not a proof that no feasible point
exists, near the returned point or elsewhere, and it does not say that the violation has a local
minimum there. Where the SQP engine's second-order check could not decide that either, the message
begins with "locally infeasible to first order only", also at a certified end. What each engine
tests is in the same list.

Neither engine reports `kInfeasible` once the solve has evaluated your constraints at a point where
every constraint and bound holds to within `feasibility_tol` in your units, whether or not it went
to that point. Where restoration would then end the solve `kInfeasible`, the solve ends
`kStalled` with stop reason `kNone`, the message says that feasible points were evaluated, and
`infeasibility_certified` is false. The point returned follows the rules of every failed restoration
([below](#the-point-that-a-failed-restoration-returns)). It need not be one of the feasible points.
With `common.return_best` set to `kOnAnyNonOptimal`, a solve that ends `kStalled` for this reason
returns its best point, as every stalled solve does, except in the cases given below for an
unconfirmed end; a solve that ends `kInfeasible` returns its last one.

One case is left out. A point does not count if your constraint function threw there, or gave a
value that is not finite for a constraint that has a bound, and the solve can still end
`kInfeasible` after such a point, also certified. The same holds for a problem stated by pieces,
whose values and derivatives are evaluated together, if any of them threw. Otherwise a point whose
constraints and bounds hold counts also where the objective or a derivative is not finite or threw.

To get a feasible point, set `common.return_best`. With `kOnAnyNonOptimal` the best iterate of the
main iteration is returned. With `kOnLimit` it is only recorded, in `result.best_iterate`. By
default (`kNever`, and neither an iteration callback nor a stop token) it is not recorded. If one of
the main iterates was feasible in your units and the solve did not go back from it, the best iterate
is feasible too, on a scaled solve up to rounding. A feasible point that only restoration reached,
or that was evaluated and rejected, is never the best iterate. An iteration callback with
`CallbackScope::kIncludeRestoration` sees the points that restoration reached.

`result.infeasibility_certified` is the only field that tells a certified `kInfeasible` from an
uncertified one (`include/hven/solver/solve_result.h`). True means: the constraints, linearized at
the returned point, have no solution within the variable bounds, however long the step: the trust
region has no part in it. This is proved in exact arithmetic from the constraint values and the
Jacobian that the solve formed from your functions at that point; errors in those values are not
covered, and for a variable without a bound even one rounding error in a derivative can matter
([known-limitations.md](known-limitations.md)). The proof must hold with a small margin for rounding
errors in your functions; the margin is a safeguard, not a guarantee. False means that no such
proof was found, and nothing more: the problem can be infeasible all the same, or feasible. The
message says what was found instead.

For affine constraints, certified means that the constraints as given have no solution; a point
that violates them by less than the tolerance may still exist. Where the constraints are not affine,
this speaks of the linearized constraints, and of nothing beyond them: a point of lower violation
can be close to the returned one.

What the flag proves about the problem itself depends on the constraints:

- **All constraints are affine.** The linearized constraints are then the constraints themselves,
  so no point within the variable bounds satisfies the constraints exactly.
- **All equality constraints are affine and all inequality constraints, written as `c(x) <= 0`, are
  convex.** The same holds: a convex function is nowhere below its linearization, so a point that
  satisfies the constraints satisfies the linearized ones too. A row with a lower and an upper bound
  is two such constraints, and both are convex only if its function is affine.
- **Other constraints.** In general the flag is no proof about the problem: a feasible problem can
  end with it set, and a solve from another start point may succeed. `x*y*z = 1` at the origin has
  the linearization `-1 = 0`, which has no solution, but `(1, 1, 1)` solves the problem.

The first two conclusions need exact values and derivatives from your functions; the margin above is
all that allows for rounding errors in them. The solver does not know whether your constraints are
affine or convex, so the message is the same in all three cases.

An infeasible problem can end without the flag. When variables have no bounds, the flag is the
exception, also for convex problems: a slope of the violation that is not exactly zero, however
small, can then allow a long step that satisfies the linearized constraints; and where no step does,
the proof still needs multipliers that are exact in double precision. Finite bounds on the variables
make the proof much easier. Give realistic bounds, not very large ones: the margin grows with them,
and with bounds of about `1e13` or more even contradictory constraints can lose the flag.

Without the flag, the message can still state a distance `M` that was proved in the same way: every
solution of the linearized constraints within the variable bounds moves at least one variable by
more than `M`, in a direction in which it has no bound. `M` is measured from the returned point, in
the units of your variables. If the equality constraints are affine and the inequality constraints
convex, and your values and derivatives are exact, the same holds for every feasible point of the
problem. For `1 - x/1e7 <= 0`, ended at `x = 0`, the message states `9.99e+06`; the solutions begin
at `1e7`. The larger `M` is, the more it depends on small errors in your derivatives. `M` is not
tried when the constraint Jacobian has more than 100,000 nonzeros.

The proof is tried once, after the solve has ended, and neither `common.time_limit_seconds` nor a
stop request interrupts it: at most three exact products with the constraint Jacobian, which can
take seconds with millions of nonzeros.

- **Interior-point engine:** only uncertified, with stop reason `kRestorationLocallyInfeasible`.
  Feasibility restoration converged to a point that is still infeasible: its violation of your
  constraints or variable bounds is above `feasibility_tol`. At a point within the tolerance the
  solve ends `kStalled` (`kStageStalled`) instead, also when the problem is infeasible by less than
  the tolerance.

  The point must also pass a test of the violation itself. Within the variable bounds and the test's
  per-variable step lengths, no step reduces the sum of the linearized constraint violations by more
  than 1%. The constraints are meant as the solver holds them: scaled, and with the inequality rows
  relaxed where the experimental `ipm.relax_inequality_rows` is on and `bound_relax_factor` is not
  0. The message then says that the relaxed rows were used, whether the point passes or not.

  The step length of a variable is the largest of 1, `|x_j|` at the returned point, `|x_j|` at the
  points that the test remembers, and `theta / kappa_j`. It remembers the first iterate of the solve
  phase and the first point of each nested restoration in that phase. `theta / kappa_j` is the
  distance over which slopes as steep as those seen would remove the whole violation `theta`:
  `kappa_j` is the sum, over the rows, of the largest size that the Jacobian entry of `x_j` had at
  the returned or a remembered point, each entry by itself, times the size of the row's multiplier.
  These multipliers are the ones with which the test passed (restoration's, divided by the
  restoration's penalty parameter before being cut to their limits, or in the proximal mode the
  signs of the violated constraints, cut to their limits and possibly with the small ones set to
  zero), and a variable whose `kappa_j` is then zero has no slope to count at any length.

  If the equalities that carry a multiplier are affine and the inequalities that carry one are
  convex, every feasible point is then at least 100 step lengths away in some variable. Where the
  test fails, the solve ends `kStalled` (`kStageStalled`) and the message says that the point looks
  locally infeasible but could not be confirmed. That is no statement that the problem is feasible:
  the multipliers that restoration found can be too inaccurate for the test. Start from another
  point, or look at the scaling of the constraints that are violated at the returned `x`.

  The share is not first-order stationarity at the size of your tolerances: it is a share of the
  violation, over steps measured against the unit of each variable, so a step may still lower the
  violation by far more than `feasibility_tol`.

  With `common.return_best` set to `kOnAnyNonOptimal` an unconfirmed end returns the best iterate,
  except in three cases: a further phase of the solve was to start from restoration's point, which
  also holds when your callback then stops the solve before that phase; the objective cannot be
  measured at the last point, so the last point stays; or it cannot be measured at the best point,
  so the exchange is undone and the last point stays.

  At a `kInfeasible` end `lambda`, `z` and
  `warm_start` are those of the restoration problem, `g` is empty, and `stationarity`,
  `feasibility` and `complementarity` are NaN. Do not seed the next solve with that export.
- **SQP, stop reason `kNone`, certified or not:** the restoration phase converged at a point whose
  largest violation exceeds `2 * feasibility_tol`, and the second-order check did not refute the
  point. The point is stationary for the total violation in this sense:
  - With the returned multipliers, the slope of the constraints (`J' lambda`, with `J` the constraint
    Jacobian) is zero to `common.optimality_tol` in every variable, apart from what a variable bound
    within `feasibility_tol` holds back. A satisfied constraint can carry a multiplier: multiplier
    times distance is then at most `optimality_tol` for each.
  - Count only the constraints that are violated, or satisfied by at most `feasibility_tol`, and
    those violated by more than that with multiplier 1 or -1. The slope is then at most one
    thousandth of the sum of the absolute terms in that variable, plus `optimality_tol`, again apart
    from what a bound holds back.

  The slope is also small against the violation itself: what it could take off within one length of
  each variable, `max(1, |x_j|)` or the way to its bound if that is shorter, is, summed over all
  variables, at most one millionth of the violation that the constraints with a multiplier have
  beyond `feasibility_tol`
  ([what this means](#how-far-away-a-feasible-point-can-be)). All of this speaks of every constraint
  in your units, also of equality constraints that the solver set aside as dependent
  (`result.equality_basis.dropped_rows`). Restoration first works without those, and goes on over
  every constraint where one of them is then violated by more than `feasibility_tol`; where no
  iteration is left for that, the same tests decide at the point reached, and the solve does not end
  `kInfeasible` where such a constraint is violated by more than `2 * feasibility_tol`. In the
  verdict's own test a constraint violated by at most `2 * feasibility_tol` counts as satisfied; the
  second-order check, and with it the second sentence above, counts it as violated from
  `feasibility_tol` on. With row or column scaling the slope is judged by the same rule as for
  `kOptimal`. All these tests are made in double precision: a value that differs from its limit by
  no more than rounding can fall on either side. The flag then says whether the proof above
  succeeded.
  `result.infeasibility_second_order` says what the second-order check established; it has no part
  in the proof:
  - `kPassed`: over the constraints of the second sentence the slope is zero to `optimality_tol`,
    apart from what a variable bound within `feasibility_tol` holds back, and along no straight line
    that keeps it zero to first order does their curvature, weighted with the multipliers, lower the
    violation, to a tolerance relative to the size of all their second derivatives. Smaller negative
    curvature can be missed: with more than 105 variables, one smaller than one millionth (1e-6) of
    the largest entry of that weighted matrix of second derivatives can be passed over. A constraint
    within `feasibility_tol` of its limit can block a line however small its gradient, if that is
    not exactly zero, and the check can then miss that the violation falls along the line. With
    column scaling it can also miss a slope or a curvature along a variable near its bound.
    [Known limitation 6](known-limitations.md) says more about these cases. `kPassed` says nothing
    about constraints satisfied by more than `feasibility_tol`, about curved paths, or about a fall
    of the order of `feasibility_tol` for each constraint violated by no more than that.
  - `kLimited`: the check could not decide. The point is stationary in the sense above; whether it is
    a local minimizer of the violation is not known, and a point of lower violation, or one that
    satisfies the constraints, can be close by. The flag does not exclude this.
    [Known limitation 6](known-limitations.md) names the kinds of problems where we have seen it.
    On our test problems with quasi-Newton second derivatives, nearly every `kInfeasible` was of
    this sort.

No solve ends `kInfeasible` here without this check. A factorization limit, a deadline, a stop
request or a callback's stop that is in force when the check is due, or that arrives inside it,
ends the solve with that limit or stop (`kWorkLimit`, `kTimeLimit` or `kInterrupted`). A check that
has just finished counts: a deadline or a stop that arrives during its last operation does not take
its result back. Where the check needs second derivatives that your model cannot give (an
`EvaluationError`) or that are not finite, the solve ends `kNumericalError` with stop reason
`kEvaluationFailure`, at a point that violates the constraints, with no statement about them. Under
quasi-Newton second derivatives the same holds for the constraint Jacobian at the points the check
differences. So it does where the check cannot decide because your constraints have no finite value
at a point near the returned one that it tried. Where the solve had evaluated a feasible point, it
ends `kStalled` instead, as said above.

The check also reads the slope again, over the constraints that are violated or active at the point
to `feasibility_tol`. The restoration phase can end with a multiplier on an inequality that is
satisfied by more than that, or without the full one on a constraint that is violated by one
to two times `feasibility_tol`. At the multipliers found the slope can then be above the limit of the
second sentence above. Where the check could evaluate your model and finds no point of lower
violation either, the solve ends `kNumericalError` with stop reason `kRestorationNoClaim`. That does
not say that the point is not stationary: other multipliers might show that it is.

Where the second-order check refutes the point, that is, finds a point of lower violation, and no
escape reaches it, the solve does not end `kInfeasible`: it ends `kNumericalError` with
`kRestorationSecondOrderRefuted`, as a failed restoration, and `infeasibility_second_order` is
`kRefuted`. The point returned follows the failed-restoration rule below: it is the entry point or
the least point, not necessarily the refuted one. If the slope there is also not small against the
violation that is left, or the violation may be rounding, the stop reason is `kRestorationNoClaim`
instead, `infeasibility_second_order` is `kNotRun`, and the solve can end `kAcceptable`.

With exact second derivatives, refuted means that a lower violation was found by evaluation along a
straight line or a curved path. The restoration phase goes there because the new point is
lower; this can happen at a strict local least violation whose slope is below the tolerance. With
quasi-Newton second derivatives the check looks along straight lines only.

An infeasible QP subproblem alone never gives this status.

### How far away a feasible point can be

A slope can be small because a constraint is written in a small unit: `5e-7 x = 3e-6` at `x = 0` has
the slope `5e-7`, and `x = 6` satisfies it. The SQP engine therefore compares the slope with the
violation before it reports `kInfeasible` with stop reason `kNone`. Take the constraints with a
nonzero multiplier in `result.lambda`; satisfied constraints can be among them. If those that are
equalities are affine and those that are inequalities, written as `c(x) <= 0`, are convex, and if
your values and derivatives are exact, a point within the bounds that satisfies the constraints to
`feasibility_tol` is at least a million lengths `max(1, |x_j|)` away in some variable. Otherwise this
holds for the linearized constraints only. The factor of a million is a choice from experiments, not
a derived value.

The comparison can also lose a solve. Where it keeps restoration going, restoration leaves a point
at which the second-order check could have found a way down. It can then fail, stall, run to the
iteration limit or use up its restarts (`advanced.max_restoration_escapes`), or reach the
constraints at another point, from which the main iteration does not get on. The solve then ends
`kNumericalError`, `kStalled`, `kAcceptable` or at its iteration limit, although the problem can be
solved; none of these says that the problem is infeasible. This concerns every QP engine, the
default one included. It has been seen where only a small curvature leads to a feasible point far
away.

This leaves limits in both directions:

- **On a nonconvex problem a feasible point can be near.** `1 - x <= 0` with `x - y^4 <= 0` from
  `(0, 0)` ends `kInfeasible` there, although `(1, 1)` is feasible: a step in `y`, with `x`
  following, lowers the total violation only by its fourth power, which neither the slope nor the
  second-order check sees.
- **There the flag can be true as well.** It speaks of the linearized constraints, and a row that
  bends can lead away from them. `0.01 - 1e-9*x - 1.1e-8*x^2 <= 0` with `0 <= x <= 1000` and `x` as the
  objective ends at `x = 0` as a certified `kInfeasible`, although `x = 1000` satisfies it.
- **A feasible problem can still be reported infeasible** if its solutions are farther away than
  that. `1 - x/1e7 <= 0` from `x = 0` ends so. Choose units in which a variable moves by much less
  than `1e6`, or give a start point nearer to the solution.
- **An infeasible problem may never be reported so where a variable is large.** The violation must
  then be large against its slope times `|x_j|`, and the rounding error allowed for the slope, times
  `|x_j|`, can alone keep that from happening: `700 x <= 7e5` with `700 x >= 7e5 + 1e-4` contradict
  each other, but around `x = 1000` such a solve can end without the verdict. The same can happen
  where the violation is not much more than `feasibility_tol` for each constraint that takes part in
  it, and at a point where the gradients of the violated constraints vanish, which restoration
  approaches slowly. The solve then ends as a failed restoration: `kNumericalError` with
  `kRestorationNoClaim`, `kRestorationRefused` or `kRestorationFailed`, or at a limit; or
  `kStalled`, where restoration comes back to a subproblem that it has solved already; or
  `kAcceptable` under the conditions of [its row](#solvestatus-the-verdict-on-a-solve). Expect this above all where some
  point misses the constraints by less than about ten times `feasibility_tol`, and more often with
  large variables: such a solve often ends `kNumericalError` with `kRestorationNoClaim`, or
  `kAcceptable`.

### The point that a failed restoration returns

A restoration that ends without a verdict returns the best of its iterates, with the multipliers
that restoration had there. They belong to the total violation, not to your objective.
"Best" is the least `result.feasibility`: the largest violation over all constraints, in your units.
If no point is better than the one restoration began at, that one is returned, unless the last point
is just as good. The same holds when restoration ends where the model is not finite. A point is
passed over if your objective or its gradient is not finite there, except where the ending is a
statement about the constraints alone: `kInfeasible`, `kRestorationNoClaim` and
`kRestorationSecondOrderRefuted`. Restoration keeps one point only, the one with the least
violation. If that one is passed over, the point restoration began at is returned, also where
another iterate was better ([known-limitations.md](known-limitations.md), entry 47). If you stop
the solve inside restoration with `kStop` or the stop token, the point restoration began at is
returned (`result.returned_pre_restoration_point`); `kStopReturnBest` returns the best iterate.

If the best point satisfies the constraints, the solve goes on from it instead. Restoration keeps
one such point. Where the solve cannot go on from it, for instance because your objective is not
finite there, the rule on feasible points still holds: the solve does not end `kInfeasible`
([above](#kinfeasible-certified-or-not)).

### Exits with restoration's multipliers

`lambda`, `z` and `warm_start` can be those of the restoration problem on the exits below, except
on the last one. Such multipliers are not prices of your objective: do not seed the next solve with
them.

| Exit | Multipliers | How to tell |
| --- | --- | --- |
| `kInfeasible`, interior-point | restoration's | The status. `g` is empty, the residuals are NaN. |
| Interior-point `kStalled` with stop reason `kNone`, unless the best iterate is returned | restoration's | The status and stop reason. `g` is empty, the residuals are NaN. |
| Interior point: a limit, `kStalled`, `kDiverging` or `kNumericalError` inside restoration | restoration's (as reset on entry, where restoration began in the last iteration), or cleared | With constraints: `g` is empty, the residuals are NaN. |
| Interior point, stop reason `kNonFiniteIterate`: restoration cannot return to your problem because your objective cannot be evaluated | restoration's | The stop reason, with an empty `g` and NaN residuals. If every entry of `lambda` and `z` is 0, they were cleared: a constraint or a derivative failed. |
| SQP `kInfeasible` with stop reason `kNone` | restoration's | The status and stop reason. |
| SQP stop reason `kNonFiniteIterate`, column-scaled solve: the solve would have ended `kInfeasible`, and a bound multiplier cannot be represented in your units | restoration's, infinite entries of `z` included | Cannot be told: a solve that would have ended `kOptimal` can have the same stop reason and an entry of `z` that is not finite. |
| SQP stop reason `kRestorationNoClaim`, `kRestorationSecondOrderRefuted`, `kEvaluationFailure`, `kRestorationFailed`, `kRestorationStalled` or `kRestorationNonFinite` | restoration's, or those held on entry where that point is returned; none where cleared | The stop reason. |
| SQP `kStalled` with stop reason `kNone` where restoration would have ended `kInfeasible` | restoration's | The message. |
| SQP limit inside restoration (stop reason `kNone`) | restoration's, or those held on entry | Cannot be told ([known limitation 45](known-limitations.md)). |
| Interior-point `kException` | restoration's, if it was running | Cannot be told ([known limitation 45](known-limitations.md)). |
| A stop (callback `kStop` or token) inside restoration | those held on entry | `returned_pre_restoration_point`. |

## `StopReason`: which exit

`kNone` means the status names the cause: `kOptimal`, `kAcceptable`, `kIterationLimit`,
`kWorkLimit`, `kTimeLimit`, and the SQP's `kInfeasible` when its restoration phase converged,
certified or not, `kStalled` in the cases named in the table above, the interior-point
`kDiverging`, and the interior-point `kNumericalError` after a failed factorization. In the last
three groups the message says more.

| Stop reason | Engine | Status beside it | Exit |
| --- | --- | --- | --- |
| `kNone` | both | as above | The status names the cause, or the message does. |
| `kCallbackStop` | both | `kInterrupted` | A `kStop` or `kStopReturnBest` from the iteration callback ended the solve. Convergence takes precedence at that row; the final checks can still revise a converged verdict. |
| `kStopRequested` | both | `kInterrupted` | The `SolveBudget::stop` token was triggered. A converged verdict at the same point outranks it; on the SQP an acceptable one never does. |
| `kException` | both | `kInterrupted` | An exception escaped the solve. The partial result is `last_result()`. |
| `kNonFiniteStart` | both | `kNumericalError` | The model was not finite at the start point. The start point, or that point moved onto its bounds, is returned with its multipliers cleared. An `EvaluationError` in the first evaluation at the start point leaves `solve()` instead. |
| `kNonFiniteIterate` | both | `kNumericalError` | The model was not finite (or threw `EvaluationError`) at an iterate, and the step could not be rolled back; on the interior-point engine also at the start point evaluated again after an iteration that took no step, or in a later phase. That iterate is returned with its multipliers cleared (with `kOnAnyNonOptimal`, the best iterate in full where one was recorded). Interior-point exception: where only the value of your objective is missing, the iterate keeps its multipliers and `return_best` replaces nothing. That is so at the end of a feasibility phase that the optimality phase would start from (that phase's multipliers; the constraints are measured), and where restoration cannot return to your problem (restoration's, [above](#exits-with-restorations-multipliers)). SQP, scaled solve: also when only the final measurement of the returned point fails; then the last accepted iterate is returned with its multipliers, and the values that could not be measured are NaN. A `kInfeasible` stays when only the objective or its gradient fails there. SQP, column-scaled solve: also when a bound multiplier cannot be represented in your units (an entry of `z` is not finite) and the solve would have ended `kOptimal`, `kAcceptable` or `kInfeasible`; an acceptable label that stood in for another ending goes back to that ending instead. The point is returned as it stands, with the multipliers the solve had, infinite entries included, and `warm_start` holds 0 for those entries. An ending that is none of the three keeps its status. |
| `kEvaluationFailure` | both | `kNumericalError` | Interior-point: every trial evaluation of an iteration failed, and restoration could not take over. SQP: the second-order check of a restoration, or the rounding test after it, could not evaluate the model where it needed it. |
| `kStageStalled` | interior-point | `kStalled` | A stage of the iteration stopped making progress; also restoration converging at a point within `feasibility_tol` from which the solve cannot resume, or at a point that looks locally infeasible but could not be confirmed ([above](#kinfeasible-certified-or-not)); under the experimental `ipm.line_search_alpha_min`, also the phase stopping after a line search that found no acceptable trial step with restoration unavailable, or after two consecutive tiny steps with the barrier parameter at its floor (the message says which). |
| `kRestorationLocallyInfeasible` | interior-point | `kInfeasible` (uncertified) | Restoration converged to a point that is still infeasible and passes a [test of the violation](#kinfeasible-certified-or-not): within the variable bounds and the test's per-variable step lengths, no step reduces the sum of the linearized constraint violations by more than 1%. |
| `kSubproblemFailure` | SQP | `kNumericalError` or `kAcceptable` | The QP subproblem failed and its retries were spent, or its quasi-Newton form could not be built. |
| `kRestorationRefused` | SQP | `kNumericalError` or `kAcceptable` | Restoration was requested but could not run: the request came from inside restoration, or the entry cap was spent, or no step had been accepted since the last restoration. |
| `kRestorationNonFinite` | SQP | `kNumericalError` | Restoration ended where the model is not finite. The best point that restoration kept is returned with its multipliers, or, where there is none, the point restoration began at with its multipliers cleared ([above](#the-point-that-a-failed-restoration-returns)). An infeasible verdict stays `kInfeasible` when only the objective or its gradient is not finite there. |
| `kRestorationNoClaim` | SQP | `kNumericalError` or `kAcceptable` | Restoration converged at a point neither feasible enough to resume from nor infeasible enough to certify, or at one that was not confirmed as a stationary point of the total violation of all constraints. In the second case the message says what was missing. |
| `kRestorationFailed` | SQP | `kNumericalError` or `kAcceptable` | The restoration sub-solve itself ended `kNumericalError`, or stalled with a stop reason. |
| `kSubproblemIterationLimit` | SQP | `kStalled` or `kAcceptable` | The last QP ended at its iteration cap and its retries were spent. |
| `kTrustRegionFloor` | SQP | `kStalled` or `kAcceptable` | The trust radius reached its floor at a feasible point, and the rejected step promised less than the objective's rounding floor. |
| `kRestorationStalled` | SQP | `kStalled` or `kAcceptable` | Restoration's best violation did not fall by 10% over its stall window, and the resume tests refused its point. |
| `kRestorationSecondOrderRefuted` | SQP | `kNumericalError` | Restoration converged at a point that violates the constraints, the second-order check found a point of lower violation, and no escape reached it: the escapes of that restoration (`advanced.max_restoration_escapes`) or the iterations were spent, or the lower point could not be evaluated. The message says which. If the slope there is also not small against the violation that is left, or the violation may be rounding, the reason is `kRestorationNoClaim`. |
| `kCallerStationarityStalled` | SQP | `kStalled` or `kAcceptable` | On a scaled solve (row, objective or column scaling), converged in scaled units, the caller-unit stationarity guard or the caller-unit complementarity test kept refusing the point, which stopped moving; the message names the measure that refused ([options-reference.md](options-reference.md), "What `optimality_tol` and `feasibility_tol` test"). |

## `QpStatus`: the verdict on one QP subproblem (SQP engine)

A QP status appears on the SQP iteration record (`sqp.qp_status`) and in the trace's `iter` line.
Record k carries the QP facts of the attempt that ENDED at its point x_k: the subproblem solved at
the previous record's point. An attempt that ends the solve is on a terminal record, one more record
at the same point ([migration-0.2.md, 12b-2](migration-0.2.md#12b-2----silent-semantics-change-sqp-a-record-describes-the-attempt-that-ended-at-its-point);
the interior point's terminal record is
[12b-3](migration-0.2.md#12b-3----the-interior-points-terminal-record)). What a QP status means
depends on which QP engine produced the answer: the active-set kernel (the SQP default), the
active-set walk (`qp_mode` `kWalk` with `sqp.active_set_kernel` set to `false` or a walk-only
option), the semismooth-Newton engine (`kSsn`), or the interior-point QP engine
(`kIpqp`, and the elastic rungs under `elastic_rung_engine` `kTier`). The text below restates
`include/hven/core/solver_status.h`, the multiplier conventions of
`include/hven/detail/qp/qp_problem.h`, and [qp-subproblems.md](qp-subproblems.md).

**`kOptimal`**

- **Walk**, including the walk's face refinement of an SSN or IPQP answer: a checked first-order
  claim. The answer passed the walk's terminal certificate: primal feasibility, multiplier signs,
  stationarity, complementarity, and, when the Hessian is not known convex, an inertia read of
  the final working face that agreed with a positive definite reduced Hessian: evidence, not a
  proof ([below](#the-qp-second-order-label)).
- **Active-set kernel:** the kernel's own tests passed and so did the walk's terminal certificate,
  on the subproblem's data. It is the same kind of first-order claim; the second order is not
  proved.
- **SSN without that refinement:** the engine ended `kOptimal` on its own exit test. No terminal
  certificate is run.
- **IPQP elastic rung (`kTier`):** the SQP engine's usable-step test (`ipqp_exit_is_a_usable_step`)
  accepted the exit. That test also admits exits the IPQP engine itself reported as
  `kNumericalError` with a downgraded certificate, and iteration-budget exits whose residuals meet
  the target. No terminal certificate is run.
- **Accepted `kInexact`:** an answer accepted under the inexact rule below is reported `kOptimal`.

**`kIterationLimit`**

- **Walk:** the walk stopped without an answer, through one of four exits:
  - its iteration cap was reached;
  - a stop was requested;
  - its cycle-event budget was spent (it ends at its best point);
  - with `qp.independent_working_set` on (the default), a stagnation reading found it idle with
    its drops spent or nothing left to drop.
- **IPQP elastic rung (`kTier`):** stamped on any exit the usable-step test refuses, including
  numerical, stall, indefinite and infeasibility-suspect escapes. Here it does not mean a budget
  was spent.

The SQP engine treats a main subproblem's `kIterationLimit` as a failed subproblem. A main
subproblem of the active-set kernel does not report it: where the kernel gives no answer, at its
iteration limit too, the status is `kNumericalError`.

**The IPQP fallback route.** This applies to `qp_mode` `kIpqp`. Suppose an IPQP escape (numerical,
infeasible-suspect, early stall or iteration budget) sends the main subproblem to the certified
feasibility fallback, and its elastic ladder ends without a usable step:
- The `qp_status` on the record that carries this attempt (12b-2, above) is then the IPQP
  engine's own status at the escape.
  - It is `kIterationLimit` for the iteration-budget escape.
  - It is `kNumericalError` for every other escape.
  - It is never `kInexact`, so that record carries no inexact reason or disposition.
- Whenever the fallback owns the answer, the elastic ladder row's `main_status` is that same IPQP
  status.
- The `kInfeasible` the fallback reports when its ladder is exhausted is not that record's status.

Sources: `src/qp/ipqp/ipqp_engine.cpp`, the outcome switch; `src/sqp/driver/sqp_qp_engines.cpp`,
`fallback_main_status`.

**`kInfeasible`.** The QP engine found the subproblem's constraints inconsistent. The SQP engine
then tries its elastic mode, then feasibility restoration. The IPQP engine never reports
`kInfeasible`.

**`kNumericalError`.** No usable answer. The SQP engine retries, then tries the elastic mode, then
restoration.

**`kInexact`.** Only the walk, its face refinement and the active-set kernel return it: the answer
is finite, inside the bounds and has multipliers, but fails the QP's optimality test (for the walk,
after its bounded repairs). Inside the SQP engine it never stays `kInexact`. It is decided at once
and reported as `kOptimal` if accepted, or `kNumericalError` if refused. The kernel reads its own
answer by the same rule first, so a main subproblem's answer that the rule refuses carries no
reason and no disposition.

### Multipliers by engine and status

From `QpSolution`'s "MULTIPLIERS BY STATUS" (`include/hven/detail/qp/qp_problem.h`):

- **Walk:**
  - `kInfeasible` and `kNumericalError` zero every multiplier.
  - `kIterationLimit` and `kInexact` return multipliers that are present but uncertified.
  - `kOptimal`'s multipliers passed the terminal certificate.
- **SQP driver, inexact answers:** a refused `kInexact` answer is rewritten `kNumericalError`,
  with every multiplier zeroed. An accepted one is rewritten `kOptimal` and keeps its uncertified
  multipliers.
- **SSN and IPQP:** both carry the final iterate's multipliers on every status. Neither zeroes them
  on `kInfeasible` or `kNumericalError`, with one exception: IPQP's declined-pinned
  `kNumericalError` returns before any iterate and carries none.

### `QpInexactReason` and `QpInexactDisposition`

When the walk or the active-set kernel returns `kInexact`, the iteration record and the trace row
carry two more fields: the reason (`qp_inexact_reason`) and the SQP engine's decision
(`qp_inexact_disposition`). Both are present exactly when the raw answer was `kInexact`, and
`qp_status` is then the effective status.

The reason is the first condition of the QP's optimality test that the answer fails:

| `QpInexactReason` | Spelling | Meaning |
| --- | --- | --- |
| `kRowFeasibility` | `row_feasibility` | A row is violated past the QP's feasibility tolerance, but within the walk's structural margin. |
| `kMultiplierSign` | `multiplier_sign` | A multiplier has the wrong sign: the active set is not optimal. Refused, except in the elastic ladder of the active-set kernel ([qp-subproblems.md](qp-subproblems.md)). |
| `kStationarity` | `stationarity` | The QP's stationarity residual exceeds its tolerance. |
| `kComplementarity` | `complementarity` | A multiplier prices a constraint the answer does not sit on. |
| `kSecondOrderUnverified` | `second_order_unverified` | Every first-order condition holds, but the Hessian is not known convex and the inertia read at the answer was not a clean agreement, so nothing is known about its second order. |

The disposition is what the SQP engine decided:

| `QpInexactDisposition` | Spelling | Effective `qp_status` |
| --- | --- | --- |
| `kAccepted` | `accepted` | `kOptimal`. The answer is used as an ordinary step, and its multipliers are adopted. |
| `kRefusedMultiplierSign` | `refused_multiplier_sign` | `kNumericalError`. The multipliers are discarded. |
| `kRefusedResidual` | `refused_residual` | `kNumericalError`. A first-order residual was past the acceptance bound, or not a number. |
| `kRefusedCurvature` | `refused_curvature` | `kNumericalError`. The second order is unverified, and the curvature along the answer is negative (or not a number). |

The acceptance bounds are stated in [qp-subproblems.md](qp-subproblems.md).

### The QP second-order label

`qp_second_order` (`QpSecondOrder`, STABLE) is the second-order evidence behind an attempt's QP
answer, with its provenance in the diagnostics (`qp_second_order_diagnostics`, DIAGNOSTIC, present
iff it is). It is present iff `qp_solved` is true and the answer's effective status is `kOptimal`
or its raw status was `kInexact`; like every attempt member it sits on the next record (or the
terminal record). It is reporting only: no solver decision reads it.
Exactly one label is reported, the first that applies, in the order `certified` > `convex` >
`indicated` > `unverified`:

| `QpSecondOrder` | Spelling | Meaning |
| --- | --- | --- |
| `kCertified` | `certified` | A checked proof that the point is a local minimizer of the (perturbed) QP. No QP engine returns it. |
| `kConvex` | `convex` | The Hessian is positive semidefinite by a stated basis (every stored entry finite, zero off the diagonal, nonnegative on it). A first-order point is then a global minimizer; the label alone does not say the point is first-order optimal. |
| `kIndicated` | `indicated` | One factorization's inertia agreed with a positive definite reduced Hessian. Floating-point evidence about a regularized matrix, not a proof; with weakly active constraints the answer may still not be a local minimizer. |
| `kUnverified` | `unverified` | None of the above. A caller's convexity assertion (`qp.hessian_known_convex`) is never credited, so a `kOptimal` answer can read `unverified`. |

The active-set kernel labels an answer `convex` or `unverified` only, also with
`sqp.certify_second_order`: a proof found with that key shows in the result's message and not in
this label. With a quasi-Newton Hessian the key does nothing where the model reads positive
definite (the Hessian is then declared convex, so no proof is asked for), and acts as usual where
it does not.

Read the label with the status: `convex` and `indicated` can appear on an answer whose raw
status was `kInexact`. Who produces each label, what `indicated` does not mean, and where each
member appears are in [qp-subproblems.md](qp-subproblems.md#second-order-evidence).

## What a status does and does not guarantee

- **SQP `kOptimal`** means the SQP convergence test passed: stationarity, feasibility,
  complementarity and the inequality multipliers' signs, each against its tolerance
  (`common.optimality_tol`, `common.feasibility_tol`). The test is made in double precision, so the
  true stationarity can exceed its tolerance by the rounding of the terms it sums
  ([options reference](options-reference.md#what-optimality_tol-and-feasibility_tol-test-and-what-optimal-guarantees)).
  Complementarity is price times distance:
  each inequality multiplier times its row's slack, and, for each variable within
  `feasibility_tol` of the side its bound multiplier pays for (the lower side if the multiplier
  is positive, the upper side if it is negative), that multiplier times the distance to that
  side. The largest of these, over rows and variables, is at most `optimality_tol`. A bound
  multiplier that pays for a side the variable is not near counts in full, as `|z|`, in the
  stationarity; it is not multiplied by the distance. A variable within `feasibility_tol` of both
  of its bounds counts as held on both sides: its gradient does not enter stationarity, and only
  its price times distance is charged. The result's inequality multipliers
  are nonnegative on every exit: every negative one is set to zero, of any size. Where one was cut,
  an `optimal` verdict is tested again at the returned multipliers, up to the same rounding; on any
  other exit only the `ssn_sign_swept` counter records the cut.
  - *What that bounds, to first order.* At an `optimal` solve, let `d` keep the bounds and
    satisfy the linearized rows. Then, in your units,
    `grad f'd >= -(optimality_tol ||d||_1 + (n_b + n_r) optimality_tol + feasibility_tol ||lambda_E||_1)`,
    where `n_b` counts the variables that are near, but not on, the side their multiplier pays
    for and `n_r` the inequality rows with a positive multiplier and slack. The first term grows
    with the distance: a variable far from the side its multiplier pays for can still gain up to
    `optimality_tol` times that distance. The bound says nothing about curvature.
  - Where only the bounds' products keep a point from passing, the variables that exceed the
    tolerance are first moved onto their bounds and the whole test is read there, at one
    evaluation. The moved point is returned if it passes and is not worse in both `f` and
    feasibility; the message then says that variables were moved.
  - The result's `complementarity` field is a different reading of the same point: two-sided, and
    at any distance (`include/hven/solver/solve_result.h`), so it can exceed the tolerance at an
    `optimal` solve. `SqpResult::convergence` holds what the test compared.
  - *With the experimental key `sqp.relative_optimality_test`* (off by default) the statement is
    weaker. Wherever this section holds stationarity, complementarity or a multiplier's sign to
    `optimality_tol`, read `optimality_tol` times `max(1, M)`, `M` being the largest absolute
    multiplier of a row or a bound in your units, the lower and the upper side of a row counted
    each by itself (`lambda` has their difference); but at most 1 for stationarity and signs, at
    most 1e-4 for complementarity, and never less than `optimality_tol`. Where `M` is not finite it
    is `optimality_tol`. Feasibility is tested as before. The result reports the same residuals, and
    where `stationarity` or `convergence.complementarity` is above `optimality_tol`, or where, after
    negative multipliers were set to zero, the test at the returned multipliers passes only
    relatively, the message says that the relative test was met, with `M`. The test has two
    weaknesses. An equality constraint given twice lets the two multipliers grow without limit,
    one against the other, and with them what the test allows, up to those two numbers. And with
    the default tolerance and a multiplier of 100 on one constraint, a slope of 1e-4 passes in
    every variable, also in one that has nothing to do with that constraint.
  On a
  scaled solve (row, objective or column scaling) the test passes in the scaled problem's units
  and, since v0.2.2, in yours: the feasibility (rows and box) is within `feasibility_tol`; each
  stationarity component is within `optimality_tol`; the one-sided complementarity is
  within `optimality_tol`, the bound products also over the variables that are near a side in your
  units; and the inequality multipliers have the right sign, read in your units.
  Before the result is returned, an inequality multiplier that is negative within the tolerance is
  set to zero. That moves the stationarity, so the point is judged once more: in your units alone,
  not in the scaled problem's.
  The test reads the scaled numbers, and the result reports the stationarity from the returned
  multipliers. So before a scaled solve reports `optimal` or `acceptable`, the returned
  `stationarity` and feasibility, and `convergence.complementarity`, are compared with the
  tolerances of that word. Where `optimal` misses them, the solve ends `acceptable` or `stalled`;
  where `acceptable` misses them, it keeps the ending it had (or ends `stalled`). The message then
  says that the returned point does not pass in your units. The test is made in double precision: on any solve the true stationarity can exceed
  `optimality_tol` by the rounding of the terms it sums, and the reported value carries the same
  rounding
  ([options reference](options-reference.md#what-optimality_tol-and-feasibility_tol-test-and-what-optimal-guarantees)).
  Up to v0.2.2 a component also passed when it was small against
  the terms it sums (`|grad f_j| + sum_i |J_ij lambda_i|`). That could call a point `optimal` that
  was far from every solution, and it is gone. Details in the options reference's
  "What `optimality_tol` and `feasibility_tol` test". An `optimal` answer with a constraint
  violated within `feasibility_tol` can report an `f` below the true optimum by about the
  constraint's price times the violation; whoever needs less tightens `feasibility_tol`.
  `kOptimal` is a first-order statement; the point can be a saddle point or a maximum. One further
  check looks for negative curvature in the main solve when it uses the active-set kernel and
  exact second derivatives. It builds the quadratic
  subproblem at the final point. If the Hessian is diagonal without a negative entry and no
  inequality multiplier is negative, that subproblem is not solved. Otherwise the solver looks for a
  step whose predicted decrease is more than the first-order residuals and rounding can explain;
  such a step still has to pass the usual acceptance tests. Bounds and rows with a multiplier of
  zero are asked one at a time, so a way down that moves two or more of them together is not found
  ([known-limitations.md](known-limitations.md), entry 46). The check costs one evaluation of the
  Hessian and, where the subproblem is solved, usually one QP solve; no option turns it off.

  Two remarks in the message say what is not known of the second order; the status stays `kOptimal`
  with both. `second order not verified`: the check settled nothing, or the budget or the Hessian
  for it was missing, or a test in double precision found a way down here and no step along it was
  accepted, or the solve went on from this point and came back to it because it found no better end.
  `second order passed a test in double precision, not proved`: the check found no way down, but one
  can be hidden, by rounding, above all with several free variables, or by a price just above the
  size that counts as 0. The experimental key `sqp.certify_second_order` asks for a proof of the
  statement below. Where one is found, or with `qp.hessian_known_convex`, this second remark is
  left out. With a quasi-Newton Hessian the key does nothing where the model reads positive definite
  (the Hessian is then declared convex, so no proof is asked for), and acts as usual where it does
  not.

  If the solve goes on, the earlier point is kept. A later optimal point is returned instead of it
  if its objective is lower, or, where the check has passed or was not needed there, if it is higher
  by no more than the feasibility tolerance can move the objective. After a feasible decrease of at
  least 1e-4 of the predicted one, a limit, a stop or a failure is the status, as on any other
  solve, and the message names the objective of the earlier point.

  **A message without a remark is no guarantee of a local minimum**, also where the check runs.
  Terms of higher order are not looked at: `x^2 - y^4` and `-x^4` pass at 0. The curvature comes
  from multipliers that are themselves computed: one of 1e-10 can supply all of it in a direction
  where the true multiplier is 0 and the objective is constant. And a subproblem that is convex by
  its entries passes, but can have many minimizers.

  Where the subproblem is neither convex by its entries nor declared so, the check passes without a
  remark only with a certificate. It is about the solution `p` of the subproblem, a step that is not
  taken, and about the numbers of the subproblem as assembled: with the step limits, and with
  rounded scale factors for the objective, the variables and the rows. `c` are its costs, `H` is its
  Hessian, and the solver selects the sides that hold `p`; both sides of an equality always do.

  > For every variable that no side holds, take from its cost its slope: its entry of `c + Hp` less
  > its column times the returned multipliers. Move onto `p` every held side that `p` misses, every
  > other side that `p` oversteps, and both sides of a pair that crosses (lower above upper, within
  > the tolerance). Each cost then changes by at most 10 times the optimality tolerance times max(1,
  > |its entry of `c + Hp`|), each side by at most the feasibility tolerance times max(1, |side|),
  > and nothing else is changed. Then `p` is a strict local minimizer of this QP, among the
  > variables that occur in it.

  The solver screens the prices of selected inequalities. Converting a very small row price back to
  the subproblem's units can put it below the screening threshold. The minimizer can be a very local
  one, and the original subproblem may still allow descent: `min y^2/2 - 20xy + 2e-8x` with
  `0 <= x <= 1` and `|y| <= 1` is certified at 0 and falls from about `x = 1e-10` on. With
  `- 9e-10y` in the objective besides, 0 is certified too and is no minimizer at all. If the solved
  subproblem leaves aside a variable that can move and is in no term of it, the message says that
  the second order is not verified.

  Strong coupling can make a small displacement matter. A point can lie exactly on its sides and
  only slightly off the minimizer of the face that they form; a price can then be well above the
  tolerance at the point and 0 at that minimizer. Missing a side by less than the tolerance can
  change the prices as much.
- **`z` of a fixed variable, interior point.** With `fixed_variable_treatment = kMakeParameter`,
  the default, a variable with equal bounds is eliminated: its `z` is 0 and not its multiplier, and
  `stationarity` leaves its component out. The multiplier is `(grad f + J' lambda)_j`.
  `kMakeConstraint` and `kRelaxBounds` return it in `z`.
- **Global convergence.** The machine-checked proofs establish the feasibility half (`h → 0`) on
  an abstract model of the acceptance core, as conditional results under stated hypotheses; they
  are not guarantees about a solver run. No stationarity result is established for either engine
  as shipped ([known-limitations.md](known-limitations.md)). The SQP engine's step does not yet
  guarantee a sufficient decrease of the model, which the convergence theory of its trust-region
  funnel method assumes of every step; that is planned work.
- **With the active-set kernel, the SQP default, a feasible problem can end `kInfeasible` for one
  more reason.** At
  a point that violates the constraints by more than `feasibility_tol`, a step that leaves
  constraints open has to lower the linearized violation by more than a millionth of it (with a
  trust radius `r` below 1, `r` millionths); where the step found does not, restoration begins, and
  it can end `kInfeasible` although the violation could still fall by a little. The same holds in
  the restoration phase.
- **QP `kInfeasible`** is proved only on the active-set walk and the active-set kernel, where it is
  verified in exact integer
  arithmetic, so it stays sound under a caller-enabled flush-to-zero /
  denormals-are-zero mode ([qp-subproblems.md](qp-subproblems.md), `kInfeasible`). The SSN
  engine's infeasibility verdict is a diagnosis, not a certificate. The IPQP engine never reports
  it.
- **QP `kOptimal`** is certified only from the active-set walk and the active-set kernel (above).
- **Solve `kInfeasible`** proves neither that the problem has no feasible point nor that the
  constraint violation has a local minimum at the returned point. With
  `infeasibility_certified` true, the constraints linearized at the returned point are proved to
  have no solution within the variable bounds; only for affine equality and convex inequality
  constraints, with exact values and derivatives, does this hold for the problem itself
  ([above](#kinfeasible-certified-or-not)). With `infeasibility_second_order` at `kLimited` a lower
  violation can be close by, whatever the flag says.

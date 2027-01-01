# The SQP driver

The files of this folder implement `SqpSolverImpl` (`detail/sqp/sqp_solver_impl.h`). The public
calls are in `sqp/sqp_solver_handle.cpp`, the checks of the options in `sqp/sqp_options.cpp`. Files
of this folder are named alone; others by their path below `src/` or `include/hven/`.

Names that the code uses in many places:
- major iteration: one iteration of the SQP method, as distinct from those inside a QP engine
- `st`: the state of the whole solve, `mj`: that of one major iteration (`sqp_solver_state.h`)
- `seam`: evaluates the problem and builds its subproblems, in the units of the solve. A "test
  seam" is something else: a hook that exists in test builds only
- `bridge`: writes a QP with the quasi-Newton matrix as a larger sparse QP, and maps its answer back

## The method, in order

1. The `solve` functions of `SqpSolverImpl` and the loop over the iterations: `sqp_solver.cpp`.
2. With variable scaling on, the solve can run in scaled variables: `sqp_scaled_solve.cpp`
   (factors: `compute_column_scaling` in `sqp/problem_scaling.cpp`).
3. Start: how much of a warm start is used, the start point and its move into the bounds, scaling
   of objective and rows, the evaluation there: `sqp_start.cpp`.
4. One iteration: `run_major` in `sqp_major.cpp` lists its steps.
5. Values, KKT residuals and bound multipliers at a point: `sqp_evaluation.cpp`.
6. May the solve end here, or must it? `sqp_termination.cpp`, see below.
7. The QP subproblem: rebuilt or kept, dependent equality rows left out, regularization, a
   subproblem that was asked before: `sqp_subproblem.cpp` (quasi-Newton: `sqp/quasi_newton/`).
   How accurately the active-set kernel must meet the rows of this QP is set there too, in
   `set_qp_overrides`.
8. An engine solves it: `sqp_qp_engines.cpp`, see below.
9. Trial point, its judgement, second-order correction, trust region, and the best point so far:
   `sqp_major.cpp` (default acceptance test: `sqp/globalization/funnel.cpp`). The decrease that the
   judgement expects is computed by `predicted_decrease` in `sqp_evaluation.cpp` (quasi-Newton:
   `sqp/quasi_newton/`).
10. Restoration, a solve that works on the constraint violation in place of the objective. Whether
    it is allowed, and whether the solve goes on from its point: `sqp_restoration.cpp`.
11. Taking an accepted step, or taking it back (`roll_back_nonfinite_step`): `sqp_major.cpp`.
12. The result and the warm start handed back: `sqp_termination.cpp`.

History rows, trace lines, callback events and many of the counters: `sqp_record.cpp`.

## Which engine solves the subproblem?

`dispatch_subproblem` in `sqp_qp_engines.cpp` chooses by the option `qp_mode`:
- `kWalk`, the default: the active-set kernel, or the older active-set walk where
  `experimental.sqp.active_set_kernel` is false or another option needs the walk. Which of the two
  is set from the options before the loop, in `solve_impl` of `sqp_solver.cpp`.
- `kSsn`: semismooth Newton. Without a usable answer the walk is next.
- `kIpqp`: interior point. What can follow it is in `route_through_ipqp_tier`.

## What happens when a subproblem fails?

- In which order the step of the failed solve, the elastic ladder, another solve and a restoration
  are tried: `route_failed_qp_answer` in `sqp_major.cpp`.
- The last point of the failed solve can still be judged as a trial step: `offer_failure_step` in
  `sqp_major.cpp`.
- The elastic ladder, which puts a price on violated rows, and when it is entered:
  `sqp_elastic_ladder.cpp`. It calls some engines itself. `sqp_major.cpp` can refuse its answer.
- Which retry comes next, and what follows when none is left: `sqp_qp_failure.cpp`.

## What ends a solve?

- A point that passes the first-order test. With the active-set kernel and exact second derivatives,
  and not inside a restoration, the solve can first look for a way down by negative curvature there
  (`ask_at_end`). If it goes on, it keeps the point in case nothing lower is reached.
- A limit on iterations, work or time, or a stop request. A stop is read again while a subproblem is
  solved and before an accepted step is taken.
- No progress: the same subproblem again, or the smallest trust region, can end the solve.
- A failure with no way on: of an evaluation, a subproblem or a restoration.

Most of this is in `sqp_termination.cpp`, with the result and the choice of the last or the best
point. Some ends are decided where they come up: in `sqp_major.cpp`, `sqp_subproblem.cpp` and
`sqp_qp_failure.cpp`, and the end as infeasible in `sqp_restoration.cpp`, where it is measured. The
loop in `sqp_solver.cpp` compares a new end with a kept one once more after the last measurement:
in `sqp_termination.cpp` this would make that file and `sqp_scaled_solve.cpp` call each other.

## Private headers, and files that call each other

Small tools: `sqp_solver_internal.h`. What a file offers to the others: `sqp_elastic_ladder.h`,
`sqp_evaluation.h`, `sqp_qp_engines.h`, `sqp_record.h`, `sqp_start.h`, `sqp_subproblem.h`.
Two groups of files call each other. A whole solve can run inside a solve: `sqp_solver.cpp`,
`sqp_major.cpp`, `sqp_restoration.cpp`, `sqp_scaled_solve.cpp`. The elastic ladder uses the engines,
and the interior-point path can use the ladder: `sqp_qp_engines.cpp`, `sqp_elastic_ladder.cpp`.

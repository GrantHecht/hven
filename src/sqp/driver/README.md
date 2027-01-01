# The SQP driver

The files of this folder implement `SqpSolverImpl`, declared in `detail/sqp/sqp_solver_impl.h`.
Files of this folder are named alone; others by their path below `src/` or `include/hven/`.

Names that the code uses everywhere:
- major iteration: one iteration of the SQP method, as distinct from those inside a QP engine
- `st`: the state of the whole solve, `mj`: that of one major iteration (`sqp_solver_state.h`)
- `seam`: evaluates the problem and builds its subproblems, in the units of the solve. A "test
  seam" is something else: a hook that exists in test builds only
- `bridge`: writes a QP with the quasi-Newton matrix as a larger sparse QP, and maps its answer back

## The method, in order

1. Public calls and options, and the loop over the iterations: `sqp_solver.cpp`.
2. With variable scaling on, the solve runs in scaled variables: `sqp_scaled_solve.cpp`
   (factors: `compute_column_scaling` in `sqp/problem_scaling.cpp`).
3. Start: how much of a warm start is used, the start point and its move into the bounds, scaling
   of objective and rows, first evaluation: `sqp_start.cpp`.
4. One iteration: `run_major` in `sqp_major.cpp` lists its steps.
5. Values, KKT residuals and multipliers at a point: `sqp_evaluation.cpp`.
6. May the solve end here, or must it? `sqp_termination.cpp`, see below.
7. The QP subproblem: rebuilt or kept, dependent equality rows left out, regularization, a
   subproblem that was asked before: `sqp_subproblem.cpp` (quasi-Newton: `sqp/quasi_newton/`).
8. An engine solves it: `sqp_qp_engines.cpp`, see below.
9. Trial point, its judgement, second-order correction, trust region, best point so far:
   `sqp_major.cpp` (acceptance test: `sqp/globalization/funnel.cpp`).
10. Restoration, a solve that only lowers the constraint violation. Whether it is allowed, whether
    the solve goes on from its point, whether it ends as infeasible: `sqp_restoration.cpp`.
11. Taking an accepted step (`commit_step`), or taking it back where the model turns out to have no
    finite derivatives (`roll_back_nonfinite_step`): `sqp_major.cpp`.
12. The result and the warm start handed back: `sqp_termination.cpp`.

Counters, history rows, trace lines, callback events and printed lines: `sqp_record.cpp`.

## Which engine solves the subproblem?

`dispatch_subproblem` in `sqp_qp_engines.cpp` decides by the option `qp_mode`:
- `kWalk`, the default: the active-set kernel, or the older active-set walk where
  `experimental.sqp.active_set_kernel` is false or another option needs the walk.
- `kSsn`: semismooth Newton. Without a usable answer the walk solves the subproblem.
- `kIpqp`: interior point. Where it meets negative curvature, semismooth Newton goes on from its
  point, and after that the walk.

## What happens when a subproblem fails?

- In which order the step of the failed solve, the elastic ladder, another solve and a restoration
  are tried: `route_failed_qp_answer` in `sqp_major.cpp`, because it judges steps and starts
  restorations.
- The elastic ladder solves the subproblem with a price on violated rows, and raises the price step
  by step. Whether it is entered and whether its answer can be used: `sqp_elastic_ladder.cpp`.
- Which retry comes next, and what follows when none is left: `sqp_qp_failure.cpp`.

## What ends a solve?

- A point that passes the first-order test. With the active-set kernel and exact second
  derivatives the solve first looks for a descent direction of negative curvature there
  (`ask_at_end`). If it finds one, it goes on and keeps the point, in case nothing lower is reached.
- A limit on iterations, work or time, or a stop request, read before a subproblem is built. A stop,
  and with the active-set kernel the time limit, also cut a subproblem short; a stop is read once
  more before an accepted step is taken.
- No progress: the same subproblem again, or the smallest trust region.

All this is in `sqp_termination.cpp`. There `returns_best_point` decides for every end without an
answer whether the last or the best point is returned. Only the end as infeasible is in
`sqp_restoration.cpp`.

## Private headers, and files that call each other

Small tools: `sqp_solver_internal.h`. What a file offers to the others: `sqp_elastic_ladder.h`,
`sqp_evaluation.h`, `sqp_qp_engines.h`, `sqp_record.h`, `sqp_start.h`, `sqp_subproblem.h`.
- A whole solve runs inside a solve: `sqp_solver.cpp`, `sqp_major.cpp`, `sqp_restoration.cpp`
  and `sqp_scaled_solve.cpp`.
- The elastic ladder is solved on the engines, and the interior-point path falls back on the
  ladder: `sqp_qp_engines.cpp` and `sqp_elastic_ladder.cpp`.

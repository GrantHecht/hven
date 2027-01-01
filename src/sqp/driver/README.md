# The SQP driver

The files of this folder implement `SqpSolverImpl`, declared in `detail/sqp/sqp_solver_impl.h`.
Files of this folder are named alone; others by their path below `src/` or `include/hven/`.

## The method, in order

1. Public calls and options: `sqp_solver.cpp`.
2. With variable scaling on, the solve runs in scaled variables: `sqp_scaled_solve.cpp`
   (factors: `compute_column_scaling` in `sqp/problem_scaling.cpp`).
3. Start of a solve: the caller's warm start, start point, scaling of objective and rows,
   first evaluation: `sqp_start.cpp`.
4. Loop over the iterations: `sqp_solver.cpp`. One iteration: `run_major` in `sqp_major.cpp`.
5. Values, KKT residuals and multipliers at a point: `sqp_evaluation.cpp`.
6. May the solve end here? `sqp_termination.cpp`.
7. The QP subproblem: `sqp_subproblem.cpp` (quasi-Newton matrix: `sqp/quasi_newton/`).
8. An engine solves it, see below.
9. Trial point, its judgement, the trust region: `sqp_major.cpp` (acceptance test:
   `sqp/globalization/funnel.cpp`). Second-order correction: decided there, solved in
   `sqp_subproblem.cpp`.
10. Restoration, a solve that only lowers the constraint violation: `sqp_restoration.cpp`.
11. Taking an accepted step: `commit_step` in `sqp_major.cpp`.
12. The result and the warm start handed back: `sqp_termination.cpp`.

Counters, history rows, trace lines, callback events and printed lines: `sqp_record.cpp`.

## Which engine gets the subproblem?

`dispatch_subproblem` in `sqp_major.cpp` decides. The active-set and the kernel engine are called
from `sqp_subproblem.cpp`, the semismooth-Newton and the interior-point engine from
`sqp_qp_engines.cpp`. The choice stands above both files: in `sqp_qp_engines.cpp` it would close a
circle, because `sqp_subproblem.cpp` calls that file. The engines themselves are in `qp/`.

## What happens when a subproblem fails?

`route_failed_qp_answer` in `sqp_major.cpp` decides what is tried: the elastic ladder
(`sqp_elastic_ladder.cpp`), the step of the failed solve itself, another solve, a restoration. The
step comes before the ladder where the kernel engine failed.
It stands there because it judges steps and starts restorations. Which retry comes next, and what
follows when none is left, is decided in `sqp_qp_failure.cpp`.

## State and private headers

- State of a solve and of one iteration: `sqp_solver_state.h`.
- Small tools for all files: `sqp_solver_internal.h`.
- What a file offers to the others: `sqp_elastic_ladder.h`, `sqp_evaluation.h`, `sqp_qp_engines.h`,
  `sqp_record.h`, `sqp_start.h`, `sqp_subproblem.h`.

## Files that call each other

- A whole solve runs inside a solve: `sqp_solver.cpp`, `sqp_major.cpp`, `sqp_restoration.cpp`
  and `sqp_scaled_solve.cpp`.
- The elastic ladder is solved on the engines, and the interior-point engine falls back on the
  ladder: `sqp_qp_engines.cpp` and `sqp_elastic_ladder.cpp`.

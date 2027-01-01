# The SQP driver

The files of this folder implement `SqpSolverImpl`, declared in `detail/sqp/sqp_solver_impl.h`.
Files of this folder are named alone; others by their path below `src/` or `include/hven/`.

## The method, in order

1. Public calls, options, taking in a warm start: `sqp_solver.cpp`.
2. With variable scaling on, the solve runs in scaled variables: `sqp_scaled_solve.cpp`
   (the column factors are computed by `compute_column_scaling` in `sqp/problem_scaling.cpp`).
3. Start of a solve: warm-start checks, start point, objective and row scaling
   (`sqp/problem_scaling.cpp`), first evaluation: `sqp_start.cpp`.
4. The loop over the iterations: `sqp_solver.cpp`. One iteration: `sqp_major.cpp`.
5. Values, KKT residuals and prices at a point, the screens of a subproblem's data and the
   projection onto its box: `sqp_evaluation.cpp`.
6. Tests of whether the solve may end here: `sqp_termination.cpp`.
7. The QP subproblem: `sqp_subproblem.cpp` (quasi-Newton matrix: `sqp/quasi_newton/qn_models.cpp`,
   `sqp/quasi_newton/lbfgs_damped.cpp`).
8. Which engine gets it is decided by `dispatch_subproblem` in `sqp_major.cpp`. It stands there
   because the engines it chooses between are called from two files: in `sqp_qp_engines.cpp` it
   would have to call the walk in `sqp_subproblem.cpp`, which itself calls `sqp_qp_engines.cpp`.
   Its solution: by the walk or the kernel from `sqp_subproblem.cpp`; by the semismooth-Newton or
   interior-point engine through `sqp_qp_engines.cpp`. The engines themselves are in `qp/`.
9. No usable answer: the order of what is tried (the failed step itself, the elastic ladder, a
   retry, a restoration) is in `route_failed_qp_answer` in `sqp_major.cpp`, because it judges steps and
   starts restorations; which retry comes next, and what follows when none is left, is decided in
   `sqp_qp_failure.cpp`.
10. Elastic form of a subproblem, and why one goes there: `sqp_elastic_ladder.cpp`.
11. Trial point, its verdict and a smaller trust region: `sqp_major.cpp`
    (`sqp/globalization/funnel.cpp`).
12. Second-order correction: decided in `sqp_major.cpp`, solved in `sqp_subproblem.cpp`.
    The elastic, correction and restoration problems are built in
    `sqp/globalization/soc_elastic_restoration.cpp`.
13. Restoration phase, a solve of the feasibility problem: `sqp_restoration.cpp`.
14. Commit of an accepted step and growth of the radius: `sqp_solver.cpp`.
15. End tests, the kept end, the result and the warm start handed back: `sqp_termination.cpp`.

Counters, history rows, trace lines, callback events and printed lines: `sqp_record.cpp`.

## State and private headers

- State of a solve and of one iteration: `sqp_solver_state.h`.
- Test seam macros and `emit_message`: `sqp_solver_internal.h`.
- What a file lends to other files of the folder: `sqp_elastic_ladder.h`, `sqp_evaluation.h`,
  `sqp_qp_engines.h`, `sqp_record.h`, `sqp_start.h`, `sqp_subproblem.h`.

## The two cycles

- A whole solve runs inside a solve: `sqp_solver.cpp`, `sqp_major.cpp`, `sqp_restoration.cpp`
  and `sqp_scaled_solve.cpp` call each other.
- A rung of the elastic ladder is solved on an engine, and one engine's route falls back on the
  ladder: `sqp_qp_engines.cpp` and `sqp_elastic_ladder.cpp` call each other.

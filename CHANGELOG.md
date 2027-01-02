# Changelog

## Unreleased

#### What changes for you

- A `hven::linear::SymmetricFactor` that was moved from now answers as one without an analysis
  for every member. Before, most members of a moved-from factor that had used dense
  factorization read through a null pointer, and could end the process.
- SQP: clearing the iteration callback from inside it during a feasibility restoration no longer
  makes `solve()` throw `std::bad_function_call`, and asking for a smaller payload (or the top
  level only) from inside the callback now holds from the next event, restoration included.
- SQP with column scaling: a `SolveBudget` below 1 is now refused before your model is evaluated.
- Interior-point engine: a solve ends `infeasible` only if the point passes a test of the
  violation: within the variable bounds and the test's per-variable step lengths, no step reduces
  the sum of the linearized constraint violations by more than 1%. Before, it was enough that
  restoration had converged, which can happen on a feasible problem whose constraints are in small
  units. Where the test fails, the solve ends `stalled` (stop reason `kStageStalled`) and the
  message says that the point looks locally infeasible but could not be confirmed. Some infeasible
  problems end so too. The path of the solve is unchanged; with `common.return_best` set to
  `kOnAnyNonOptimal`, a solve that now ends `stalled` returns its best point, except in the cases
  given there ([what the test reads](docs/statuses.md#kinfeasible-certified-or-not)).
- SQP: a solve no longer ends `optimal` or `infeasible` with an infinite `x`, nor `infeasible` with
  an infinite bound multiplier. With column scaling, a point that is infinite in your variables is
  now treated like one where your model cannot be evaluated, and your model is not called there.
  Without column scaling, a test at the end of a feasibility restoration could ask your model at an
  infinite point. `solve()` could then throw `std::invalid_argument` although your start was finite,
  or end `infeasible` on what your model answered there. That test no longer asks your model at such
  a point and no longer moves to one. All this can happen where a variable comes near the largest
  number a double can hold and the model stays finite at infinity, and for the multiplier where
  constraint derivatives are that large.
- SQP: once a `kStop` or `kStopReturnBest` from your iteration callback has taken effect, what the
  callback returns on later rows changes nothing. Previously, a different answer on a later row could
  change the returned point.
- SQP: `evals_full + evals_values` missed a model evaluation when the callback or a trace sink
  ended the solve at the row of an accepted step, and when a zero step put equality rows that had
  been left out back into the subproblem. An exception out of your model could also leave out the
  trial evaluation it came out of, and one that ended the solve could leave out the evaluations
  spent on the column factors; the latter are now missing only where the exception comes out of the
  last measurement and the solve returns an earlier end. Where data of the subproblem was not finite at a point outside a
  bound by rounding, a failed evaluation of the values at the point moved onto the bound was counted
  as one with derivatives.
- SQP with `project_start_point = false`: data of the subproblem that is not finite, for example
  the Hessian, at a start outside a bound by rounding makes the solve move the start onto the bound.
  Where the solve ends in that same iteration on a value that is not finite there, the result's
  message says that the start was moved.
- SQP with column scaling: `acceptable` now reads the misses of the variable bounds in your units.
  A point inside the acceptable tolerances in your units could end `numerical_error` or `stalled`
  because a column factor below 1 made its miss look larger.
- Interior-point engine, experimental `ipm.relax_inequality_rows`: a solve no longer ends `optimal`
  when an inequality row is violated, as you declared it, by more than `feasibility_tol`. The row
  relaxation is capped by `feasibility_tol`, and a refused point's message says why.
- Interior-point engine: the reported value of an inequality row, and the tests made with it, now
  include the small shifts a very small slack's bound can get (about 1e-12 each). On a row scaled
  down strongly by the experimental `ipm.gradient_scaling` the missing shifts could reach the
  tolerance.
- Interior-point engine, MKL: the default `linear.dense_policy` (`kAuto`) now looks at the entries
  of the KKT system as well as at its dimension. Some sparse systems of dimension 167 or less now
  use sparse factorization, and full systems through dimension 220 use dense factorization (before:
  dense through 167, whatever the entries). Such solves can differ in their last digits and
  sometimes in iteration count. `kAlways` and `kNever` are as before.
- Interior-point engine, Accelerate: the default `linear.dense_policy` (`kAuto`) now looks at the
  entries of the KKT system as well as at its dimension. It uses dense factorization when the KKT
  dimension is at most 2000 and `n(n+1)/2 <= 500 + 4*nnz`, with `n` the KKT dimension and `nnz`
  the stored entries in one triangle including the diagonal. Some sparse systems of small dimension
  use sparse factorization, and systems with many entries use dense factorization through
  dimension 2000 (before: dense through 167, whatever the entries). Such solves can differ in their
  last digits and sometimes in iteration count. `kAlways` and `kNever` are as before. The SQP
  solver is not affected.
- Interior-point engine: `common.threads` is now 0 by default (was 8). 0 chooses the smaller of
  `HVEN_DEFAULT_IPM_THREADS` (8) and the physical cores this process may use (CPU affinity
  counted, hyperthreads not), with at least 1. The constructor no longer lowers a count you set.
  MKL's sparse factorization has had a limit of its own since 0.2.4.
- The vendored Eigen moves from the 5.0.1 release to commit `485da515a` of Eigen's master branch
  (2026-12-31). It is a development snapshot, not an Eigen release, and its version macros still
  say 5.0.1 (`EIGEN_VERSION_STRING` is `5.0.1-dev+master`), so they do not tell the two apart.
- If your program has its own `Eigen3::Eigen` target, hven's installed headers are compiled against
  that one. Build hven and your program with the same Eigen: Eigen's templates are header code, and
  two copies in one program are not supported. Use commit `485da515a`.
- Dense linear algebra rounds differently at this commit, so a solve can differ from 0.2.4 in the
  last digits and, through them, in its path.
- Eigen renamed `unsupported/` to `contrib/`. `<unsupported/Eigen/...>` includes still work, and an
  installed hven now has both directories.
- Other changes of Eigen's can reach your own code. Among them: `LDLT` picks its pivots
  differently, and assigning to a writable `Ref<SparseMatrix>` no longer compiles. Eigen's
  `CHANGELOG.md` lists them under "Unreleased".
- A wheel build (`-DBUILD_HVEN_WHEEL=ON`) no longer turns link-time optimization on. It is set by
  `HVEN_LINK_TIME_OPT` alone, off by default, as in every other build. To build as before, pass
  `-DHVEN_LINK_TIME_OPT=ON`.
- The interior-point solver no longer ends `infeasible` once it has evaluated a point that meets
  your constraints and bounds within `feasibility_tol`. It then ends `stalled` with stop reason
  `kNone`, as the SQP solver does, and the message says so. The returned point can still violate
  the constraints ([known limitation 38](docs/known-limitations.md)). The path of the solve is
  unchanged; with `common.return_best` set to `kOnAnyNonOptimal`, a solve that now ends `stalled`
  returns its best point as every other stalled solve does, where an `infeasible` end returned the
  last one, except in the cases given there
  ([what the test reads](docs/statuses.md#kinfeasible-certified-or-not)).
- Interior-point engine: a change through `set_options` of `linear.dense_policy`, or of
  `common.threads` under `linear.conditional_reproducibility` (MKL), now takes effect on the next
  solve of the same program. Before, that solve kept the old factorization setup.
- Option descriptions of both engines that were untrue or incomplete are corrected; no default and
  no option name changes.
- SQP with the active-set kernel: a stop request or the time limit is now also seen at the start of
  a subproblem and while a finished point is judged, so a solve ends sooner after it. An answer that
  was already judged is kept.
- If your functions throw on several worker threads, an exception that is not an evaluation error is
  now always the one you get, however many evaluation errors came before it.
- Interior-point engine, macOS 15 and later: a solve puts back the calling thread's Accelerate
  threading mode. Before, it stayed as the solve had set it.
- Some measures of error lost a NaN and read as small. It takes numbers that overflow: products
  beyond about 1.8e308. Interior-point engine, sparse factorization: the check of a step by its
  residual (`ipm.step_residual_test`) now sees the NaN and analyzes the matrix again, where it
  could keep the step before. Such a solve can take longer, and one that ended `diverging` can now
  end with another status. SQP with `qp_mode = kSsn`: the engine no longer calls a subproblem
  solved on such a reading. SQP with the active-set walk (`sqp.active_set_kernel` set to `false`):
  it no longer prefers a point on one. The last check of a subproblem's answer, which the default
  QP engine and the walk share, now takes a sum exactly where it overflows; before, it could pass
  a violated row there, or refuse a right answer. Interior-point engine: multipliers that are NaN
  at the return from a feasibility restoration are set to 1, like multipliers that are too large;
  before, such a solve could end `diverging`. Some measures of the older QP engines are not covered
  yet.
- SQP engine: a new experimental key, `sqp.first_violation_limit`, sets the floor of the funnel's
  first width, `max(limit, 1.25 h0)`, h0 the sum of the constraint violations at the start
  (variable bounds not included). Its default is 100, so an unset key leaves the solve unchanged.
  A smaller value keeps the iterates of a good start closer to the constraints. With
  `advanced.make_strategy` set the main solve does not read the key.
- SQP engine: a new experimental key, `sqp.estimate_initial_multipliers`, estimates the
  multipliers by least squares at a cold start with exact Hessians and no supplied multipliers
  before the first step. All equalities and the inequalities that are active within
  `feasibility_tol` or violated take part; variables at a bound are left out. An estimate whose
  largest entry in IPOPT's scaling (in your units) is above 1000, is not finite, or does not
  lower the stationarity is refused. It costs one factorization, and one more each time
  inequalities with a negative multiplier are dropped, at most nine. Its default is false, so an
  unset key leaves the solve unchanged.

#### Internal

- Use saved ABI manifests for v0.2.2, v0.2.3 and v0.2.4 and test the tag-free library rule in
  ctest.

## 0.2.4 — a thread limit and a serial solve for MKL's sparse factorization

#### What changes for you

- MKL: a sparse factorization now uses at most 6 threads, in both engines and in
  `SymmetricFactor`, and its analysis, its numeric phase and its solves are all given one count.
  You can still set any count, with no error and no warning; a higher count than 6 gives the sparse
  factorization nothing more in hven, and the dense factorizations that take the count are given it
  as you set it ([concurrency.md](docs/concurrency.md#how-many-threads-a-factorization-uses)).
  The limit is for Pardiso only.
  Another count takes effect through a new symbolic analysis: at the next `solve()` of a solver, or
  at the next `factorize()` of a `SymmetricFactor`, whose `session_id()` then changes; a `solve()`
  of that `SymmetricFactor` before it keeps the old count. This is for three faults we observed
  with MKL 2026.2 and whose cause we do not know, so it holds with every MKL version:
  - On 8 threads the factorization itself could be wrong on some matrices, with no error reported;
    at 4 to 7 threads we saw it on one exactly singular matrix (a dependent constraint) and on no
    other. Eight threads was the interior-point engine's default in 0.2.3 on a machine with at least
    eight cores, so this could happen without setting anything.
  - A factorization on fewer threads than its analysis had run on could be wrong, crash or never
    end. A solver or a `SymmetricFactor` that kept its analysis came to that when the count was
    lowered after a solve.
  - In earlier versions a factorization could also be wrong or crash when the solve before it had
    run inside a parallel region.

  A call from inside an OpenMP parallel region of MKL's own runtime led to the second fault as
  well, since MKL can get fewer threads there than it asks for. The count is now 1 inside such a
  region, also where nested regions are allowed, so a sparse factorization there runs on one
  thread, with a new analysis when one solver or `SymmetricFactor` on more than one thread enters or
  leaves the region. The
  count is 1 as well while that runtime adjusts the number of threads itself (`OMP_DYNAMIC`).
  A solve alone inside such a region, or under `OMP_DYNAMIC`, takes no analysis, but the next
  factorization after it takes a new one.

  None of this covers Windows with MKL's TBB layer (`MKL_USE_TBB`). By Intel's documentation MKL
  ignores the thread counts hven sets there, so hven cannot limit Pardiso. We have not tested that
  layer for these faults; use MKL's Intel OpenMP layer or its sequential one.

  The analyses that another count costs are in the results: `kkt_analyses_total` and the
  `symbolic_analyses` counters, except those of the dense arm's sparse fallback, which they do
  not count.

  Where you had more than 6 threads, large problems can take longer, and results can differ from
  before in the last digits and sometimes in iteration count. The interior-point engine's default
  count is still 8, of which the sparse factorization is given at most 6. The dense factorizations
  and Accelerate are as before.
- MKL: the forward and backward solve of a sparse factorization is now serial by default. With
  weighted matching, a parallel solve with a single right-hand side was observed to return wrong
  solutions from 4 threads up on a few matrices, although the factorization was right, with every
  MKL version we tried, 2025.3 to 2026.3. On large systems the serial solve costs time. On the
  interior-point engine `linear.solve_parallelism` is now `kSequential` by default (was
  `kAdaptivePartitioning`), and you can set `kAdaptivePartitioning` for the parallel solve. For
  `SymmetricFactor`, and so the SQP engine, the solve is serial where it runs on more than one
  thread and no `solve_parallelism` is set; the SQP engine has no option for it. The serial default
  holds for every solve, with several right-hand sides too; the evidence is about single ones. A
  value you set is used as it is. Only Pardiso is concerned; Accelerate is unchanged. Such solves
  can differ from before in the last digits. On one thread, where the interior-point engine now asks
  for the serial solve too, results stayed the same to the last bit in about 16,500 solves we
  compared; that is measured, not promised.
- `SymmetricFactor`, MKL, sparse factorizations: `threads()` is now the count you set, and
  `set_threads` no longer changes the count of other owners of a shared factorization (on the dense
  arm it still does). With
  `conditional_reproducibility_threads` above 0, MKL is given the count the analysis runs on as the
  count to reproduce, whatever positive value you set. A reproducibility count of 8 was observed
  to be wrong on fewer threads too, and 0.2.3 gave MKL the count `SymmetricFactor` asked to
  reproduce as it was, whatever `threads` was.

## 0.2.3 — the active-set QP kernel and repaired verdicts

#### What changes for you

**Defaults**
- SQP: the quadratic subproblems are now solved by the active-set kernel, with exact and with
  quasi-Newton Hessians, and no longer by the walk. Iterates, iteration counts and sometimes the
  status or the local solution of your solves change
  ([details](#the-active-set-qp-kernel-now-the-default)). To get the walk back, set
  `options.experimental.set("sqp.active_set_kernel", "false")`. Solves that set another `qp_mode`
  or an option that only the walk has keep the QP engine they had.
- SQP: `common.max_iterations` is now 1000 (was 100). A solve that stopped there can now go on and
  succeed, or take up to ten times as many iterations. Set it to 100 for the old limit. The
  interior-point engine already had 1000 for each phase.
- hven is now compiled without fast-math: `HVEN_FP_MODE` is `STRICT` (was `SAFER_FAST`). Any solve
  can differ in its last digits and iterations, and in borderline cases in its status. Configure
  hven with `-DHVEN_FP_MODE=SAFER_FAST` for the old floating-point mode.

**Options gone or new**
- Four experimental keys are gone. All were off by default. Setting one by name now
  throws `std::invalid_argument`, which names it as removed, and the typed form, such as
  `set<experimental::SqpTrustRegionReset>(...)`, no longer compiles:
  - `sqp.trust_region_reset`: an accepted step carries its trust radius on.
  - `sqp.row_scaling_power_of_two`: row factors are used as computed.
  - `sqp.restoration_slack_reset`: a trial step refused in restoration stays refused.
  - `sqp.restoration_proximity`: restoration minimizes the constraint violation alone.
- `HVEN_FP_MODE=FAST` is gone. A solve could end with a false `optimal` in such a build. A
  parent project that sets `HVEN_FP_MODE` itself before `add_subdirectory` keeps its mode, and
  `FAST` there now stops the configure.
- Four experimental keys are new:
  - `sqp.active_set_kernel` selects the QP engine. See Defaults above.
  - `sqp.certify_second_order`: that solver also tries a second-order proof.
  - `sqp.relative_optimality_test`: a weaker test for `optimal`.
  - `ipm.violation_limit_factor`: how far the interior point's filter line search lets the
    constraint violation grow, relative to its start (default 1e4, as before). A smaller value can
    help where violating the constraints lets the objective improve without limit.

**Results that can differ**

"Restoration" is the phase in which a solve only reduces the violation of the constraints. Statuses
are written as hven prints them: `optimal` is `SolveStatus::kOptimal`.
- *Interior point, bounds above about 100 in magnitude* (at the default options).
  `bound_relax_factor` now moves no bound by more than `common.feasibility_tol`, nor by more than
  1e-4 (beyond rounding), and no option brings the old move back. `x`, `f` and iterations change.
  With active bounds from about 1e9 on, a solve usually ends `acceptable`, from about 1e11 on
  `stalled` or at the limit. It can end `stalled` if no point is strictly feasible. An infeasible
  problem with bounds from about 1e7 on often runs to the limit.
- *Interior point, `objective_scale` other than 1.* `optimal` and `acceptable` are now also tested
  in your units. With a factor below 1 a solve can take more iterations or end with another status.
  With `ipm.gradient_scaling`, your `barrier_min` now holds where the whole factor is 1 or more.
- *Interior point, restoration.* Some solves ended `optimal` or `acceptable` on entering
  restoration. They now go on. An `infeasible` at a point that meets your constraints and bounds is
  now `stalled`.
- *Interior point, feasibility phases* (`IpmPhase::kSolve`) with variable bounds. Such a phase can
  end sooner, at another point and nearer to a bound, or end `optimal` or `acceptable` where it ran
  to the limit. A `kOptimize` phase after it in the same solve starts from that point.
- *Interior point, `common.return_best`.* More points are compared, so another one can be returned.
  With several phases, the next phase starts at the returned point and can end otherwise.
- *SQP with variable bounds.* `optimal` now also limits a bound's multiplier times the distance to
  that bound. Some solves take more iterations or end at another point, `stalled` or at a limit.
  Variables near a bound can be moved onto it at the end, also in a warm start that reports 0
  iterations. Some `acceptable` ends now keep the status they failed with.
- *SQP, scaled* (automatic for badly scaled variables: `column_scaling = kAuto`). Every component of
  the stationarity must now meet the tolerance in your units, and constraints are read in your units
  on the way too. Most solves end as before. Others go on to a better point, or change between
  `optimal`, `acceptable`, `stalled`, `numerical_error`, `infeasible` and a limit.
- *SQP, `infeasible`.* Several causes of a wrong `infeasible` are repaired, at the cost of some
  correct ones. Such a solve can now end `optimal`, `stalled`, `numerical_error`, `acceptable` or at
  a limit. Some solves that ended `optimal` after a restoration now fail or run to the limit.
- *SQP, `infeasibility_certified`.* True now means a proof that the constraints, linearized at the
  returned point, have no solution within the bounds. That proves your problem infeasible only if
  its equalities are affine, its inequalities convex and your values exact. A result that said true
  can now say false, also for an infeasible problem, above all where variables have no bounds.
- *SQP, failed restoration.* The solve now returns the point of smallest violation in the whole
  restoration, or the point it began at if none is better. It can therefore end `acceptable`.
  Only one point is kept: if your objective or its gradient is not finite there, the point
  restoration began at is returned, also where another one was better
  ([known limitation 47](docs/known-limitations.md)).
- *SQP, linearly dependent equality constraints.* Restoration can begin earlier and take another
  path, and the solve can end with another status.
- *SQP, steps too small to matter.* With the default `qp_mode`, a solve that keeps asking the same
  QP subproblem now ends `stalled` early, not at the limit. Where only the stationarity fails, the
  multipliers are estimated once more, and the solve can end `optimal`.
- *SQP, quasi-Newton* (`hessian_mode = kLbfgsDamped`). The rules for resetting the matrix and for
  refusing an update changed, so some solves take another path.
- *SQP, warm start with scaling.* Row and objective factors now come from the point where the solve
  starts, not from `x0`, so the path and the end can differ.

**What to do**
- Solve again if you rely on one of these results of 0.2.0 to 0.2.2. The faults below say more.
  - Interior point: `optimal` with `feasibility` NaN or above `common.feasibility_tol`; `acceptable`
    with `feasibility` NaN or above `termination.acceptable_inequality_tol`, with
    `counters.restoration_entries` above 0, or with `common.return_best = kOnAnyNonOptimal`.
  - Interior point: `optimal` or `acceptable` with `objective_scale` below 1, or with
    `advanced.watchdog` on (as in the preset `soc_recovery_l1`); and `infeasible` at a point that
    meets your constraints and variable bounds.
  - SQP: `optimal` or `acceptable` where the result's `stationarity`, `feasibility` or
    `complementarity` (not those in `convergence`) is NaN or above its tolerance (`common.*_tol` or
    `termination.acceptable_*_tol`), or `counters.diagnostics.nonfinite_box_projections` is above 0.
  - SQP: every `infeasible`, also with `infeasibility_certified` true.
  - Any result of a build with `HVEN_FP_MODE=FAST`, of a program built with `-ffinite-math-only`, or
    of a solve during which the same solver or the same `Problem` was used for another solve.
- If the last phase that ran was an `IpmPhase::kSolve` phase, `optimal` and `acceptable` say only
  that the constraints hold. Use `kOptimize` where you need optimality.
- Remove the four keys above. Configure an old build directory afresh, or it keeps its old mode.
- Check your compile flags against the rules on `-ffinite-math-only`, and on fast-math in
  `add_compile_options`, under "Build and platforms" below.
- Do not read `infeasibility_certified` false as "feasible": read the status and the stop reason.
  Stop reason `kRestorationSecondOrderRefuted` now comes with `numerical_error`, not `infeasible`.
- Do not call `solve()` on a solver that is running, nor `set_options` or `attach_trace` before
  `solve()` has returned, not even in `on_solve_end`: all throw `std::logic_error`. For a solve
  inside a solve, use a second solver with a second `Problem`.
- SQP: an exception of your model other than `EvaluationError` now leaves `solve()` from the
  second-order check of a restoration too. It was swallowed there.
- Update the git submodules. If you link by hand, use `-lhven -lhven_lusol`, in this order. On
  macOS, build for 13.3 or newer.

#### Faults of released versions

**A feasibility phase could run to its iteration limit near a variable bound**
- Since 0.2.0, the interior-point test for finishing a feasibility phase (`IpmPhase::kSolve`)
  could mistake a large bound multiplier for an error even when the point met the constraints.
  The default barrier rules of 0.2.0 (in its fixed mode) and of 0.2.1 and later could also stop
  reducing the barrier parameter for the same reason. From 0.2.1 on, at the default tolerances,
  a variable closer than about 0.1 to one of its bounds was enough to keep the phase from ending
  `optimal`. This is repaired: the multipliers no longer count as an error in such a phase.

**A solve could end `optimal` or `acceptable` where it was not**
- *Interior point, bounds* (0.2.0 to 0.2.2, default options). The solver moves your variable bounds
  outward a little and did not measure how far the point was outside the bounds you gave. With an
  active bound above 100 in magnitude the miss could exceed `common.feasibility_tol`: a bound of 1e8
  was missed by 1. An infeasible problem could even end `optimal`. Your own bounds are now tested.
- *Interior point, `objective_scale` other than 1* (0.2.0 to 0.2.2). Only the scaled problem was
  tested, so a small factor could make a point far from any solution `optimal`. In your units,
  `optimal` now also needs stationarity within 1 and violation and complementarity within 1e-4, and
  `acceptable` needs the `termination.acceptable_*_tol` tolerances. These limits are fixed: with a
  small factor an `optimal` point can still miss `common.optimality_tol` in your units. To hold it
  there, multiply it by the factor, and `termination.complementarity_tol` too if you set it.
- *Interior point, start of restoration* (0.2.1 and 0.2.2; 0.2.0 only with
  `advanced.restoration_mode = kL1Nested`). With loose tolerances, a point that violates your
  constraints, or a feasible one that is not stationary, could be reported just after the solve
  entered restoration. We have not seen it at the default tolerances, but they do not exclude the
  second case. The solve now goes on. Iterates of a restoration still count towards `acceptable`
  ([known limitation 3](docs/known-limitations.md)).
- *Interior point, `advanced.watchdog`* (0.2.0 to 0.2.2, off by default, on in the preset
  `soc_recovery_l1`). A result could mix `x` of one point with `f`, `g` and residuals of another,
  and so be called `optimal`. All numbers now belong to the returned `x`.
- *Interior point, `common.return_best = kOnAnyNonOptimal`* (0.2.0 to 0.2.2). The point returned
  with `acceptable` could miss the acceptable tolerances. It is now returned only if it meets them.
- *Programs compiled by clang with `-ffinite-math-only`*, which `-ffast-math` contains (seen with
  0.2.2; 0.2.0 and 0.2.1 have the same lines). In a problem built from pieces, a `VariableBound`
  with one side given could get a second side near zero: a wrong `optimal`, or `infeasible` for a
  feasible problem. An SQP solve could get a step limit that nobody set. The compilers we tried now
  keep these defaults, but the flag stays unsupported.
- *hven built with `HVEN_FP_MODE=FAST`* (0.2.0 to 0.2.2, not the default). The checks for NaN and
  infinity could be lost, and a solve could end with a false `optimal`. The mode is gone.
- *SQP, variable bounds* (0.2.0 to 0.2.2, default options). A variable within
  `common.feasibility_tol` of a bound passed however large its multiplier was: `min -1e7 x` with
  `0 <= x <= 1e-6` ended `optimal` at its start, a loss of 10. A steep constraint beside a bound
  could make a feasible problem end `infeasible`, and a failed solve could end `acceptable` far
  above its complementarity tolerance. Multiplier times distance is now tested for these verdicts.
- *SQP, scaled* (0.2.0 to 0.2.2 with scaled variables, which the default `column_scaling = kAuto`
  brings where they are badly scaled; 0.2.2 also with `row_scaling` alone, where 0.2.0 and 0.2.1 had
  no test in your units). A stationarity residual passed if it was small against the terms it sums,
  so where large terms cancel the point could be far from every solution. In all three versions the
  status could also contradict the stationarity returned with it. Every component must now meet the
  tolerance.
- *SQP, negative multipliers of inequalities* (0.2.0 to 0.2.2, default options). They are set to
  zero after the convergence test, and the returned `x`, `lambda` and `z` could then miss the
  tolerance, above all where several such constraints share a variable. `z` is now formed again and
  the point tested again. The solve ends `acceptable` or `stalled` where it fails.
- *SQP without scaling, failed restoration* (0.2.0 to 0.2.2). A solve could end `acceptable` with
  bound multipliers that miss the acceptable stationarity. The returned point is now tested.
- *SQP, a point moved back onto its bounds* (0.2.0 to 0.2.2). If the Hessian or a Jacobian is not
  finite at a point that is outside its bounds by rounding, the solve moves the point, but it kept
  the old residuals. It could end `optimal` at an infeasible point or `acceptable` at one that is
  not stationary. The residuals are now measured at the moved point.
- *`solve()` called inside its own running solve* (0.2.0 to 0.2.2). `SqpSolver` could return a wrong
  result, in rare cases `optimal` at a point that is not stationary, and `IpmSolver` could crash.
  The call now throws `std::logic_error`. A second solver on the same `Problem` can still do harm.

**A solve could end `infeasible` where it was not**
- *Interior point* (0.2.1 and 0.2.2; 0.2.0 only with a restoration mode selected). A solve could end
  `infeasible` at a point that meets your constraints, for example where their values are near 1e10.
  It now ends `stalled` there, and the message says why. A feasible problem can still end
  `infeasible` at a point that violates the constraints.
- *SQP, after a feasible point* (0.2.0 to 0.2.2). A solve could end `infeasible`, even certified, or
  `stalled`, although it had evaluated a point that meets all constraints and bounds. It can now go
  on from such a point if restoration reached it and your model can be evaluated there. If not, it
  can end `stalled`, but not `infeasible`. Points where a constraint failed do not count.
- *SQP, a constraint in a small unit, or slopes that nearly cancel* (0.2.0 to 0.2.2). Restoration
  ended where the slope of the violation was small, however large the violation was: `5e-7 x = 3e-6`
  from 0 was called infeasible. The slope must now be small against the violation too. The price is
  that correct verdicts can be lost, above all where some point nearly meets the constraints. Such
  solves often end `numerical_error` with stop reason `kRestorationNoClaim`, or `acceptable`.
- *SQP, linearly dependent equality constraints* (0.2.0 to 0.2.2). The verdict left out the
  constraints that the solver had set aside as dependent, also where they were violated. It now
  covers every constraint, in your units. Where one of those set aside is violated, restoration goes
  on over all if it can.
- *SQP, scaled variables* (0.2.0 to 0.2.2). The slope of the violation was measured in scaled
  variables, where it can be thousands of times smaller. It is now measured in your units. The solve
  can end `numerical_error` with `kRestorationNoClaim`, or `acceptable`.
- *SQP, the second-order check had not run* (0.2.0 to 0.2.2). Before `infeasible`, the engine checks
  to second order whether the violation can still fall nearby. The verdict was given even if a limit
  or a stop prevented this check, or your model could not be evaluated for it. The solve now ends
  with that limit or stop, or `numerical_error` with stop reason `kEvaluationFailure`.
- *SQP, your exception was swallowed by this check* (0.2.0 to 0.2.2). Any `std::exception` was read
  as a failed evaluation, and `infeasible` could follow. Now only an `EvaluationError` is.
- *SQP, the check had found a better point* (0.2.0 to 0.2.2). The solve could end `infeasible`
  although the check had found a lower violation nearby. It now ends `numerical_error` with
  `kRestorationSecondOrderRefuted` or `kRestorationNoClaim`, and with the latter can end
  `acceptable`. Restoration that starts again there now starts with shorter steps.
- *SQP, the point was not shown to be stationary for the violation* (0.2.0 to 0.2.2, rare). This
  happened where a satisfied constraint had a multiplier, or a variable was at a bound. The check
  now looks for a lower point there too. If it finds none, the solve ends `numerical_error` with
  `kRestorationNoClaim`, or `stalled` after a feasible point. With
  `advanced.max_restoration_escapes` at 0 or used up, an `acceptable` end can become
  `numerical_error`, and with a small `max_factorizations` the solve can now end `work_limit`.
- *SQP, a way out along a curve* (0.2.0 to 0.2.2, exact second derivatives). The check looked along
  straight lines only. It now also follows curved paths. The solve can end `optimal`, but also
  `numerical_error`, `stalled` or at a limit, and some that ended `acceptable` now fail.
- *SQP, more than 105 variables* (0.2.0 to 0.2.2). The check could miss a way down where active
  constraints depend on each other, or read a curvature that does not exist. With Intel MKL it could
  fail to decide where active constraints couple variables. These cases are repaired. With exact
  second derivatives and more than about 105 active constraints it can still miss a way down
  ([known limitation 6](docs/known-limitations.md)).
- *SQP, a constraint violated only by rounding* (0.2.0 to 0.2.2). `x^2 - 2*a*x + a^2 <= 0` with a
  large `a` can be computed as violated at `x = a`, and the solve ended `infeasible` there. With
  exact second derivatives it now ends `numerical_error` with `kRestorationNoClaim`, or
  `acceptable`. With quasi-Newton ones the fault remains.

**A solve could be lost**
- Both engines (0.2.0 to 0.2.2) evaluated your derivatives at a point you never gave, zero moved
  onto the bounds, to learn where the nonzeros are. An `EvaluationError` there ended the solve. The
  positions now come from `jacobian_structure` and `hessian_structure` alone. On a small
  problem, the counters and the model's own calls now show one Jacobian and one Hessian evaluation
  fewer: on the interior-point engine in a solver's first solve, on the SQP engine in every solve.
- Interior point (0.2.0 to 0.2.2): after your model had thrown at the start point of a first solve,
  or of the first with other fixed variables, later solves on that solver threw `std::logic_error`.
- An `EvaluationError` could leave `solve()` (0.2.0 to 0.2.2) around a restoration in both engines
  (interior point 0.2.0: only with restoration on), and in the interior-point engine also at a
  returned point or a second evaluation of the start point. The solve now returns with a status. It
  still leaves `solve()` from the first evaluation of the start point, on the interior-point engine
  up to and including the first iteration's.
- SQP, scaled (0.2.0 to 0.2.2): if the last measurement of the returned point failed, the error left
  `solve()`, or the solve ended `optimal` with NaN residuals. The result now keeps the point
  reached, and `optimal` becomes `numerical_error`, as does `infeasible` if the constraints failed.
- SQP, warm start (0.2.0 to 0.2.2): your model was evaluated at the `x0` argument, which a warm
  start otherwise ignores, and for the exported warm start. An `EvaluationError` there left
  `solve()`. The structure you declare is now used instead.
- SQP (0.2.0 to 0.2.2): an exception inside a QP subproblem left `solve()` as if your input were
  wrong. It is now handled as a failed subproblem, and the message quotes it. Exceptions of your own
  code and `std::bad_alloc` still reach you, and so does a `BackendError` that leaves a QP solver or
  the search for dependent equality constraints, unless it only refuses a matrix for its numbers.
- SQP (0.2.0 to 0.2.2): `std::invalid_argument` could end a solve on valid data: with entries near
  1e-310, with every variable of a QP subproblem on a bound (not in 0.2.0), or, with `kLbfgsDamped`,
  with a very large first gradient or a very small first trust radius.
- SQP, dependent equality constraints (0.2.0 to 0.2.2): a solve could crash where their right-hand
  side overflows. With row factors in force, it could miss such a constraint and end `stalled` or at
  a limit. Constraints that differ in size by about 1e7 or more can still cost a solve
  ([known limitation 41](docs/known-limitations.md)).
- SQP (0.2.0 to 0.2.2): a second restart of one restoration read an object that no longer existed
  (no wrong result is known). And after a point was moved back onto its bounds where the objective
  is NaN, the next step was computed with zero derivatives; the solve now stops or steps back.
- Matrices with a NaN or infinite entry (0.2.0 to 0.2.2) went to the linear solver, whose behaviour
  is then undefined. They can arise from finite data, for example with `qp_mode = kIpqp` and bounds
  closer together than about 1e-155. They are now refused.
- Interior point (0.2.0 to 0.2.2, default options): a step that passed the line search but was then
  given up, because the matrix could not be factored, left its entry in the filter. The entry could
  refuse later steps. It is now taken back. No wrong result is known.
- Interior point, `restoration_mode = kProximalSwitch` (0.2.1 and 0.2.2): in an `IpmPhase::kSolve`
  phase with a line search, two tiny steps could stop the solve as restoration began.

**Other results**
- `SolveResult::g` lost digits next to a large constraint bound (0.2.0 to 0.2.2, both engines): with
  a bound of 1e19 a value of 1 was reported as 0. `g` is now your model's own value at every
  `optimal` end, and at other ends where the returned point was evaluated last.
- Interior point, numbers of another point (0.2.0 to 0.2.2): `f`, `g`, `convergence`, `history` or
  `returned_best_iterate` could describe a point that was not the returned one. It happened where an
  evaluation failed, and then the next solve could also refuse the exported warm start. With
  restoration on (the default from 0.2.1) it also happened with `common.return_best` or
  `kStopReturnBest`, on entry into restoration, and at an iteration limit reached as restoration
  returned.
- Interior point, `ipm.gradient_scaling` (0.2.1 and 0.2.2): if the scaling could not be evaluated at
  the start, nothing said so. It is now counted in `evaluation_errors` and named in the message.
- SQP, scaled (0.2.0 to 0.2.2): the best iterate was chosen by the violation in scaled units, so a
  point that violates your constraints could be kept although a feasible one had been seen. With
  scaled variables, `best_iterate` could also hold a multiplier for a bound that is not active. On
  any solve, `common.return_best = kOnAnyNonOptimal` could return the best iterate and leave
  `best_iterate` empty.
- SQP, model not finite (0.2.0 to 0.2.2): `z` could keep values although `lambda` had been cleared,
  and `f` could be infinite at the start point. `z` is now cleared too, and such an `f` is NaN.
- SQP (0.2.0 to 0.2.2): `evaluation_errors` missed some failed evaluations, and counted one twice
  where the step to that point had length zero (only the count changes). With second derivatives
  above about 1e154, `infeasibility_second_order` could be `kPassed`; it is now `kLimited`.
- SQP with Intel MKL (0.2.0 to 0.2.2): checking a single equality constraint could leak a few bytes.

#### The active-set QP kernel, now the default

- The kernel solves the SQP's quadratic programs (QPs), including those in restoration. Some
  solves now end `optimal` and some previously optimal solves do not. With exact second
  derivatives on a nonconvex problem, the kernel can reach a worse local solution than the walk.
- **Measured against the walk**, both with a limit of 1000 iterations, on 124 small test problems
  (2337 start points with a feasible point) and 16 of medium size (80). "Solved" means `optimal`
  with all residuals recomputed outside the solver. With exact second derivatives the kernel solved
  2218 of the small and 56 of the medium start points, the walk 2154 and 52; with quasi-Newton ones
  the kernel solved 2193 and 31, the walk 2110 and 24. The same outside check found no `optimal`,
  `acceptable` or `infeasible` of either engine to be false; a few `infeasible` ones it could not
  decide. The engine was developed on these problems, so its lead can be smaller on others.
- **What you will notice.**
  - Where constraints are violated, a step must lower their linearized violation by more than about
    a millionth, or restoration can begin. So an infeasible problem whose objective has no lower
    limit can end `infeasible`, not at the iteration limit. A feasible problem can also end so.
  - The trust radius can also grow when the violation falls, and restoration hands its radius on.
  - With exact second derivatives, an `optimal` end is checked once more for a way down by negative
    curvature, at the cost of a Hessian and usually a QP. If a step that way is accepted, the solve
    goes on, and returns the first point if it finds no better one. After a better one, a limit or
    failure is the status. Without a lower limit such a solve can run to the iteration limit. No
    option turns the check off.
  - A cold start can take about one QP iteration for each equality constraint in its first QP. A
    warm start and the check at the end do not: they hold these constraints from the start.
  - The message of an `optimal` end can say that the second order was not verified, that a test in
    double precision found a way down along which no step was accepted, or that the point passed that
    test, which is no proof. The status is `optimal` all the same.
  - `common.time_limit_seconds` is also read inside a QP. The two work limits count the selected
    engine's work. `common.max_factorizations` counts factorizations and
    `SolveBudget::max_minor_iterations` counts minor iterations. The restoration stall window
    `advanced.restoration_stall_factorizations` counts minor iterations on the kernel.
  - Where a QP has many solutions, which one it returns can depend on the QP before it. A variable
    that only the trust radius held there starts free in the next QP.
  - Results can depend on `common.threads` ([known limitation 36](docs/known-limitations.md)).
- Setting the key to `true` requires `qp_mode = kWalk` and
  `advanced.elastic_rung_engine = kWalk`. It refuses enabled experimental `qp.` keys and
  changes from the defaults of `qp.primal_regularization`,
  `qp.dual_regularization`, `qp.max_schur_border_dimension`, `qp.schur_condition_max`,
  `qp.working_set_algebra`, `qp.independent_working_set`, `advanced.adaptive_dual_regularization`,
  `advanced.adaptive_dual_regularization_max` or `advanced.qp_iteration_limit_retry`.
  The exception names the conflicting option. With the key unset these options are accepted, and
  such a solve keeps the QP engine it had in 0.2.2. The kernel does not read `linear.dense_policy` and
  `advanced.elastic_last_optimal_rung`, and setting them does not bring the walk back. `get()` and
  the options reference still give `false` for an unset key.
- **What it cannot do** (entries 42, 43 and 46 of [known-limitations.md](docs/known-limitations.md)).
  - If the Hessian couples the variables and more than 3000 variables and constraints strictly
    between their limits must move at once, a QP can end without an answer, and the solve can fail.
    The kernel becomes slow well before that, with thousands of variables that stay free of their
    bounds and constraints, and such a solve can run for a very long time before it ends. No time
    limit is set by default. For such problems, choose the walk with
    `options.experimental.set("sqp.active_set_kernel", "false")`, use the interior-point solver,
    or set `common.time_limit_seconds` to bound the run.
  - With `kLbfgsDamped`, an `optimal` end is not checked for a way down, and large problems with
    many variables strictly between their bounds can be slower than with the walk.
  - The kernel treats a hot start as warm and does not reuse its factorization. An attached ledger
    still gets the solve record. It receives no kernel QP records and the trace emits no `qp.mode`
    lines for those QPs. The console names the engine (`QP active-set kernel`) and marks its
    steps `K`; the JSON trace and the iteration records still say `walk` for the kernel's steps.
    `advanced.qp_dump_policy` writes its QPs except those with a low-rank quasi-Newton part.
- **`optimal` is no proof of a minimizer**, also where the message has no remark.
  `sqp.certify_second_order` asks for a proof after each QP. It costs time and changes only the
  message. Even then it speaks of a QP that differs from yours within the tolerances, and of a
  neighbourhood that can be very small.

#### Other changes
- Quasi-Newton (`hessian_mode = kLbfgsDamped`): the matrix is reset after 5 refused updates in a
  row, and updates from very short steps now count. Up to `advanced.max_lbfgs_full_memory_dimension`
  variables, the reset can keep the diagonal of the matrix. The two upper limits on curvature are
  now `1e8` times the matrix's start value, not `1e8` itself, so problems with large curvature get
  fewer updates refused. Solves that met neither case do not change.
- `sqp.relative_optimality_test` measures stationarity and complementarity against
  `common.optimality_tol` times the largest multiplier, if that is above 1, but at most 1 and 1e-4
  (never less than the tolerance). It is a weaker statement ([statuses.md](docs/statuses.md)), works
  without the kernel, and the message says when it was needed.
- Interior point: if the last phase that ran is an `IpmPhase::kSolve` phase,
  `convergence.stationarity` is now NaN (it was 0 or a small number), and the message says that
  optimality was not tested. Status, `x` and `f` do not change.
- SQP: where restoration finds the problem locally infeasible and only the objective or its gradient
  cannot be evaluated, the solve now ends `infeasible` with NaN there, not `numerical_error`.
- SQP, scaled: `f` is exactly what your model returned, also at an end where another value is not
  finite. Where multipliers were cleared, `stationarity` and `complementarity` are NaN.
- Both engines: a failure of the linear solver after a finished factorization now throws
  `hven::BackendError`. It derives from `std::runtime_error`, so existing handlers still work.
- If you call `linear::SymmetricFactor` or `linear::DenseSymmetricFactor` yourself: they refuse a
  NaN or infinite entry, with `kBackendError` and `backend_code` `INT_MIN + 3`, `kExactlySingular`
  (`try_factorize`) or, from `DenseSymmetricFactor::factorize`, a `hven::BackendError`.
- SQP messages say more. The iteration limit names the iterations spent in restoration, which
  `iterations` does not count. A stall names what fails and what rounding allows. `infeasible` says
  what was proved and what stays open, and can state how far away, at least, any solution of the
  linearized constraints is. A refused warm start says what moved.
- SQP records: `h_lin` now covers every constraint, in your units, also dependent equality
  constraints. Four new experimental counters are written where they are not 0
  ([counters-reference.md](docs/counters-reference.md)).
- Documentation: `max_restoration_entries` of the interior-point engine is no cap on restorations at
  the default options, where only 0 has an effect. [statuses.md](docs/statuses.md) defines "locally
  infeasible" and what `infeasibility_certified` proves.

#### Build and platforms
- hven now builds for macOS 13.3 and newer. 0.2.0 to 0.2.2 did not compile for a macOS before 26.
  CMake refuses an older `CMAKE_OSX_DEPLOYMENT_TARGET`.
- hven contains a new dependency, lusol-cpp (`dep/lusol-cpp`, v0.3.2, MIT OR BSD-3-Clause),
  installed as `libhven_lusol.a`. CMake users change nothing.
- hven's tests expect the results of `STRICT`, so some of them fail with `SAFER_FAST`. On Windows
  `STRICT` now means `/fp:precise`, not `/fp:strict`.
- Some files of hven must be compiled without any fast-math flag and without contraction, and CMake
  checks this. `-ffast-math` or `-ffp-contract=fast` in `add_compile_options` stops it.
- hven's strict files are never compiled with link-time optimization.
- `-ffinite-math-only` is not supported in any file of a program that links hven, not even in one
  that does not include hven. Add `-fno-finite-math-only` after `-ffast-math`
  ([known limitation 37](docs/known-limitations.md)).

#### Known regressions

Measured against 0.2.2 as released, whose QP engine is the walk and whose iteration limit is 100,
built in its default floating-point mode, on 124 small test problems from 19 start points each and
16 of medium size from 5. "Solved" means `optimal` with all residuals recomputed outside the solver.
A problem is named when 0.2.2 solves it from at least 3 more start points than 0.2.3 does, and by
more than moving the start points by 1e-12 changes either count.

- **Exact second derivatives** (the default): no problem is named. 0.2.3 solves 2218 of 2337 small
  and 56 of 80 medium start points, 0.2.2 solves 2083 and 35. From single start points 0.2.2 still
  solves what 0.2.3 does not: 7 small and 3 medium ones.
- **A higher objective** (a worse local solution), by the same rule for the start points at which
  both solve: BT7 (3 of 19 start points, 360.38 instead of 306.5), HS81 (higher from 10 and lower
  from 2 of 19, for example 0.439 instead of 0.0539) and the Hock-Schittkowski form of HS40 (3 of
  19, 0 instead of -0.25). The walk of 0.2.3 reaches the lower value there
  ([known limitation 42](docs/known-limitations.md)).
- **`infeasible`:** NET3 with a contradicting constraint added has no feasible point. 0.2.2 says
  `infeasible` from 3 of 5 start points, the new default from none: it ends `stalled` or
  `numerical_error`. The walk of 0.2.3 says `infeasible` from 3.
- **Quasi-Newton second derivatives** (`kLbfgsDamped`): DEMBO7 is solved from 15 of 19 start points
  (0.2.2: 18; the others end `acceptable` or `stalled`), and BRITGAS from 2 of 5 (0.2.2: 5; the
  others stop at the limit of 1000 iterations). The walk of 0.2.3 solves them from 18 and 5.

To get the walk, set `options.experimental.set("sqp.active_set_kernel", "false")`.

## 0.2.2 — exact bounds, termination and reporting

#### QP

- **Changed: the QP solvers refuse non-finite problem data and out-of-range options when called
  directly.** The active-set, SSN and interior-point QP solvers (`detail::QpEngine`,
  `detail::SsnEngine`, `detail::IpqpEngine`) checked a problem's shapes but not its values, so a
  caller passing NaN or infinity got a garbage answer, a NaN iterate or a solve that ran to its
  iteration cap. Each now throws `std::invalid_argument`, naming the argument, the index and the
  value, for: a non-finite entry in the Hessian, either constraint matrix, the gradient or either
  right-hand side; a NaN bound, a lower bound at +inf or an upper bound at -inf; a non-finite
  entry in a warm start's point (and, for the SSN solver, its multipliers), or a bound-state hint
  that is not one of the enumerators; a QP feasibility or optimality tolerance that is not finite
  and positive; an infinite primal or dual regularization; and, for the active-set solver, a Schur
  condition ceiling that is not finite and at least 1, a negative Schur border dimension, or an
  out-of-range working-set algebra. The SSN solver also refuses an infinite `fb_tol` (which
  certified any start point) or `prox_sigma_init`, and a negative or NaN stored
  `primal_regularization` or `dual_regularization` (its own options, not only the per-call
  overrides). Every refused value was already outside the option's documented range or produced no
  usable answer. Absent bounds (infinite or beyond `infinite_bound`), fixed variables and crossed
  finite bounds are still accepted. Messages about a per-call override name it
  `QpSolveOverrides.<field>` in all three solvers, and a refusal inside
  `QpEngine::refine_on_face` names that function; it refuses bad options before it reads the
  face it is given. A refused SSN call leaves the solver as it was.

  The SQP solver does not reach these refusals. It validates its options before the first major
  iteration, passes a QP solver only finite warm-start points (either checked or written by a QP
  engine; it zeroes the remembered step and starts the SSN solver cold in any block of a
  remembered answer that is not finite), and checks every
  subproblem it builds before it calls a QP solver: the major iteration's subproblem (and, under
  the quasi-Newton Hessian, the lifted problem the QP solver actually receives), each elastic rung,
  and each second-order correction. A major subproblem that fails the check ends the solve with
  status `kNumericalError`, or rolls back to the last good iterate where the solver already does
  that for a non-finite subproblem. The exit message names the first non-finite entry of the data,
  says that a variable bound shifted by the iterate overflows (an illegal box), or, for the
  quasi-Newton lift, says that a quasi-Newton model entry is non-finite; the note recorded with a
  rollback says the same. A failed elastic rung or correction is
  treated as that QP solve failing numerically, and the solver takes the route it already takes for
  that failure (see the SQP section).

- **Fixed: the active-set QP solver's face re-solves no longer move a variable out of its bounds.**
  The re-solves on the final working set (the refinement before an inertia verdict, the terminal
  refinement without regularization, and the re-solve the optimality certificate runs) moved the
  point without a ratio test. The first and the last did not look at the variable bounds at all, and
  the terminal refinement accepted a point up to the feasibility tolerance past a bound. Each now
  keeps its point only if no free variable ends further outside its bounds than before; otherwise
  the point is left where the walk put it.

- **Fixed: the refinement of an SSN or interior-point QP answer checks variables held by the trust
  region.** In the experimental QP modes (`qp_mode` `kSsn` and `kIpqp`) the active-set solver
  re-solves the answer on the active set the other engine found and certifies the result before it
  is used. A variable that engine reported at the trust-region bound was held at its value during
  that re-solve and the check treated it as fixed, so it did not look at how far the variable was
  from the bound or whether its multiplier had the right sign. A refined answer could be reported
  optimal with the variable up to the other engine's tolerance inside the bound, or with a
  multiplier of the wrong sign there (the objective was pulling the variable away from the bound, so
  the bound was not active). On the benchmark problem sets this happened to 14 refined answers in 8
  problems. The check now reads such a variable at its trust-region bound like any other active
  bound: its multiplier sign and its multiplier times its distance from the bound are checked. A
  refined answer whose multiplier has the wrong sign is not used, and neither is one whose
  complementarity is past the SQP's acceptance budget; the solver proceeds as for any other rejected refinement
  (it keeps the SSN answer, or, in the interior-point mode, passes the subproblem to the SSN stage).
  The default QP mode is unchanged. The SSN answers kept in that case are within a small constant
  factor of the SSN engine's own tolerance; see [known-limitations.md](docs/known-limitations.md), item 19.

#### SQP

- **Fixed: a subproblem the SQP solver derives from finite data but whose values leave the double
  range no longer makes `SqpSolver::solve` throw.** With the QP solvers' new value checks, a model
  whose constraint is near the largest double at some iterate could make an elastic rung's penalty
  gradient (the penalty times the constraint violation) or a second-order correction's right-hand
  side overflow to infinity, and the QP solver's refusal escaped `SqpSolver::solve` as
  `std::invalid_argument`. Each of these subproblems is now checked before the QP solve; one that
  fails is a failed QP solve (`kNumericalError`): a failed elastic rung ends the elastic ladder as
  any failed rung does, and a failed correction is rejected like any other. In 0.2.1 such
  subproblems were passed to the QP solver unchecked.

- **Fixed: a start point far outside a variable's bounds no longer gives a subproblem bound of
  +inf.** With `project_start_point` off, a start point outside a bound by more than the double
  range shifted that bound to an infinity of the wrong sign (a lower bound of +inf), which the QP
  solvers now refuse. The shifted bound is held at the largest double instead; no trust region
  lets a step reach it either way, and the solve goes on as in 0.2.1.

- **Changed: the SQP solver refuses a variable fixed at an infinity.** A variable whose lower and
  upper bounds are both +inf (or both -inf) describes no point. The interior-point solver already
  refused it; `SqpSolver::solve` now throws `std::invalid_argument` naming the variable and its
  bounds, before any evaluation. In 0.2.1 the SQP solver moved the start point onto the infinite
  bound and returned `kNumericalError` ("non-finite Lagrangian gradient at the start point").

- **Fixed: column scaling is not installed when it would push a bound or the start point out of
  the double range.** Column scaling divides each variable's bounds and start value by its factor.
  A factor below 1 applied to a positive lower bound or a negative upper bound near the largest
  double gave an infinity on the wrong side of the bound, which the QP solvers now refuse. The
  same factor applied to a start value near the largest double gave an infinite start value, for
  which `SqpSolver::solve` threw `std::invalid_argument` ("x0 contains a NaN or infinite entry")
  although the caller's start value was finite. When either would happen the solve now runs
  unscaled, as with `column_scaling` off; `SqpResult::scaling.columns_active` reports it. A
  negative lower or a positive upper bound that overflows becomes the infinity of its own side,
  which is a dropped bound, and does not stop scaling. A warm-start point that overflows is not
  ingested (as before) and the solve starts from the start point.

- **Fixed: the SQP solver no longer evaluates, accepts or returns a point outside the variable
  bounds.** Each trial point was the current point plus the step the QP subproblem returned, and
  the QP solvers accept a step that crosses a bound by their own tolerance. A variable moving a
  long way to a bound could therefore land just outside it: the model was evaluated there and the
  point could be returned with status optimal. On the CUTEst and small dense benchmark sets the
  largest such crossing was 9e-10 at the default options, 1e-3 with the quasi-Newton Hessian, 8e-7
  with the SSN QP mode and 4e-8 with the interior-point QP mode; a 30-variable test problem
  returned a variable at -5.9e-8 against a lower bound of 0, with status optimal. A model that is
  undefined outside its bounds (a square root or a logarithm at a bound) would have returned NaN
  there. Now every step is projected onto the bounds before the trial point is formed (each
  component is clamped so that the point stays between its bounds, and a component that lands on
  a bound is set to the bound itself), in every QP mode and Hessian mode: the ordinary step, the
  second-order correction, the step of a failed subproblem, zero steps and the steps of the
  restoration phase. A warm start's point outside its bounds is now projected like the start
  point under `project_start_point` (it was evaluated where it stood), and the restoration
  phase's second-order check evaluates its probe points, its escape point and its
  finite-difference Jacobians inside the bounds. That check's differenced Hessian-vector products
  (the large-problem tier without exact second derivatives) no longer difference along variables
  held at a bound: before, a fixed variable shortened the differencing step to zero and left the
  check without a verdict. Every point the model is evaluated at, every
  accepted point and the returned point lie inside the bounds exactly, with one exception: with
  `project_start_point = false`, a start point or warm-start point outside its bounds is evaluated
  where the caller put it, and so are the column-scaling probes taken near it, which can lie
  outside the bounds too. With that option off, a start point outside its bounds stays where it is until a step moves it, and a zero step there commits that point as it is. The predicted decrease, the step length and the other quantities read
  from the step are those of the projected step; the multipliers are the subproblem's. A step that
  was already a zero step and that the projection changed is taken as no step (the point itself);
  a zero step the projection did not change is taken as before. A step above the zero-step
  tolerance that the projection turns into a zero step (its outward components sat at variables
  already on their bounds) is no longer accepted without judgement as a stationary point: when
  the convergence test passes at the current point with the subproblem's multipliers it is taken
  as no step and the solve ends there as converged; otherwise it is refused and handled as a
  failed subproblem whose step is the projected one. A solve in which no step needs projecting is
  unchanged bit for bit. Four new
  experimental counters report it: `sqp.box_projected_steps` (trial points that were moved),
  `sqp.box_projection_peak_change_eps` (the largest relative change to a step, in machine
  epsilons), `sqp.box_projection_refused_steps` (subproblem answers refused as above) and
  `sqp.box_projection_converged_steps` (projected zero steps that passed the convergence test and
  were taken as no step).
- **Changed: the SQP convergence test's complementarity measure is one-sided.** The test charged
  each inequality multiplier against the row's value, `max_j |lambda_j c_j|`, on either side of the
  bound. A row violated by less than the feasibility tolerance therefore failed the complementarity
  test when its multiplier was large, although the violation already passed the feasibility test:
  on HS88 and HS89 the single row was violated by about 5e-9 with a multiplier of about 1e3, so
  complementarity read 2e-6 to 8e-6 against the 1e-6 tolerance, stationarity and feasibility passed,
  and the solve ran to its iteration limit at a point that is a KKT point. Each multiplier is now
  charged against its row's slack on the feasible side only, `max_j |lambda_j| max(0, -c_j)` for rows
  `c_j(x) <= 0`, which is zero for a row at or beyond its bound; a violation counts once, in the
  feasibility measure. This is consistent with the one-sided tests of SNOPT (`c_i pi_i <= tol` with
  `c_i >= -tol`), Knitro (`min(lambda g, lambda, g)`) and the slack products of interior-point
  methods, hven's own included; it is not identical to them (Knitro's test is more lenient on a
  slack row with a tiny multiplier). A range row is measured as its two one-sided rows; equality
  rows have no complementarity term, as before. The measure is read by the convergence test, the
  acceptable tier, the restoration phase's own test, the full-step mode's watchdog (which ranks
  iterates by it, so a user may see a different best iterate restored in that mode), the
  multiplier-adoption gates (polish and Hessian-free), the zero-step convergence probe, and the
  `complementarity` reported in `SqpResult::convergence` and in each iteration record. The
  engine-neutral `SolveResult::complementarity`, which both engines report, is unchanged. A solve
  can now end optimal at a point where a row is violated by less than the feasibility tolerance
  while its multiplier is large; at any other point the test is unchanged. Because
  `SolveResult::complementarity` and `IterationEvent::complementarity` are two-sided, they can
  then read above `optimality_tol` at an optimal solve; `SqpResult::convergence.complementarity`
  is the value the test compared.
- **Changed: on a scaled SQP solve, `optimal` holds the convergence tolerances in your units.**
  This affects only solves that run scaled: with the experimental `row_scaling` on, or when
  `column_scaling` installs column factors (`kAuto` fires on a start Jacobian whose column factors
  spread over 2^26 or more; it then also runs the row and objective scaling). An unscaled solve,
  which includes every default-option solve where no column scaling fires, is unchanged bit for
  bit. A column-scaled solve is unchanged when the complementarity in your units passes at the
  iterate's and at any polished multipliers. The convergence test compares the scaled problem's
  residuals with the tolerances, and the
  objective scaling factor multiplies every stationarity and complementarity reading. Up to 0.2.1
  only the feasibility was also checked in your units, plus, on a column-scaled solve, each
  stationarity component. On a solve scaled by rows and the objective alone, a small objective
  factor therefore let a point pass whose stationarity or complementarity in your units was far
  above `optimality_tol`. Now every scaled solve also requires, in your units, each stationarity
  component to be within `optimality_tol` either absolutely or relative to the size of the terms
  it sums (`|grad f_j| + sum_i |J_ij lambda_i|`, the test the column-scaled case already applied),
  and the complementarity (`max_j |lambda_j| max(0, -c_j)`) to be within `optimality_tol`. So an
  SQP `optimal` on a scaled solve guarantees in your units: feasibility within `feasibility_tol`;
  each stationarity component within `optimality_tol` absolutely or relative to its own terms;
  complementarity within `optimality_tol`; inequality multipliers of the right sign. A point that
  passes the scaled test and fails one of these is handled as the column-scaled case handled a
  stationarity failure: the multipliers are re-estimated at the same point (adopted only when
  every test passes; a point refused by complementarity alone is not polished, the estimate being
  a stationarity fit), otherwise the refusal is counted in `scaled_convergence_refusals` and the
  solve iterates on; if the point stops moving and the refusing measure stops falling for 10
  iterations, the solve ends `stalled` with stop reason `caller_stationarity_stalled`, whose
  message now names the measure that refused (stationarity, complementarity or both). The same
  tests apply where the convergence test is read elsewhere: the first-order test without second
  derivatives and the zero-step convergence probe. No evaluation is added. Measured on a
  137-problem CUTEst test set: at the default options only one `optimal` solve is scaled at all
  (SAWPATH), and it passes; with `row_scaling` on, 6 of 120 `optimal` results did not hold the
  stationarity test in your units (HS64, SPANHYD and four STEENBR problems, two of which,
  STEENBRB and STEENBRD, had objectives 0.9% and 1.4% above the best known value), and none failed
  the complementarity test. Outcome of the change on that set: at the default options every
  result is identical (the change acts only when a scaling is active). With `row_scaling` on, those
  six results are refused at least once. Five take one further iteration and end `optimal`
  (HS64, STEENBRB, STEENBRC, STEENBRD, STEENBRE). One, SPANHYD, ends `acceptable` at the same
  objective, because its stationarity in your units stays at 5e-5: the objective scale factor there
  is about 1e-6, and the scaled iteration does not resolve multipliers below that. This is not a
  fix for wrong answers: none of the six changes its final objective by more than 1.2e-7 relative.
- **Changed: after a restoration phase the funnel width is at least the violation of the point
  handed back.** The width was re-based to `(1 - kappa) h + kappa width` from the restored point's
  violation `h`, which leaves the point outside its funnel when `h` exceeds the width. At a
  restoration resume it is now `max((1 - kappa) h + kappa width, h)`, so the resumed point lies
  inside its funnel. The warm-start ingest of a remembered funnel width and the full-step mode's
  watchdog keep the previous update. This was never observed in the benchmark runs.

#### Termination (both engines)

- **Changed: the acceptable tier is tighter, and it holds in your units.** The default values of
  the acceptable tolerances change on both engines, and the interior-point window is shorter:

  | Option | Engine | Old default | New default |
  | --- | --- | --- | --- |
  | `termination.acceptable_iterations` | interior point | 50 | 15 |
  | `termination.acceptable_stationarity_tol` | both | 1e-2 | 1e-4 |
  | `termination.acceptable_equality_tol` | both | 1e-3 | 1e-4 |
  | `termination.acceptable_inequality_tol` | both | 1e-3 | 1e-4 |
  | `termination.acceptable_complementarity_tol` | both | 1e-3 | 1e-4 |

  The new values are 100 times the default convergence tolerances, which is Ipopt's ratio between
  its `acceptable_tol` (1e-6) and `tol` (1e-8), and 15 is Ipopt's `acceptable_iter`. The old values
  had no recorded evidence behind them. In addition, an `acceptable` point now meets the acceptable
  tolerances in your units on a scaled solve. (What an `optimal` point guarantees in your units on
  a scaled solve: on the SQP engine, feasibility within `feasibility_tol`, each stationarity
  component within `optimality_tol` either absolutely or relative to the size of the terms it
  sums, complementarity within `optimality_tol`, and inequality multipliers of the right sign; see
  the SQP entry above. On the interior-point engine, Ipopt's fixed bounds: stationarity 1,
  constraint violation 1e-4, complementarity 1e-4.)
  Under the experimental `ipm.gradient_scaling` the interior-point acceptable test compared your
  units only with Ipopt's loose unscaled caps (stationarity 1e10, constraint violation 1e-2,
  complementarity 1e-2), so a solve could end `acceptable` at a point whose stationarity in your
  units was well above the acceptable tolerance: three such solves of the STEENBR problems ended
  `acceptable` 4.5% to 8.2% above the best known objective. Each iterate of the window now has to
  pass the four acceptable tolerances in your units too (stationarity and complementarity divided
  by the objective factor, the equality and inequality rows' violation). On a row- or
  column-scaled SQP solve, a failure exit is now labelled `acceptable` only when the point also
  passes `acceptable_stationarity_tol` componentwise in your units (the test the convergence
  test's caller-unit guard applies at `optimality_tol`) and `acceptable_complementarity_tol` in
  your units; this costs one model evaluation at such an exit (counted in `evals_full`; if it
  fails, the exit keeps its status and the failure is counted in `evaluation_errors`), and the
  restoration exit that returns the feasibility problem's own multipliers is no longer labelled
  `acceptable` on a scaled solve. What you may observe: a solve that ended `acceptable` at a
  point with residuals between the old and the new tolerances now ends with the status of the
  exit it took (`stalled`, `numerical_error` or `iteration_limit`), or goes on to `optimal`; the
  interior-point window can fire after 15 iterates instead of 50, and its message now says how
  many consecutive iterates it read. With column scaling, an SQP solve stopped by the caller-unit
  stationarity guard at a point between the old and new acceptable tolerances now ends `stalled`
  instead of `acceptable`. Measured on a 137-problem CUTEst test set at default options:
  on the interior-point engine two problems still end `acceptable`, at correct points, and BT8
  reaches its `acceptable` exit seven iterations sooner; SAWPATH ends `stalled` instead of
  `acceptable`, at the same correct point (its stationarity is 4.3e-4, above the new tolerance);
  no problem that ended `optimal` before is lost; the SQP engine's results are unchanged. With the
  experimental `ipm.gradient_scaling` on, the three STEENBR problems that ended `acceptable` at
  objectives 4.5% to 8.2% above the best known value now run to the iteration limit.
- **Changed: an acceptable tolerance below its convergence tolerance is no longer refused.** Both
  engines refused one with `std::invalid_argument`, so with the tighter defaults a program that
  raised `common.optimality_tol` or `common.feasibility_tol` above 1e-4 would have had to raise the
  acceptable tolerances too. Now each acceptable tolerance in effect is the larger of its own value
  and its convergence tolerance: stationarity and complementarity with `common.optimality_tol`
  (on the interior-point engine complementarity with `termination.complementarity_tol` when it is
  set), equality and inequality with `common.feasibility_tol`. The acceptable tier is never
  tighter than convergence in the solvers' scaled measures; in your units (on a scaled solve) it
  reads the same acceptable tolerances, which can be tighter than the convergence tier's fixed
  caller-unit bounds (interior point: stationarity 1, constraint violation 1e-4, complementarity
  1e-4, as in Ipopt). A program that ran on 0.2.1 still runs. An options dump prints the
  values you set. At the default options the larger value is the acceptable tolerance itself
  (1e-4 against 1e-6), so default behaviour does not change.

#### Known regressions

Measured against 0.2.1 on a 137-problem CUTEst test set. The SQP solver at its default options has none; these are the others:

- With the quasi-Newton Hessian mode (`hessian_mode` `kLbfgsDamped`), YORKNET no longer ends
  `optimal`.
- With the interior-point QP mode (`qp_mode` `kIpqp`), BRITGAS ends with `numerical_error` where it
  ended `optimal`.
- With the interior-point solver (at its default options), SAWPATH ends `stalled` where it ended
  `acceptable`. The point is correct; its stationarity is 4.3e-4, above the new acceptable
  tolerance (see the acceptable-tier entry above).

## 0.2.1 — the published interior-point line search

### Interior point

- **Changed: the interior-point default search is Waechter-Biegler 2006 / Ipopt's.** `IpmOptions{}`
  keeps the filter and runs it with `advanced.restoration_mode = kL1Nested` (was kOff),
  `advanced.max_second_order_corrections = 4` (was 0), `barrier_initial = 0.1` (was 1e-3), the
  experimental keys `ipm.line_search_alpha_min`, `ipm.barrier_model_slope`,
  `ipm.perturbed_pivot_curvature_test`, `ipm.primal_divergence_test`,
  `ipm.undamped_bound_multiplier_step`, `ipm.slack_multiplier_clamp`, `ipm.monotone_barrier`,
  `ipm.published_inertia_correction`, `ipm.step_residual_test` and `ipm.unit_multiplier_start`
  on, and `ipm.slack_reset_rule = 2`. `ipm.unit_multiplier_start` starts the multipliers of the
  inequality slacks and of the variable bounds at 1 (Waechter-Biegler 2006 Sec. 3.6, Ipopt's
  constant start) instead of `barrier_initial` divided by the slack or bound distance. A warm
  start's inequality-row multipliers still replace the slacks' starting multipliers; the bound
  multipliers' starting values are replaced only by an interior-point warm start's
  bound-multiplier extension, not by the `z` given to `WarmStart::seed`.
  This change adds, removes and renames no option: it changes default values and turns on
  experimental keys that 0.2.1 adds (`docs/stability.md` lists them). Measured against v0.2.0 on
  142 problems, cold starts (MSS3 and TAX213322 end on the 300 s wall under both; those two were
  run alone):
  - solved (optimal or acceptable) 131 against 130, optimal alone 128 against 127; wrong answers
    0 against 1 (hs025: v0.2.0 stopped "optimal" at objective 32.8; the minimum is 0);
  - newly solved ACOPR57, MSS1, MSS2, NET3; no longer solved BRITGAS and CRESC100 (iteration
    limit) and STEENBRD (stalls at objective 9487.5; v0.2.0 reached 9030.1); BT8 and NET1 end
    acceptable where v0.2.0 ended optimal, ACOPR118 and STEENBRC optimal where it ended acceptable;
    BURKEHAN ends infeasible where it ended diverging, MESH diverging where it ended in a numerical
    error;
  - typical iterations (geometric mean of the per-problem ratio, problems both solve): 52 % fewer
    on the CUTEst set (15 problems; 42 % fewer without ACOPR118, the largest mover; median 77 to
    26), 3 % fewer on the small dense set (90; 2 % more without LEWISPOL; median 15.5 to 14), 18 %
    more on the 22 small Hock-Schittkowski problems (6 % more without hs025, where v0.2.0 stopped
    at a wrong point; median 9.5 to 9);
  - typical factorizations, the same way: 53 % fewer on the CUTEst set (42 % without ACOPR118),
    5 % fewer on the small dense set (0.4 % without LEWISPOL), 15 % more on the Hock-Schittkowski
    set (2 % more without hs025);
  - total iterations and factorizations over the problems both solve: on the CUTEst set 2764 to
    898 and 4645 to 1715 (1787 to 868 and 3000 to 1670 without ACOPR118); on the
    Hock-Schittkowski set 215 to 297 and 268 to 389 (211 to 258 and 263 to 316 without hs025). On
    the small dense set both totals went up, 2584 to 2772 iterations and 3721 to 5169
    factorizations, because of one problem: SPANHYD alone went from 189 to 2463 factorizations,
    and without it the totals fell (2474 to 1794, 3532 to 2706). Without LEWISPOL, the largest
    mover the other way (762 to 14 iterations), they rose 51 % and 101 %; without both, 4 % and
    13 %;
  - the largest slowdowns: SPANHYD 110 to 978 iterations, DECONVC 29 to 138, HS93 10 to 60 and
    HS27 18 to 58 on the small dense set; hs027, the same problem in the Hock-Schittkowski set's
    own model, 18 to 61;
  - 8 problems end at another local minimum (objective differs by more than 1e-4 relative): lower
    on 6 (BT7, LOOTSMA, READING8, STEENBRC, STEENBRG, hs025), higher on 2 (HS108, STEENBRE);
  - against the same search with the v0.2.0 multiplier start, the unit start solves the same
    number (131: YORKNET solved, STEENBRD no longer) and takes 4 % fewer typical iterations on
    the Hock-Schittkowski set, 3 % fewer on the small dense set and 10 % fewer on the CUTEst set
    (3 %, 6 % and 7 % without each set's largest mover); single problems move both ways (SPANHYD
    189 to 978 iterations, HS93 8 to 60, CRESC4 190 to 37);
  - a far real bound costs a few iterations at the unit start: its multiplier starts at 1, so its
    complementarity product starts at its distance, and the monotone schedule waits for that
    product to come down. On the test problem one inactive row bound at 1e2 costs 1 more
    iteration, at 1e4 2, and from 1e8 up to the largest double 4 (the multiplier clamps cap the
    cost). Give a bound meant as "none" as an infinity, or at or beyond `common.infinite_bound`
    (1e20);
  - a converged solve ends at the monotone schedule's barrier floor, min(tolerances) / 11, where
    v0.2.0 went to about 1e-12; on the examples the answers agree with v0.2.0's to about 1e-7.
  Configurations that select another strategy keep it: under `acceptance_mode = kClassicMerit`
  (presets `classic`, `soc_recovery_l1`, `soc_proximal`) every key above reads its v0.2.0 value
  when unset, except that an explicit `ipm.monotone_barrier = true` there turns an unset
  `ipm.unit_multiplier_start` on; under `barrier_governor_mode = kClassicAdaptive` or a `kProbe`
  barrier mode an unset `ipm.monotone_barrier` is off. An unset `ipm.unit_multiplier_start` is on exactly where the
  monotone schedule runs (where `ipm.monotone_barrier` resolves on) and off elsewhere, an explicit
  `ipm.monotone_barrier = false` included: the start was measured only with that schedule, and
  under the probe rule and the `merit_l1` preset it turned a huge real bound into a divergence or
  a stall. An explicit value is honoured everywhere. Under `ipm.primal_divergence_test`
  `termination.divergence_stationarity_tol` and `divergence_complementarity_tol` end a solve only
  when set below their default. The options reference marks every option the new search does not
  read. A warm start begins at `barrier_initial` too; set it smaller for a warm start near a
  solution.
  To run the v0.2.0 search: `barrier_initial = 1e-3`, `advanced.restoration_mode = kOff`,
  `advanced.max_second_order_corrections = 0`, the ten keys `false` and
  `ipm.slack_reset_rule = 0`. That reproduces v0.2.0 bit for bit.
  The three changed option defaults are member initializers in `include/hven/ipm/ipm_options.h`:
  recompile your program against the 0.2.1 headers, or an object built against older headers keeps
  the old values of those three while the library's experimental keys use the new ones.
- **Changed (default search, filter): the filter is augmented by Waechter-Biegler 2006's rule.**
  After an accepted step the filter is augmented unless the switching condition (19), read without
  the theta_min gate, and the Armijo condition (20) both hold at that step (Algorithm A step A-7;
  W&B 2005 Remark 4; Ipopt). hven augmented it after every step its sufficient-reduction test (18)
  accepted, so also when theta(x_k) > theta_min while (19) and (20) both held (the next entry's
  key keeps that rule selectable). Which steps are accepted is unchanged. After an accepted
  second-order correction the test reads the original step size and search direction with the
  corrected point's barrier objective, as Ipopt does.
  This is part of the experimental `ipm.line_search_alpha_min` (on by default); with the key false
  (the v0.2.0 search) the old rule stays, and v0.2.0 is still reproduced bit for bit. No counter
  changes meaning; `IpmPhaseReport::filter_size` can be smaller. This entry does not change the
  funnel (its own changes under the key are listed below): the funnel's switching condition (KLV
  Eq. (10)) has no theta_min gate, so it already updates the width only on steps where the
  switching condition fails.
- **Added: experimental `ipm.filter_augment_above_theta_min` (id 27; off by default).** Selects
  a stricter augmentation rule than the published one: under `ipm.line_search_alpha_min`, every
  step the acceptance test accepts from a point whose violation exceeds theta_min augments the
  filter, also when (19) and (20) both hold at it, where the published rule leaves the filter
  unchanged. At or below theta_min the two rules agree, and which steps are accepted from a given
  iterate and filter is the same under both. The machine-checked proofs in
  `proofs/lean/GlobalizationProofs/` (`IpmV021A7.lean` for the published rule, `IpmV021Gated.lean`
  for this one) prove the same results for both rules under the same hypotheses: the line search
  terminates, the filter admits no cycle, and the conclusion of Waechter-Biegler 2005 Theorem 2
  holds (the constraint violation tends to zero, and so does the criticality measure along a
  subsequence). They are conditional: they model exact arithmetic and a single barrier
  subproblem, and assume the theorems' stated hypotheses on the problem data; they are not a
  guarantee about the floating-point code. The published rule is Ipopt's. Measured on 140
  problems, 1274 starts per rule (the Hock-Schittkowski and small dense sets at 10 starts each,
  the CUTEst set at 4; the unperturbed start and starts perturbed by 1e-3 relative): solved 1154
  (published) and 1156 (stricter); typical iterations (geometric mean of the per-problem ratio,
  problems both solve) 1.3 % fewer with the stricter rule, 0.7 % without the problem that gains
  most (HS100LNP). That is not a significant difference (sign test on the starts only one rule
  solves: p = 0.63), and the default stays the published rule. No effect under
  `acceptance_mode = kFunnel` or `kMerit` (no filter); refused when set true while
  `ipm.line_search_alpha_min` is false (an unset key under `kClassicMerit` included), where every
  such step already augments the filter.
- **Fixed: a provider exception left solver coefficients on the program.** The interior-point
  solver installs the nested restoration's elastic pivots and restoration diagonal, the bound
  curvature and the multiplier initializer's unit diagonal on the program for one evaluation;
  an exception from a provider callback inside that evaluation left them installed, and the next
  solve on the program -- by any solver, restoration on or off -- assembled its KKT systems on top
  of them. They are now removed on every exit of the evaluation.
- **Fixed (`advanced.restoration_mode = kL1Nested`): the elastic initialization lost its small
  root.** The closed form n = a + sqrt(a^2 + b) cancelled to 0 for a residual much larger than
  mu / rho (mu = 1e-12, rho = 1e3, residual 100: n = 0 and an infinite bound multiplier), at the
  entry and at the second-level re-centre; p = c + n cancelled the same way for a large negative
  residual. Both roots are now formed without cancellation, to a few units in the last place.
- **Fixed (`advanced.restoration_mode = kL1Nested`, `ipm.line_search_alpha_min`,
  `advanced.step_length_rule = kAllMinimum`): the soft restoration step applied its step length
  twice.** The direction already carried min(alpha_primal, alpha_dual) on every block, and the
  side with the larger limit was scaled by it again. Under the default step rule nothing changes.
- **Fixed (`ipm.monotone_barrier` inside a nested restoration phase): the barrier test's
  multiplier scaling omitted the elastic multipliers.** Waechter-Biegler 2006 (5) scales the
  stationarity and complementarity of the phase's problem by its multipliers' averages s_d, s_c;
  the elastic pairs' bound multipliers (two per row, near 2 rho in sum) now enter both averages
  and their counts.
- **Fixed (experimental `ipm.gradient_scaling`, `ipm.relax_inequality_rows`): the row scaling and
  the relaxation stayed on the program after the solve.** Both are removed when the solve ends,
  an exception included; before, anything else evaluating the program until the next
  interior-point solve read the scaled, relaxed rows.
- **Fixed (`advanced.restoration_mode = kL1Nested`): `return_best` before the first recorded
  best iterate.** A phase that entered restoration before its best-iterate tracker recorded a row
  substituted an empty best iterate and crashed; now nothing is substituted and the result
  describes the last row.
- **Fixed (`advanced.restoration_mode = kL1Nested`): a restoration phase's tightened tolerances
  outlived an exception.** A solve an exception ended inside a nested phase that had tightened its
  tolerances left them tightened for the next solve on the same solver when that solve had no
  restoration.
- **Fixed (`advanced.restoration_mode = kL1Nested`): a `return_best` exit inside restoration
  reports the best iterate's constraint values and diagnostics.** The substituted best iterate
  lies outside restoration, but the result emptied its declared constraint values and
  stationarity diagnostics as if it were a restoration point.
- **Changed (`advanced.restoration_mode = kL1Nested` only): the nested restoration's return adds
  no filter entry.** Waechter-Biegler 2006 Algorithm A step A-9 augments the filter with the
  entry iterate only, and Ipopt adds nothing on the return; hven also added the returned point
  (Uno's practice). The proximal mode is unchanged.
- **Changed (`kL1Nested` only): the nested phase keeps its own inertia-correction memory.** The
  phase starts with no delta_w^last (experimental `ipm.published_inertia_correction`) and no
  degeneracy latch, and the return puts the original problem's back, as Ipopt's restoration
  algorithm has its own perturbation handler.
- **Added: experimental `ipm.gradient_scaling` (id 21; off by default).** Waechter-Biegler 2006
  Sec. 3.8 / Ipopt's gradient-based scaling: at the caller's start point the objective is scaled
  by min(1, 100 / ||grad f||_inf) and each constraint row by min(1, 100 / ||grad c_j||_inf) (floor
  1e-8; the rule is the SQP scaler's, `compute_problem_scaling_from_norms`). The objective factor
  multiplies `objective_scale`. The convergence tests compare the scaled problem's stationarity,
  feasibility and complementarity with the tolerances and, as Ipopt's
  OptimalityErrorConvergenceCheck does, the caller-unit stationarity, constraint violation and
  complementarity with 1, 1e-4 and 1e-4 (acceptable exits: 1e10, 1e-2, 1e-2; not inside the
  nested restoration phase, which converges on its own problem); for the last, the barrier
  parameter's floor is min(tolerances, 1e-4 times the objective factor) / 11 and its smallest
  value min(barrier_min, half that term), as in Ipopt's IpMonotoneMuUpdate and its default
  mu_min; the result (x, f, multipliers, constraint values, diagnostics) and the iteration
  events are in the caller's units; a warm start's multipliers are taken in the caller's units.
  The iteration records' `*_caller` keys are in the caller's units (the feasibility is each row's
  residual over its row factor, the nested phase's elastic rows included), and `ipm.solve.begin`
  reports the objective factor the solve runs at (objective_scale times the gradient factor,
  which is computed before the event).
- **Added: experimental `ipm.relax_inequality_rows` (id 20; off by default).** Waechter-Biegler
  2006 (35) applied to the rows, as Ipopt relaxes d_L/d_U: the engine's inequality rows
  c_I(x) <= 0 become c_I(x) <= eps_j, eps_j = min(1e-4, bound_relax_factor * max(1, |b_j|)) with
  b_j the bound the row was declared with (Ipopt's relax_bounds on d_L/d_U, its constr_viol_tol
  cap; applied in the caller's units before the `ipm.gradient_scaling` row factor), giving
  opposed row pairs (NET3) a strict interior. The tolerances read the relaxed rows; the result's
  constraint values and the iteration events are measured against the original rows. Inert at
  bound_relax_factor 0.
- **Changed (experimental `ipm.line_search_alpha_min` with `acceptance_mode = kFunnel` only): the
  funnel's switching condition is Kiessling-Leyffer-Vanaret 2026 Eq. (10),** m_f(d) >= 0.999 h^2
  on the full direction (no step length, no theta_min gate; delta 0.999 is Uno's default), in
  place of Waechter-Biegler 2006 (19). The filter is unchanged. On a problem whose violation is
  bounded away from 0 (h >= 1 everywhere), f-type steps are now possible where (19) never allowed
  them.
- **Changed (same configuration): the funnel width is kept across barrier-parameter events.**
  KLV's width is non-increasing over the whole run (Theorem 1; Uno's FunnelMethod::reset keeps
  it), and h does not depend on mu, so a new barrier subproblem keeps tau; it is derived anew,
  max(1, 1.5 h), only at a phase boundary and at a restoration entry. Before, every mu event
  re-derived it.
- **Changed (same configuration): the restoration exit test is KLV Algorithm 2's**,
  h <= beta min(tau, h(x_resto)), where the funnel required h <= tau and h <= beta h(x_resto).
- **Changed (same configuration): the funnel's initial width is KLV 2026 Table 1's**,
  tau_0 = max(100, 1.25 h_0) (the SQP engine's funnel uses the same values), where it was
  max(1, 1.5 h_0) (Uno's option defaults). At a feasible start the width of 1 held every iterate
  on the funnel's edge with steps of about 1e-5: HS84 and HS85 reached the iteration limit, and
  now solve in 69 and 30 iterations. On the 142 problems with `acceptance_mode = kFunnel`: solved
  131 against 127 (HS84, HS85, NET3, YORKNET newly solved, none lost), no wrong answer; BT7 and
  DECONVC end at another local minimum (360.38 for 306.5; 2.57e-3, the filter's, for 8.1e-8).
- **Added: experimental `ipm.published_multiplier_estimate` (id 23; off by default).**
  Waechter-Biegler 2006 Sec. 3.6 / Ipopt's least-squares starting multipliers: the right-hand side
  of (36) carries the bound multipliers (grad f - z_L + z_U on the variables, the slacks' bound
  multipliers on the slacks), and the estimate is discarded (equality multipliers start at 0)
  when the max-norm of its multipliers exceeds 1e3 (Ipopt's constr_mult_init_max) or the problem
  is square.
- **Added: experimental `ipm.step_residual_test` (id 25; on by default, above).** Waechter-Biegler
  2006 Sec. 3.10 / Ipopt's PDFullSpaceSolver: every step solve on the sparse KKT factorization is
  refined against the factorized matrix (at least one step, at most 10, ratio target 1e-10), and a
  solve whose residual ratio stays above 1e-5 is redone on a fresh analysis of the matrix (new
  ordering, weighted matching and pivot order; the inertia correction re-runs on it), once per
  iteration -- Ipopt's Pardiso interface redoes its symbolic factorization whenever pivots were
  perturbed. Measured on YORKNET: refactorizations into the start's analysis returned steps with
  residual ratio 1 (multipliers to 8e12) that refinement could not repair. New counters
  `ipm.step_refinement_solves`, `ipm.step_reanalyses`; new test-only fault injector
  `SparseSolveFaultInjector`.

### SQP and the QP subproblem

The SQP figures below are measured on hven's 119 development problems, each run with the exact
Hessian and with the quasi-Newton approximation. An experimental key became a default in 0.2.1
only if, in both Hessian modes, it solved no fewer problems (a problem whose status changes counts
as solved if it solves from most of four starts: the published one and three perturbed ones), gave
no more wrong answers, and cost at most 5 % more iterations and subproblem work (geometric mean
over the problems both settings solve). The SQP keys below did not pass it and stay off.

- **Fixed: an "optimal" subproblem answer that is missized or not finite is a failed subproblem
  (SQP).** The driver read a kOptimal QP answer on trust: a NaN in the step could be measured as a
  zero step and accepted without a judgement, the model was evaluated at a non-finite trial point,
  and a missized step or multiplier block was added to the iterate unchecked or thrown out of the
  solve as `std::invalid_argument` (`evaluate_kkt: multipliers sized ...`). Every place a QP answer
  enters the driver now checks the step and both multiplier blocks for size and finiteness: the
  major's answer (whichever kernel or tier produced it) is demoted to `kNumericalError` with its
  multipliers cleared and takes the existing failure routing (a non-finite or missized step is not
  retried: the elastic tier at a violated linearization, else the subproblem-failure exit; broken
  multipliers with a usable step take the retry ladder); a second-order correction counts as a
  failed re-solve (`soc_qp_infeasible`) and the original rejection stands; an elastic rung ends the
  ladder as a non-optimal rung does. No kernel is known to return such an answer, and no default
  solve changes (no counter or reference trace moved). Tests: `SqpOptimalAnswerSeam.*`, through a
  new test-only fault injector at the subproblem retry ladder (`docs/testing.md`).
  The check runs at the SOURCE, once per kernel answer, where it enters the driver and in the
  kernel's own dimensions: before the quasi-Newton lift's un-lift drops the auxiliary entries
  (a NaN there was invisible), before the `qp.mode` trace line, the tier counters, the SSN
  proximal centre and the stored warm data read it. A broken walk answer leaves the state of the
  walk's own failed exit (its certified bound exports are taken back, as for a refused inexact
  answer, so they no longer seed a retry or the warm start); a broken SSN exit is an escape
  (`ssn_escape_singular`), a broken interior-point exit the tier's numerical escape
  (`ipqp_escape_numerical`; it threw `std::logic_error` before), a broken face refinement a
  refused one. The check also reads the bound multipliers for finiteness. Tests:
  `SqpAnswerSourceSeam.*`, one per route (walk, SSN, interior-point tier, face refinement, cap
  retry, mixed lift, fallback rung B, elastic rung, second-order correction, restoration).
  A refused answer now leaves the state a failed solve leaves, everywhere. The check reads the
  size of every returned block -- the bound prices and the activity (bound states, active rows,
  trust-region pins) too, not only the step and the multipliers -- and, for the interior-point
  tier, its slacks and bound duals. A refused walk answer invalidates the walk's factorization
  cache (no hot handle built on it is exported or reused, as after the walk's own
  `kNumericalError`), and its second-order report is cleared to a failed exit's; a refused SSN
  exit drops a deferred certificate it carried; a refused interior-point exit is traced as it is
  counted (one `ipqp.escape` line, reason `numerical`, per re-filed escape; a refused budget exit
  stays the budget escape it was and reads unusable). The dual-sign reading refuses a bound-price
  vector that does not match its activity. Sound answers take the path they took: every recorded
  subproblem answer, and every counter on the development problems, is unchanged. Tests:
  `SqpAnswerSourceSeam.*` adds the lifted face, SSN and interior-point guards, the tier-solved
  elastic rung, missized and non-finite bound prices and activity, the absent hot handle, the
  escape line, and a refused answer against the test's stand-in for the walk's own failed exit (same
  later rows, answer, counters and warm data). A refused interior-point answer DROPS the tier's warm
  carry (deliberate and conservative): the main route drops it after every escape, and on the
  elastic rungs, where a native escape of the tier keeps its carry, a refused answer does not,
  because a refused answer's iterate is not reused.
  (`QpAnswerGuard.ARefusedInteriorPointAnswerDropsTheWarmCarry`.)

- **Fixed: the walk certified a non-stationary point as an optimal QP answer (quasi-Newton MSS1),
  and the stationarity reading could excuse a residual as large as the gradient.** The terminal
  certificate's stationarity reading subtracts each column's rounding floor fl_i = c_i u m_i, the
  error bound of evaluating the residual in double, and m_i sums the magnitudes of the terms,
  multiplier terms included. On a face whose equality rows are numerically dependent (MSS1, majors
  16-30: 73 rows of norms 1e-35 to 2) the certificate's own unregularized face re-solve, and the
  terminal mu-free rescue, return multipliers of 1e70 and more on MKL Pardiso: the floor (8e20)
  then excused any residual (1.8e19), and the walk returned kOptimal at q = 1.33 where the optimum
  is -0.14 (best-multiplier stationarity 0.96 of the data scale). The rounding excuse is now bounded
  at the tolerance itself: a column holds iff R_i <= tau_S s + min(fl_i, tau_S s), where R_i is the
  residual computed in double where fl_i <= tau_S s and the EXACT residual of the returned point
  and multipliers (an integer long accumulator, rounded once) where fl_i > tau_S s, so every
  certified column's true residual for the RETURNED multipliers is within 3 tau_S s, whatever their
  size. When a stationarity failure comes from such a column, the certificate is read once more on
  least-squares multipliers fitted at the same point and working set (unit-norm rows, Tikhonov
  regularized, refined against exact residuals, sign-violating members dropped up to twice; at most
  two fits per solve, one factorization each, counted in
  `diagnostics.terminal_certificate.resolves`, an adoption in `resolve_adoptions`), which are
  exported iff the whole certificate then holds. On MKL Pardiso the MSS1 answers leave kInexact
  (the walk's own gray-row point). On Apple Accelerate, whose LDL^T solves the same face as a
  nonsingular KKT system, majors 16 and 30 end kOptimal at the exact KKT point of the stored data --
  the QP's unique solution, H being positive definite with equality rows only -- certified on its
  returned multipliers (1e13 to 1e23 on rows of norm 1e-14 to 1e-23; exact residual 1.5e-11 of the
  data scale at major 16). An audit of every kOptimal main-QP answer on the development problems
  (experimental keys off; 2172 with the exact Hessian, 3104 quasi-Newton) against the
  original QP data with the best sign-admissible multipliers found these 15 MSS1 answers and no
  other failing one; replayed under the final rule, 10 answers read some column exactly (ALLINITC,
  CRESC100, CRESC50), all certified with an exact residual at most 0.56 of the tolerance, and every
  replayed answer is identical to the previous rule's. SAWPATH's first QP (a correct optimum whose
  matrix terms reach 7e12) is certified on refined multipliers (stationarity 4e-14 of the data
  scale; the walk's own multipliers read 137x the tolerance exactly). On the development problems
  (both Hessian modes, keys off) against the previous rule, one run's counters move and no status,
  objective, major or factorization count of the solve: quasi-Newton MSS1, where four
  subproblem answers (two main, two second-order) whose stationarity the data-scale cap had excused
  now leave kInexact and are accepted as such (+2 QP minor iterations, +46 certificate
  factorizations in `resolves`, 127 -> 173 over the 119 quasi-Newton runs; 0 with the exact
  Hessian).
  What the certificate speaks for, exactly: stationarity of the RETURNED x, lambda_e, lambda_i, z on
  every column not held by a trust-region bound. The certificate reads the walk's effective problem,
  where a trust-region-held variable is a pinned column priced by the bound's multiplier; the walk
  then exports without that price (`QpSolution::tr_active`, `z(i) = 0`, by design), so on a
  trust-region-held column the returned residual is that bound's multiplier and its SIGN is what is
  certified, not its smallness. (`QpTerminalCertificate.
  ATrustRegionHeldColumnReturnsItsBoundMultiplierAsTheResidual`.) The rounding floor also carries
  the standard model's underflow term, (c_i + 4) denorm_min: a column whose products all underflow
  to zero no longer reads a zero floor and a rounded-to-zero residual (`QpTerminalCertificate.
  UnderflowingProductsDoNotHideAResidual`: a true residual of 500 denorm_min, previously certified
  at a tolerance of denorm_min). `ExactAccumulator::value()` is now the exact sum correctly rounded
  once (nearest, ties to even, from the integer digits with a sticky bit; subnormal results,
  overflow to infinity and negative sums included), where it dropped all but the three leading
  32-bit digits (1 + 2^-53 + 2^-107 read 1, not 1 + 2^-52); the certificate's bound on it is
  unchanged and now conservative. Tests: `ExactAccumulator.Value*`.
  Tests: `QpTerminalCertificate.HugeMultipliersDoNotExcuseAResidual`,
  `QpTerminalCertificate.HugeMultipliersHideHalfTheDataScale`,
  `QpTerminalCertificate.ANecessaryLargeMultiplierIsReadExactly`,
  `QpTerminalCertificate.LeastSquaresMultipliersCertifyAnOptimumOnDependentRows`,
  `ExactAccumulator.ValueIsTheExactSumRounded`, `WalkKernelFix.MSS1*`,
  `QpRdvRankRepair.SawpathQp1*`.

- **Added: experimental key `qp.restore_face_before_pricing` (id 26, bool, default false).** Set,
  the walk removes the dual-regularization bias from its working rows before it prices a release:
  at a KKT point of the working set whose working rows miss feasibility_tol x their row scale (the
  bias mu*lambda), the face is re-solved mu-free (the stagnation reading's re-solve, adopted only if
  every row and bound holds) and the multipliers priced are that point's. Off, the walk prices at
  the regularized point: on HS92 under `sqp.trust_region_shrink_to_step` (majors 105-108) a row of
  norm 2.2e-3 missed by 3e-6 made the post-release direction a residual correction that ascended
  and re-entered the released bound at alpha = 0 (kNumericalError, four majors, then the solve).
  Established active-set solvers refine onto the working set before such a decision
  (Bartlett-Biegler's qpSchur: iterative refinement for "a constraint in the current working set
  violated by more than the allowed tolerance"; SQIC). Why it stays off: on the development
  problems it changes the counters of 30 problems with the exact Hessian and 31 quasi-Newton; with
  the exact Hessian SPANHYD is solved at the published start (to the SIF optimum 239.738, from a
  numerical error) but from only 1 of 4 starts, and CRESC100 drops to 2 of 4 starts;
  quasi-Newton factorizations rise 6.7 % (geometric mean). Together with
  `sqp.trust_region_shrink_to_step` it removes that key's HS92 loss (solved from 0 of 4 starts ->
  4 of 4), but CRESC100 then solves from 2 of 4 starts (3 of 4 with
  `sqp.trust_region_shrink_to_step` alone, 4 of 4 with neither key), so the pair does not pass the
  rule above either. Test: `WalkKernelFix.HS92FaceRestoredBeforePricing`.

- **Added: experimental key `sqp.trust_region_reset` (id 19, bool, default false).** Set, every
  SQP major iteration starts with a trust-region radius of at least Delta0 = max(trust_region_min,
  0.1 * trust_region_initial), the radius a restoration already resumes at: after an accepted step
  the radius is max(Delta, Delta0) (after the growth rule), and a warm-started radius is raised to
  Delta0. This is the start-of-iteration reset of Fletcher-Leyffer-Toint 2002 (Fig. 2) and
  Kiessling-Leyffer-Vanaret (Algorithm 3), which their convergence proofs use (FLT02 Theorem 7);
  without it an accepted step carries its radius on, however small. Off, nothing changes. Tests:
  `RadiusReset.*` (funnel and a filter) and `RadiusResetWarm.*`
  (`tests/sqp/test_sqp_radius_reset.cpp`).

- **Added: experimental key `sqp.trust_region_shrink_to_step` (id 22, bool, default false).** Set,
  a rejected SQP trial shrinks the trust-region radius to half of min(Delta, ||d||inf), d the
  subproblem step the trial was built from (the original step when a second-order correction was
  tried), and the non-finite step rollback shrinks the radius of the step it undoes the same way;
  the radius floor reads that value. This is Kiessling-Leyffer-Vanaret's rejection rule (Sec.
  2.3.1): without it a rejection halves Delta whether or not the step was bound by it, and every
  halving that stays above ||d|| re-solves the same subproblem to the same step. The QP-failure
  retry's shrink rung is unchanged. Off, nothing changes. On the development problems (exact
  Hessian and quasi-Newton): rejections -17 % and -32 %, QP minor iterations -14 % and -38 % on the
  problems both settings solve. With the exact Hessian HS92 is lost to a QP numerical failure on
  the changed path: the active-set walk priced a bound release at a point its dual regularization
  had moved off a working row, and the step after the release ascended
  (`qp.restore_face_before_pricing`, above, removes that failure, but the two keys together lose
  CRESC100), so the default stays off. Tests:
  `Strategies/RadiusShrinkToStep.*` (funnel and a filter) and
  `SqpSolverNonfiniteRollback.UnderShrinkToStepTheRollbackRadiusIsBelowTheUndoneStep`.

## 0.2.0 — M8: the interface break and the final API round

This release carries the M8 interface break (groups B1-B8), the interface groups that follow it, the final
API round and the solver work of M8. How to move code written against an earlier hven is in
`docs/migration-0.2.md`.

The entries were written as each change landed and are kept as written. Where a later entry changes
what an earlier one introduced (an option added and later moved behind the experimental interface
or removed, a counter group added and later folded or removed), the later entry describes this
release; `docs/migration-0.2.md` and the reference pages describe the release as shipped. One
behaviour change on default solves was found after the final API round; it is declared in that
round's entry for the removal of the QPD degeneracy arms.

### The M8 final API round

#### Results, iteration records and the trace

- **Added: the QP second-order evidence report; one behaviour change, on invalid options only.**
  Every QP answer carries
  `QpSecondOrder` (`certified` / `convex` / `indicated` / `unverified`; STABLE) and its provenance
  `QpSecondOrderDiagnostics` (DIAGNOSTIC): on the QP solution, the ledger
  (`SolveRecord::second_order`, `second_order_diagnostics`), the SQP iteration record
  (`SqpIterationInfo::qp_second_order`, `SqpIterationDiagnostics::qp_second_order_diagnostics`:
  callback, history, trace keys `iter.sqp.qp_second_order` and
  `iter.diagnostics.sqp.qp_second_order_diagnostics`) and four diagnostic counters
  (`qp_second_order_{certified,convex,indicated,unverified}`). The report itself is
  reporting-only: no solver decision reads it, and apart from the invalid-option Farkas change
  described below, every pre-existing output is unchanged. No 0.2.0 QP kernel returns `certified`; a
  caller's `qp.hessian_known_convex` is never credited. User-visible text no longer calls an
  inertia read "trusted": it is an agreeing read, evidence rather than proof
  (`docs/qp-subproblems.md`, "Second-order evidence"; `docs/known-limitations.md`). Rebuild:
  `SqpIterationInfo`, `SqpIterationDiagnostics`, `IterationRecord`, `SolveRecord` and
  `SqpCounters` change size. The one behaviour change: the QP's Farkas infeasibility certificate
  now fails closed (no `kInfeasible` from it) when its threshold is negative or not a number,
  which is reachable only with invalid options on a directly driven QP engine; the SQP engine
  refuses those options before any QP runs.
- **Fix: on column-scaled SQP solves the callback, trace and best-iterate diagnostics were reported
  in scaled variables** (reporting). The callback event's and `best_iterate`'s `stationarity`,
  `feasibility` and `complementarity` were measured before the column map, in the engine's scaled
  variables (`SqpOptions::column_scaling` `kAlways`, or `kAuto` when its gate fires): on HS071
  under row and column scaling the event stationarity read 4x the caller's. They are now measured
  in the caller's variables and units under every scaling, as the primary result always was;
  the trace `iter` line and `history` records (their `*_caller` members) were already in the
  caller's units and do not move. Also, an SQP `best_iterate` is now measured at the
  sign-repaired prices it exports (it was measured at the prices before the repair), and a
  best iterate that describes exactly the primary point (`x`, `lambda`, `z`, `g` equal) carries
  the primary's stored diagnostics, so the two never disagree about one point;
  `docs/migration-0.2.md` had claimed bitwise agreement without that. No status, counter, point
  or engine-unit (tested) value moves; the values a user sees move on column-scaled solves and on
  an SQP best iterate whose prices the sign repair moved.
- **Fix: `IpmTiming::other_seconds()` is evaluated once and stored** (reporting). The derived
  timing was recomputed by each reader; even defined out of line, its own translation unit
  inlined it into the `solve.end` emission and rounded the subtraction chain differently under
  the fast floating-point mode (a 4-ulp mismatch on Windows). It is now computed once when the
  total is taken and both the accessor and the trace read the stored value. `IpmTiming` gains a
  private member written by one friend (no longer an aggregate); `other_seconds()` keeps its signature (now `noexcept`)
  and is 0 on a result whose solve ended by an exception before its total was taken.
- **Interior point: an attempt that ends a phase is on a TERMINAL record** (12b-3; the SQP's rule
  of 12b-2, so the last record of a failed solve describes what failed on both engines). When the
  attempt made from the last point decides the exit -- an uncorrectable or no-numerics
  factorization, a non-finite direction, a line search with no evaluable trial, or a no-numerics
  factorization or un-evaluable line search stopping the solve at the acceptable level -- one more record at the same point carries it
  (callback event, `IpmResult::history`, trace `iter` line, console). `iterations` and every counter
  are unchanged, so `history.size()` is `iterations` + 1 on those exits; a callback's action on the
  terminal event is ignored. Solver behaviour is unchanged. See `docs/migration-0.2.md`, "12b-3".
- **SILENT SEMANTICS CHANGE, SQP: an SQP iteration record describes the attempt that ENDED at its
  point** (12b-2; the interior point did so at 12b-1, so both engines now share IPOPT's and SNOPT's
  convention). One builder fills every carrier -- the callback event, `SqpResult::history`, the trace
  `iter` line, `best_iterate` and the console line -- so record k is the state at x_k (`f`, residuals,
  `trust_radius`, `violation_l1`, `watchdog`, `rolled_back`, `factorizations`) plus the attempt that
  ended there: the subproblem solved at the previous record's point and the step test's verdict
  (`tier`, `step_norm`, `accepted`, `soc`, every other `sqp` member, `diagnostics.sqp` but
  `elapsed_seconds`). A rejected trust-region attempt or failed QP is carried by the next record, at
  the same point, with its verdict and `step_norm` 0. A solve's (and a restoration phase's) first
  record has every step member absent. `step_norm` is now the measured `||x_k - x_(k-1)||_inf` in the
  caller's units (was `||p||_inf` of the QP step leaving the point). The record a restoration phase
  hands back to has `tier` kRestoration, the triggering attempt's QP facts and verdict and
  the phase's displacement as `step_norm`; no row is inserted. `rolled_back` moves to the record AT the
  restored point (as on the interior point); `factorizations` is the count when the point was
  measured. `SqpIterationInfo::qp_solved`, `elastic`, `trust_region_binding`, `step_limit_binding`,
  `SqpIterationDiagnostics::elastic_clamped`, `restoration_seed_used` become `std::optional<bool>`
  (BOOL TRAP: `if (r.sqp->qp_solved)` now tests engagement -- use `.value_or(false)`);
  `active_set_size` and the diagnostics' active-set and work counts become `std::optional<Index>`.
  An attempt that ENDS the solve (a subproblem failure, the trust-region floor, a restoration phase
  that ends the solve or is refused) is on one more TERMINAL record at the same point, like a rejected
  attempt's: one extra history row on those exits only, counters unchanged. Solver behaviour is
  unchanged. See
  `docs/migration-0.2.md`, "12b-2".
- **SILENT SEMANTICS CHANGE: an interior-point iteration record describes the step that REACHED its
  point** (IPOPT's and SNOPT's convention; SQP to follow). One builder fills every carrier -- the
  callback event, `IpmResult::history`, the trace `iter` line, `best_iterate` and the console line --
  so record k is the state at x_k plus the step that produced x_k. Anyone reading step members off
  history row k (`step_norm`, `accepted`, `soc`, `watchdog`, the `ipm` block's alphas,
  regularizations, inertia corrections and line-search trials, the diagnostics' merit, penalties and
  rejection facts) now gets what row k-1 held. A phase's first record has every step member absent
  (`std::nullopt`; `null` in the trace; `-` on the console). `IterationRecord::soc` / `watchdog`,
  `IterationEvent::step_norm` and `IterationSnapshot::step_norm` become `std::optional` (the event's
  0 at a phase's first iterate is now absent). `ipm.mu` is the barrier parameter AT the point in the
  CALLER's units on every carrier (the history row used to carry the engine-unit value of the step
  leaving it; `diagnostics.ipm.mu_internal` is the engine's). The event's `alpha_primal` /
  `alpha_dual` are the lengths actually taken (they were the fraction-to-boundary maxima, now
  `diagnostics.ipm.alpha_primal_boundary` / `alpha_dual_boundary`); `regularization_dual` is the
  step's dual shift on either inertia path on every carrier; `IterationRecord::factorizations` is the
  count when the point was reached. `diagnostics.ipm.barrier_objective` is renamed
  `barrier_objective_next_mu` (it is AT the point, under the next record's mu); `merit_penalty_*`
  and `eval_exceptions` become optional. `step_norm` stays the inf-norm over x of the step taken
  (`||x_k - x_(k-1)||_inf`), where IPOPT prints the unscaled direction incl. slacks (declared
  departure). Solver behaviour is unchanged (88-fixture replay 0 differences). See
  `docs/migration-0.2.md`, "12b".
- **Reported bound complementarity charges a signed SQP bound price to its ACTIVE bound** (bug fix
  in a reported diagnostic; solver behaviour unchanged). `SolveResult::complementarity` split a
  signed bound multiplier by sign alone, `max(z,0)(x-l) + max(-z,0)(u-x)`. The SQP exports
  `z = grad L` at an active bound, so a rounding-level wrong-signed price at an active LOWER bound
  was multiplied by the distance to the UPPER bound (observed: `-1.57e-7 x 1200 = 1.9e-4` at a
  genuine KKT point; `-1.66e-14 x 1e9`). On the SQP engine, where exactly one finite bound is within
  `feasibility_tol`, `z_j` now belongs to that bound: its product is `|z_j|` times the distance to
  it, and a wrong-signed `z_j` is a dual-sign violation charged at `|z_j|` to
  `SolveResult::stationarity`. A price on an absent bound is charged to `stationarity` too; a fixed
  variable (`l == u`) charges nothing (its violation is in `feasibility`); neither bound active
  keeps the split by sign. The same rule applies to the callback event's three diagnostics and the
  best-iterate snapshot. Values are unchanged wherever every price has the right sign at its
  active bound, and on the interior-point engine. Known remaining difference: the SQP termination
  test has no bound-complementarity term, so the reported `complementarity` and
  `SqpResult::convergence.complementarity` are not one function (`docs/migration-0.2.md`, "Reported
  bound complementarity").
- **Why a QP subproblem ended `kInexact`: `QpInexactReason` and `QpInexactDisposition`** (public,
  `hven/core/solver_status.h`, with `to_string`). `QpInexactReason` (`row_feasibility`,
  `multiplier_sign`, `stationarity`, `complementarity`, `second_order_unverified`) is the first
  condition of the QP's optimality test a `kInexact` answer fails; `QpInexactDisposition`
  (`accepted`, `refused_multiplier_sign`, `refused_residual`, `refused_curvature`) is what the SQP
  engine did with it. They are carried on `SqpIterationInfo::qp_inexact_reason` /
  `qp_inexact_disposition`, on the trace row as the new trailing `iter.sqp` keys
  `qp_inexact_reason` / `qp_inexact_disposition` (string or `null`; the `sqp` block's arity moves
  36 -> 38), and on the ledger's `SolveRecord::inexact_reason`. `qp_status` is unchanged: it is
  the effective status (an accepted inexact answer reads `kOptimal`, a refused one
  `kNumericalError`), and the new fields say what the QP solver itself returned. Four SQP
  diagnostics counters are renamed to the enums' spellings: `qp_inexact_accepted_row_gray` ->
  `qp_inexact_accepted_row_feasibility`, `qp_inexact_accepted_second_order` ->
  `qp_inexact_accepted_second_order_unverified`, `qp_inexact_refused_sign` ->
  `qp_inexact_refused_multiplier_sign`, `qp_inexact_refused_reading` ->
  `qp_inexact_refused_residual` (also in `solve.end.counters`). New page `docs/qp-subproblems.md`
  states the statuses, the five reasons and the acceptance rule; `QpSubproblemsDoc.ConstantsMatch`
  keeps its constants equal to the code's.
- **One iteration shape for both engines (O5).** `IpmIterationRow` and `SqpIterationRow` are
  removed. `IterationRecord` (the `history` rows and the trace `iter` row) now carries the same
  `IpmIterationInfo` / `SqpIterationInfo` the iteration callback's `IterationEvent` carries (moved
  from `solve_result.h` to `hven/solver/iteration_record.h`, which `solve_result.h` includes), plus
  a new `diagnostics` member (`IterationDiagnostics` holding `IpmIterationDiagnostics` /
  `SqpIterationDiagnostics`): everything the row reported beyond the callback's block, explicitly
  unstable (changes in a minor release, never in a patch). The callback stops using sentinels: the
  IPM block's `alpha_primal`, `alpha_dual`, `regularization_primal`, `regularization_dual`,
  `inertia_corrections` and `line_search_trials`, and the SQP block's `verdict`,
  `regularization_dual`, `qp_status` and `qp_minor_iterations` are `std::optional`, absent where
  the trace row writes `null` (an interior-point event at a phase's first point; an SQP row without
  a solved subproblem; `inertia_corrections` for a non-finite Newton direction, which read -1).
  Trace: the `iter` line's engine object now holds only the stable keys and a new
  `"diagnostics": {"ipm"|"sqp": {...}}` object holds the rest; every key keeps its name and value
  (the three golden lines re-derived; values proven identical key by key). Console output is
  unchanged. `examples/09_callbacks_and_stop.cpp` and `docs/getting-started.md` section 7 show the
  engine block.
- **Trace keys are the members' names (O4).** A key is the C++ member's name and a duration is
  `<what>_seconds`; each key and its member are renamed together (`docs/migration-0.2.md`, "Trace
  keys are the members' names", has the full table). `solve.end`: `wall_s` -> `wall_seconds`; the
  `ipm` block's seven timings take `IpmTiming`'s names (`total_seconds`, `preprocessing_seconds`,
  `evaluation_seconds`, `kkt_seconds`, `print_seconds`, `solver_initialization_seconds`,
  `other_seconds`); the `sqp` block's `obj_scale`, `col_spread` -> `objective_scale`,
  `column_spread`. `solve.begin`: `me`, `mi` -> `equality_rows`, `inequality_rows` (both engines),
  `n_reduced` -> `reduced_variables`, `max_acceptable_iterations` -> `acceptable_iterations`,
  `initial_mu` -> `barrier_initial`, `obj_scale` -> `objective_scale`, `kkt_dim` / `kkt_nnz` ->
  `kkt_dimension` / `kkt_nonzeros`, `ws_algebra` -> `working_set_algebra`. `iter`:
  `SqpIterationInfo::tr_binding` / `cap_binding` -> `trust_region_binding` / `step_limit_binding`,
  `SqpIterationDiagnostics::t_s` / `pred_df` -> `elapsed_seconds` / `predicted_decrease`. The
  `iter` core keys do not change, but `IterationRecord`'s members take their names: **`stationarity`
  is now the tested value** (it was the caller-unit one, now `stationarity_caller`; the old
  `tested_stationarity` is gone), likewise feasibility and complementarity. Values do not change
  (the three golden files re-derived and proven key by key). `docs/trace-schema-v1.md` gains
  section 6.1, the two extensible regions (`solve.end.counters`, `iter.diagnostics`), where a
  reader reads a missing key as absent.
- **The last trace keys take their members' names; one join-key name (step 12c).** The row index
  that joins records is `iteration` everywhere it appears: the `iter` record's key `iter`,
  `message`'s `iter` (`MessageTraceEvent::iter`) and `ipm.phase.exit`'s `iter` (`IpmIterate::iter`)
  -> `iteration`, and the join rule is (`ipm.phase`, `iteration`). The `iter` record's `step` ->
  `step_norm`. `ipm.phase.exit`: `total_s`, `func_s`, `kkt_s`, `print_s` -> `total_seconds`,
  `evaluation_seconds`, `kkt_seconds`, `print_seconds`. `ipm.kkt_analysis`: `kkt_dim`, `nnz`,
  `analysis_time_s` -> `kkt_dimension`, `kkt_nonzeros`, `analysis_seconds`. Members renamed with
  their keys. Values and key order do not change (the three golden files and 32 hand-written unit
  lines re-derived and proven key by key).

#### Renamed, moved and removed

- **`StopReason::kRestorationWorkLimit` renamed `kRestorationStalled`** (trace string
  `restoration_work_limit` -> `restoration_stalled`). The exit is the restoration phase's no-progress
  stall (its best violation did not fall by 10% over its stall window), not a work budget, and the
  old name collided with `SolveStatus::kWorkLimit`. Its result message is corrected to match: it
  said the phase "spent its own factorization budget"; it now reads "stalled: the restoration phase
  made no progress over its stall window and handed back a point the resume tests refused".
- **`StopReason::kInconsistentEqualities` removed** (trace string `inconsistent_equalities` as a
  stop reason). It was retired: no engine has produced it since the equality basis hands every row
  back to the QPs. The stop reasons after it are renumbered contiguous (`kRestorationRefused` 11 ->
  10, ... `kCallerStationarityStalled` 19 -> 18); compare enumerators or `to_string`, never the
  integers. `MessageKind::kInconsistentEqualities` (the live notice) is unchanged.
- **`MessageKind::kInterruptSkippingPhases` and `kStopRequestedSkippingPhases` merged into
  `kStopSkippingPhases`** (trace `message.kind` `stop_skipping_phases`, with `s` = `callback` /
  `token`), the way `stop_at_iteration{s}` already folds the two stop sources. The message kinds
  after it are renumbered contiguous. Console text is unchanged.
- **`ElasticEntry` / `ElasticLadderRow` renamed `SqpElasticEntry` / `SqpElasticLadderRow`**: SQP-only
  records, siblings of `SqpIterationInfo` and `SqpElasticRungEngine`. Trace keys (`ladder`) and
  strings are unchanged.
- **`SqpAdvancedOptions` renames** (rule O: words, not abbreviations; a start value is
  `<parameter>_initial`): `qp_dump_dir` -> `qp_dump_directory`, `ssn_lm_sigma_c` ->
  `ssn_levenberg_marquardt_scale`, `ssn_lm_sigma_exponent` -> `ssn_levenberg_marquardt_exponent`,
  `elastic_rho0_headroom_rungs` -> `elastic_rho_initial_headroom_rungs`. Defaults, ranges and
  behaviour unchanged; the options dump and validation messages use the new names.
- **`dense_factorization` renamed `dense_policy`** (rule O: a field holding an option enum takes
  the enum's name): `IpmLinearOptions::dense_policy`, `SqpLinearOptions::dense_policy`
  (options dump `linear.dense_policy`) and `linear::SymmetricFactor::Options::dense_policy`. Type
  (`DensePolicy`), default and behaviour unchanged.
- **Removed `IpmLinearOptions::max_dense_dimension` and `SqpLinearOptions::max_dense_dimension`**
  (options dump `linear.max_dense_dimension`). They were reserved slots: `validate()` accepted only
  the empty value and refused every engaged one, so no caller's results change; code that named
  them stops compiling. `DensePolicy::kAuto` keeps the library's threshold. A caller threshold, if
  one is ever offered, arrives first as an experimental option.
  `linear::SymmetricFactor::Options::max_dense_dimension` (the factor layer's real kAuto threshold)
  is unchanged.
- **`QpSolveOverrides` moved to `hven::detail`** (`<hven/detail/qp/qp_solve_overrides.h>`, out of
  `<hven/qp/qp_types.h>`). It is the SQP driver's per-solve plumbing into the QP engines; no public
  entry point accepts it.
- **The backend-boundary tallies moved to `hven::linear::detail`**
  (`<hven/detail/linear/analysis_tally.h>`, out of `<hven/linear/symmetric_factor.h>`):
  `SolveContext`, `kSolveContextCount`, `SolveContextScope`, `SolveTally`, `AnalysisTally`. They are
  thread-local instrumentation scopes opened only by library internals; the `SqpCounters`
  `backend_symbolic_*`, `backend_solves_*`, `backend_solve_rhs_*` and `backend_solve_refine_*` fields
  they feed are unchanged.
- **`options_fingerprint` moved to `hven::detail`** (out of `<hven/qp/qp_types.h>`, into
  `<hven/detail/qp/walk/walk_engine.h>`) as `detail::options_fingerprint(const QpOptions &,
  const detail::QpExperimental &, int threads)`: the hot-handle reuse key now folds the engine's
  resolved experimental configuration too. It is compared only between engines of one process, so
  no caller's results change.
- **Terminal-certificate and dependency counters renamed** (one spelling, Rule O). `TerminalCertCounters`
  is now `TerminalCertificateCounters` and its 20 fields lose the `terminal_cert_` prefix
  (`terminal_cert_row_gray` becomes `row_feasibility`). `QpCounters`' 20 flat `terminal_cert_*`
  fields become the nested `QpCounters::terminal_certificate` (same bytes, same offsets),
  `SqpCounters::terminal_cert` is `SqpCounters::terminal_certificate`, and
  `dep_grey_rereads` / `dep_grey_reread_dependent` are `dep_gray_*`. Trace: the `counters`
  sub-object `"terminal_cert": {"terminal_cert_reads": ...}` is `"terminal_certificate": {"reads": ...}`;
  `dump_counters` prints `terminal_certificate.<name>`. Values are unchanged.
- **Counters split into a stable core and a `diagnostics` block** (API + trace format). `SqpCounters`
  keeps 21 core fields (`major_iters`, `qp_minor_iters`, `factorizations`, `symbolic_analyses`,
  `steps_accepted`, `rejected_steps`, `soc_steps`, `restoration_entries`, `restoration_iters`,
  `elastic_activations`, `watchdog_restores`, `start_level_used`, `nonfinite_step_rollbacks`,
  `polish_ignored`, `payload_ignored`, `qn_updates`, `dense_factorizations`,
  `dense_solve_residual_refusals`, `scaled_convergence_refusals`, `qp_failures_routed`,
  `evals_full`); every other field, and the nested `ssn`, `ipqp`, `qpd`, `witness` and
  `terminal_certificate`, moves to `SqpCounters::diagnostics` (`SqpDiagnosticCounters`), which has
  no compatibility promise: `counters.soc_applied` is now `counters.diagnostics.soc_applied`.
  `QpCounters` keeps `minor_iters`, `factorizations`, `symbolic_analyses` and
  `dense_factorizations`, the rest moving to `QpCounters::diagnostics` (`QpDiagnosticCounters`);
  `IpmCounters`' 14 fields are its core, and `IpmCounters::diagnostics` holds only the experimental
  store. Each diagnostics block ends with `ExperimentalCounters experimental`. New field tables
  `HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS`, `HVEN_QP_COUNTERS_FIELDS`,
  `HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS`, `HVEN_IPM_DIAGNOSTIC_COUNTERS_FIELDS` (empty); the SQP core
  table's key order is the list above. Trace: the `counters` object is
  `{core..., "diagnostics": {direct..., "ssn": {...}, "ipqp": {...}, "qpd": {...}, "witness": {...},
  "terminal_certificate": {...}, "experimental": {...}}}` (IPM: `{core..., "diagnostics":
  {"experimental": {}}}`); `dump_counters` prints `diagnostics.<name>`, `diagnostics.ssn.<name>`,
  ... and `diagnostics.experimental.<name>` for written experimental counters only. Values are
  unchanged; `sizeof` grows by the 1040-byte store only (`SqpCounters` 2256 -> 3296, `QpCounters`
  1544 -> 2584, `IpmCounters` 144 -> 1184). `SqpSolveRecord`'s flat duplicates keep their names.
- **`IpmStepLengthRule::kEqualityMultipliersDual` and `kEqualityMultipliersMaximum` removed**
  (options dump `advanced.step_length_rule`; retired by the v0.2.0 audit of selectable strategies).
  No preset, example, test or bench cell selected either and no selection event ever justified
  them. Their two branches of the fraction-to-boundary step split are deleted; `kEqualityMultipliersPrimal`
  (the default) and `kAllMinimum` are unchanged and keep their integers (0, 1). Naming either is a
  compile error; the integers 2 and 3 are holes that `validate()` refuses naming the removed
  enumerator. Stable-tier enumerators carry no
  experimental tombstone: docs/migration-0.2.md's "Retired option values" table is the record.
- **`IpmSolvePhaseMode::kOptimizeWithoutObjective` removed** (options dump
  `advanced.solve_phase_mode`; retired by the v0.2.0 audit of selectable strategies: zero
  references). The engine's internal `AlgorithmMode::kOptNo`, which only it selected, is removed
  with its KKT-assembly arm and its three disjuncts (the feasibility-stall test, the line search's
  objective scale, the warm seed's phase choice). `kOptimize` and `kSolveEquations` (the default)
  are unchanged and keep their integers (0, 2); the integer 1 is a hole that `validate()` refuses
  naming `kOptimizeWithoutObjective`. Naming it is a compile error. Record: docs/migration-0.2.md's "Retired option values".
- **`SsnSigmaRule::kResidualAlways` removed** (options dump `advanced.ssn_sigma_rule`; v0.2.0
  audit: rejected at the M7 review that ratified the experimental options). Its attempt-0 sizing is deleted from
  the SSN engine: the residual rule now always waits for the ladder to arm, as `kResidualArmed`
  always did. `kLadder` (default) and `kResidualArmed` keep their integers; the integer 2 is a hole
  that `validate()` refuses naming `kResidualAlways`. The corpus runner refuses `--ssn-sigma-rule residual-always` naming the removal;
  the SSN probe's `lever-sigma` and `lever-cells` modes lose the always column. Naming the
  enumerator is a compile error. Record: docs/migration-0.2.md's "Retired option values".
- **`SsnHintRule::kWatchdog` removed, and with it the one-valued `SsnHintRule` selector and
  `SqpAdvancedOptions::ssn_hint_rule`** (options dump `advanced.ssn_hint_rule`; v0.2.0
  audit: rejected at the M7 review that ratified the experimental options). Removing kWatchdog left one value, and a one-valued selector
  is an option that does nothing (design principles section 8), so the selector goes too: the
  hinted first SSN step always takes the iteration-0 exemption, the old default, bit for bit.
  Removed with them (library-internal): the SSN engine's watchdog state and judgement,
  `SsnOptions::hint_rule` / `watchdog_q`, `kSsnWatchdogQ`, `SsnResult::watchdog_returns`. The
  options dump loses `advanced.ssn_hint_rule`. The corpus runner refuses `--ssn-hint-rule` with any
  value, naming the removal; the SSN probe loses `lever-watchdog` (exits 2 naming the removal) and
  the R2 columns of `lever-cells`. `SqpAdvancedOptions` and `SqpOptions` shrink by 8 bytes (macOS
  arm64: 424 -> 416, 760 -> 752; Linux x86-64: 432 -> 424, 768 -> 760). Record:
  docs/migration-0.2.md's "Retired option values".
- **`SqpRestorationCurvature::kRegularized` removed** (options dump `advanced.restoration_curvature`;
  retired by the v0.2.0 audit of selectable strategies: the whole-phase regularized curvature
  converges only linearly and was never a selection). The regularized model itself stays: it is
  what `kModelThenRegularized` (the default, unchanged) restarts the phase on at its first failed
  subproblem. Removed with it: the first sub-solve's regularized-wrapper construction and its forced
  exact-Hessian path; under `kLbfgsDamped`, `eval_hess_calls` is now always 0.
  `kModel` and `kModelThenRegularized` keep their integers (0, 2); the integer 1 is a hole that
  `validate()` refuses naming `kRegularized`. Naming the enumerator is a compile error. Record: docs/migration-0.2.md's "Retired option values".
- **Option enums are never renumbered** (v0.2.0 audit follow-up). `IpmSolvePhaseMode` and
  `SqpRestorationCurvature` carry explicit integers again (`kSolveEquations = 2`,
  `kModelThenRegularized = 2`, as before their removals); a removed enumerator's integer is a hole
  (`detail::EnumHoles`) that `validate()` refuses with a message naming the removed value, the
  release and the replacement. The tail removals are holes too: `IpmStepLengthRule` 2 and 3
  (`kEqualityMultipliersDual`, `kEqualityMultipliersMaximum`) and `SsnSigmaRule` 2
  (`kResidualAlways`) are refused by name, not as out of range, and reserved against reuse by a
  later enumerator. The options reference's enumerator lists skip holes.

#### The experimental interface

- **The experimental-options interface** (`hven::ExperimentalOptions`, `<hven/solver/experimental_options.h>`;
  keys in `<hven/experimental/options.h>`, which the umbrella does not include: including it is the
  opt-in). `IpmOptions::experimental` and `SqpOptions::experimental` (the last member of each) hold
  the explicitly set experimental keys; keys are typed tags (`set<Key>(v)`, `get<Key>()`) or names
  (`set("qp.x", "true")`, `set("qp.x", ExperimentalValue{true})`), validated by the library at
  every call: an unknown, removed or retyped key, a value of the wrong type and a value outside the
  key's range each throw `std::invalid_argument` naming the key, and `validate()` refuses a key of
  the other engine. `dump_options` prints one `experimental.<key> = <value>` line per set key after
  the stable lines (none by default, so every default dump is unchanged); `ipm_option_info()` /
  `sqp_option_info()` append one row per live key (`OptionTier::kExperimental`, new
  `OptionInfo::since`); `removed_experimental_options()` / `removed_experimental_counters()` list
  the tombstones; `experimental_key_state(name)` says live / removed / unknown without throwing.
  The registry is empty in this commit: the keys arrive with the moves of later steps. Every
  `QpEngine` construction states the engine's resolved experimental configuration (no default
  argument).
  `sizeof(IpmOptions)` 456 -> 480, `sizeof(SqpOptions)` 768 -> 792 (Linux x86-64).
- **The experimental counter store** (`hven::ExperimentalCounters`,
  `<hven/core/experimental_counters.h>`, in the umbrella; counter tags in
  `<hven/experimental/counters.h>`, the opt-in). A fixed store of 128 counters plus a 128-bit
  written bitmap (`sizeof(ExperimentalCounters) == 1040` on Linux x86-64, pinned); counters are
  named by permanent ids or names (`get<Counter>()`, `get("qp.x")`, `written<Counter>()`,
  `written()` lists the written ones), storage positions never leave the library, and an unknown or
  removed counter throws `std::invalid_argument` naming it. `removed_experimental_counters()` now
  lists the counter tombstones. The registry is empty: the store is nested into the counters
  objects by the core / diagnostics split, and counters arrive with the moves of later steps.
- **Experimental counters are activated by the engines.** Each solve marks the experimental
  counters its configuration owns as written: the QP walk at every run and face refinement, the SQP
  driver at every solve (restoration's sub-solve included), the IPM at every call. QP stores fold
  into the SQP store with the other QP diagnostics, and restoration's into the caller's. The
  registry is still empty, so no solve writes an experimental counter and every output is unchanged.
- **Three SQP levers move behind the experimental interface** (API; the default path is
  unchanged). `SqpAdvancedOptions::restoration_slack_reset`,
  `SqpAdvancedOptions::restoration_proximity` and `SqpOptions::row_scaling_power_of_two` are now
  the experimental keys `sqp.restoration_slack_reset` (bool, default false),
  `sqp.restoration_proximity` (double, default 0, finite and >= 0) and
  `sqp.row_scaling_power_of_two` (bool, default false): the fields' defaults, so no default
  changes. Set them through `SqpOptions::experimental`
  (`o.experimental.set("sqp.restoration_proximity", "0.25")` or the typed tags in
  `<hven/experimental/options.h>`). A negative, NaN or infinite proximity weight is now refused at
  `set` with the registry's message (`experimental option 'sqp.restoration_proximity' (-1) must be
  finite, >= 0`) instead of at `validate()`; `validate()` still refuses a positive weight with
  `hessian_mode == kLbfgsDamped`, now naming the key. The options dump loses
  `row_scaling_power_of_two`, `advanced.restoration_proximity` and
  `advanced.restoration_slack_reset` and prints `experimental.sqp.<name> = <value>` when set.
  `sizeof(SqpOptions)` 784 -> 768 and `sizeof(SqpAdvancedOptions)` 448 -> 432 on Linux x86-64.
- **The five QPD degeneracy arms are removed** (OPT-IN REMOVAL; the default path is unchanged).
  `QpOptions::degeneracy_repair_key`, `degeneracy_drop_band`, `degeneracy_ratio_band`,
  `degeneracy_exchange_band` and `degeneracy_perturbation` (options dump `qp.degeneracy_*`) are gone
  with the code paths only they reached (R1a's two-pass ratio test, closing flag and lifetime budget,
  R1b's angle band, R1c's exchange band, R1d's fixed repair key, and the option's own arming of the
  QPD-P perturbation). They had not been evaluated as defaults; a caller that set one now gets the
  default walk, which already handles degenerate cycling with the cycle-proof memory; naming a field
  is a compile error. Eleven counters that only the arms wrote are removed: `repair_order_snaps`,
  `drop_band_repicks`, `ratio_band_ties`, `ratio_band_repicks`, `band_closing_repicks`,
  `band_pin_shift_admits`, `band_flag_extra_passes`, `band_closing_passes`,
  `band_budget_exhausted`, `exchange_band_repicks`, `exchange_leaver_residual_drops` (QP diagnostics
  fields and their SQP totals). `QpdCounters`, `SqpCounters::diagnostics.qpd`,
  `HVEN_QPD_COUNTERS_FIELDS` and `detail::accumulate_qpd_counters` are removed: the six survivors
  are plain `SqpCounters::diagnostics` fields with the same names (trace
  `counters.diagnostics.<name>`, `dump_counters` `diagnostics.<name>`, formerly under `qpd`):
  `perturb_activations`, `perturb_resets`, `perturb_resumes` (the QPD-P perturbation, which the
  cycle-proof memory's first cycle event arms on the default path, so these are not zero by
  construction; their documentation now says so) and `cycle_events`, `cycle_stops`,
  `point_memory_holds`, summed over every QP solve (`detail::accumulate_cycle_proof_counters`). A
  version-1 QP dump whose `result` line carries `rk=1`, `db=1`, `rb=1`, `eb=1` or `pt=1` now
  refuses to load, naming the removal (`qp_dump.h`, `qpio.py`); the writer no longer writes those
  tokens. The replay tools lose their `rk`/`db`/`rb`/`eb`/`pt` arms. See docs/migration-0.2.md.

  **Correction (a declared behaviour change, found after the round).** "The default path is
  unchanged" above is not exact. The removal (commit 2fdf16d9d, step 9b of the round) did not
  change source arithmetic, but it changed generated code. In the active-set (walk) engine's
  near-tie test `rho = max(0, slack - alpha_min * rate)`, the product `alpha_min * rate` now has a
  single use, and under the library's fast-math build it is contracted into a fused multiply-add.
  Where the tie band is narrower than one unit in the last place of the slack, the fused and
  unfused results can fall on opposite sides of the band, which changes whether the degeneracy
  perturbation activates. Observed effect: 2 of 284 training-set cell-runs (CUTEst STEENBRD and
  STEENBRE, default SQP configuration) take a different but equally valid path to the same local
  minimum; every other measured cell is identical. `docs/known-limitations.md` lists the near-tie
  band's missing floating-point resolution floor.

- **Exact face steps and the strict row certificate move behind the experimental interface**
  (API; the default path is unchanged). `QpOptions::converged_refinement` and
  `QpOptions::strict_row_certificate` are now the experimental keys `qp.converged_refinement` and
  `qp.strict_row_certificate` (both default false, as the fields were; their defaults are announced
  to flip in 0.2.1). Set them through `SqpOptions::experimental` (or `QpExperimental` for a
  `QpEngine`). The six counters only `qp.converged_refinement` writes are now experimental counters
  owned by it, emitted under `counters.diagnostics.experimental` only when it is set:
  `dead_end_farkas_certificates`, `dead_end_uncertified_violations`, `probe_unverified_restores`,
  `ascent_saddle_rides`, `ascent_refusals`, `row_accuracy_polish_opens` become
  `qp.<same name>` (same meanings; the SQP result now also carries their totals through the
  experimental fold). `converged_refinement_arms`, `farkas_rounding_refusals` and
  `optimal_row_gray_exits` stay diagnostics fields. `certificate_gate_refusals` (QP and SQP; never
  written since the certificate's data half was reverted) is removed, with its SQP folds and the
  bench QPC side file's third column. The options dump loses `qp.converged_refinement` /
  `qp.strict_row_certificate` and prints `experimental.qp.<name> = true` when set; a version-1 QP
  dump's `cr=1` / `src=1` tokens are now written from, and read into, the two keys.
- **The stationarity-witness reading moves behind the experimental interface** (API; the default
  path is unchanged). `QpOptions::stationarity_witness_reading` is now the experimental key
  `qp.stationarity_witness_reading` (default false; `SqpOptions::experimental`, or
  `QpExperimental` for a `QpEngine`), and the 26 `StationarityWitnessCounters` fields are the
  experimental counters `qp.witness_<name>` (same words, same values), owned by that key: written,
  and emitted under `counters.diagnostics.experimental`, only when it is on.
  `StationarityWitnessCounters`, `QpCounters::diagnostics.witness`,
  `SqpCounters::diagnostics.witness`, `HVEN_WITNESS_COUNTERS_FIELDS` and
  `detail::accumulate_witness_counters` are removed (the experimental store's fold carries the
  counters). The trace's `counters.diagnostics.witness` object and `dump_counters`'
  `diagnostics.witness.*` lines are gone; the options dump loses `qp.stationarity_witness_reading`
  and prints `experimental.qp.stationarity_witness_reading = true` when it is set. The SSN and
  IPQP tiers' answers now carry activated experimental stores like every other QP solve.

#### The QP dump

- **QP dump readers by version** (tests and tools only; the library's writer still writes
  `D4QP 1`). `tests/qp/support/qp_dump.h` and `tests/qp/oracle_harness/qpio.py` select a parser by
  the header line: version 1, whose grammar is frozen (inventoried from the 88 checked-in fixtures
  and the version-1 writer) and now refused outside it instead of skipped, and version 2
  (`D4QP 2`), which records every live QP-layer experimental key by name on an `experimental` line
  and drops the switch tokens from `result`. A key a dump does not record takes its registry
  `absent` value. `docs/qp-dump-format.md` documents both. `qpio.load_dump` raises `DumpError` on
  a malformed dump; its grammar half, `parse_dump`, needs neither numpy nor scipy.
- **The QP dump writer writes version 2** (`D4QP 2`; FORMAT). Every dump the library writes
  (`SqpAdvancedOptions::qp_dump_directory`) now records the solve's complete QP-layer experimental
  configuration on an `experimental` line after `result` (every live key by registry name, sorted,
  default values included), and the `result` line no longer carries the `cr=1` / `src=1` switch
  tokens. `qpio.write_dump` and `mm_convert.py` write `D4QP 2` external dumps (no `experimental`
  line). Version 1 is no longer written; the readers keep reading it (the checked-in fixtures stay
  version 1), and a version-1 dump replays with every key at its registry `absent` value. Tests: a
  writer-to-reader round trip over a 15-fixture sample under the default, each key alone and all
  keys (`QpDump.TheWritersVersionTwoDumpRoundTripsAndReplaysLikeTheVersionOneRoute`), and the
  Python reader's self-test reads the real writer's dumps (through the oracle replay tool's new
  optional `DUMPDIR` argument). `docs/qp-dump-format.md` says which version is written.

#### Fixes

- **QP walk: an infeasibility certificate is re-read in exact arithmetic before `kInfeasible`**
  (bug fix, not option-gated). The Farkas verifier's rounded test bounds its error RELATIVELY; a
  product `a_ij y_j` that underflows loses an absolute amount a huge finite bound then magnifies, so
  a non-certificate could pass and a feasible QP end `kInfeasible`. Reachable only with
  `qp.infinite_bound = +inf` (or bounds near it) and finite bounds near 1e308, not at the default
  1e20. A y the rounded test accepts is now re-read exactly (new internal integer fixed-point
  `detail::ExactAccumulator`; no floating-point operation, so FP mode cannot change it): the
  certificate value `min_box (A'y)'x - y'b` must itself exceed the same margin. It can only remove
  acceptances. Solver behaviour is otherwise unchanged (88-fixture replay 0 differences).

#### Release tooling, reference pages and tests

- **Patch-compatibility tooling** (release tooling and tests; the library is unchanged). A patch
  release must be source compatible and keep an object compiled against the earlier release's
  headers working when linked with the new `libhven.a`. `scripts/check_patch_surface.sh BASE HEAD`
  fails a range that changes a stable header's tokens (comments may change; its comment stripper is
  `scripts/strip_cxx_comments.py`), a stable options-dump fixture, a `sizeof` pin or a released ABI
  manifest. `scripts/abi_manifest.sh BUILD_DIR` writes the ABI manifest of a Release build (the
  pinned compiler and consumer flags, the stable types' sizes and alignments, every option's
  offset, the stable exported symbols). `scripts/check_patch_compat.sh BASE BUILD_DIR` builds and
  installs the base, compiles the base's frozen `tests/compat/consumer.cpp` against its headers,
  links it to the candidate archive and runs it, then diffs the two manifests. In-tree:
  `PatchSurface.SyntheticRanges`, `PatchSurface.CommentLexer`, `PatchCompat.*` and the
  old-object simulation (`OldConsumer.*`, `NewConsumer.*`, `MixedLink.*`).
- **The options reference is the contract for every option.** Each option's table row now carries
  the member's complete header comment, verbatim, after the row's old one-line summary (kept as the
  lead paragraph where the comment did not already contain it); `docs/options-reference.md` prints
  that full text (paragraphs separated by `<br><br>` in the table cell) and `OptionInfo::doc` holds
  it, lines separated by `\n`. The member comments in the option struct headers are now generated
  from the rows: `hven_options_reference --header-docs <file>` writes them as JSON,
  `scripts/sync_header_docs.py --write` rewrites the headers (`cmake --build <dir> --target
  header-docs`), and the new test `HeaderDocs.InSync` fails on any difference, so an option's doc is
  edited in its row only. Each `experimental` member's doc is printed in its engine's experimental
  section. Behaviour, defaults and the options dump are unchanged; the text is rewritten to
  standalone form in a later step.
- **The counters reference is the contract for every counter.** Every counter table in
  `<hven/core/solver_counters.h>` gains a third column, the counter's doc text: the member's
  complete header comment, verbatim, with every `//` group comment that covered it copied in whole
  (so `X(f, absent)` becomes `X(f, absent, doc)` for a macro passed to a counter table). The new
  generated page `docs/counters-reference.md` (`cmake --build <dir> --target counters-reference`,
  checked by `CountersReference.CheckedInFileIsCurrent`) prints one entry per counter, in table
  order by tier: its key (the same path in C++, `dump_counters` and the trace), tier, release,
  where it appears, type, presence, the folding sentence for the groups the SQP sums from QP
  solves by table (`qpd`, `witness`, `terminal_certificate`), and the doc. The counter structs'
  member comments are generated from the rows like the options' (`hven_counters_reference
  --header-docs`, `scripts/sync_header_docs.py` now takes several JSON files, `HeaderDocs.InSync`
  covers both). Comments that named a moved counter by its old struct path now say
  `SqpCounters::diagnostics.<name>` / `QpCounters::diagnostics.<name>`. `docs/counters.md` keeps
  the concepts; its per-component status log and its note on the shipped IPM default moved
  verbatim to `docs/notes/2026-12-counters-history.md`. Values, the trace and the dump are
  unchanged; the text is rewritten to standalone form in a later step.
- **The bordered EQP path's rate rule is tested**: a new test runs
  `refine_bordered_solve_iterated` under the converged refinement with and without the rate rule
  (`qp.converged_refinement` passes it) and requires the rule to stop earlier on a slowly
  contracting face (the M8 9c review found no test reaching it on that path).

### The interface break (groups B1-B8)

One declared break window (groups B1-B8). The migration guide is `docs/migration-0.2.md`; the
rewritten `examples/` programs are the reference for the new surface, and the full B1-B8 rename
table is `docs/notes/2026-11-m8-ap2-b8-naming.md`.

- **B1 — header hygiene.** Before: `IpmSolver`/`SqpSolver` declared their internals in public
  headers, which included `detail/`, `fmt` and test-fixture names. After: both engines sit behind
  a private implementation, are movable, and no public header includes `detail/`.
- **B2 — one problem.** Before: two public callback contracts (`NlpTripletModel`, `NlpModel`) and a
  public program struct, one per engine. After: one callback contract, `hven::Nlp`, and one
  problem type, `hven::Problem`, that both engines solve; bounds are re-read at every solve.
- **B3 — options and limits.** Before: tolerances, iteration caps and verbosity spelled per engine.
  After: `CommonOptions` (`optimality_tol`, `feasibility_tol`, `max_iterations`,
  `max_factorizations`, `time_limit_seconds`, `verbosity`, `infinite_bound`) on both engines, the
  `kWorkLimit` and `kTimeLimit` statuses, `IpmOptions::linear`/`termination`/`advanced`,
  `SqpOptions::advanced`, and `SqpSolver(SqpOptions = {})`.
- **B4 — results, warm start, callbacks, trace.** Before: per-engine result shapes, three ways to
  get an SQP warm start, a trace sink with pure virtuals. After: `convergence` sub-structs,
  `message` and `work` on every result, one `result.warm_start` value (`WarmStart`), an opaque
  `SqpWarmStart`, `to_sqp_warm_start()`, `CallbackScope`, and a `TraceSink` whose events all have
  no-op defaults.
- **B5 — evaluation failure.** Before: the IPM absorbed any exception at a trial point; the SQP
  propagated all of them. After: `hven::Error`, `EvaluationError`, `BackendError`; an
  `EvaluationError` or a non-finite value at a trial point is a rejected trial on both engines,
  any other exception propagates, and `last_result()` keeps the interrupted solve's result.
- **B6 — pieces.** Before: building a problem from pieces needed `detail/` includes and adapter
  specializations. After: the local-block layer and the `AssemblyDeclaration` builder; the raw
  piece protocol is public and specified (`docs/assembly-protocol.md`).
- **B7 — absent bounds.** Before: the IPM treated every finite bound as real while the SQP's QP
  tier treated `|b| >= 1e20` as absent. After: `CommonOptions::infinite_bound` (default 1e20)
  decides absence once, at the `Problem` boundary, for both engines.
- **B8 — names.** Before: `hven::solvers`, acronym-cased types (`NLPRowClassification`,
  `ParsedIOFlags`), bare enumerators (`ThreadingFlags::MainThread`), aggregate members with
  trailing underscores (`VariableBound::index_`), abbreviated option names (`QpOptions::feas_tol`,
  `SqpOptions::tr_init`). After: one namespace `hven` (internals in `hven::detail`), the umbrella
  `<hven/hven.h>`, words for acronyms, `kPascalCase` enumerators, bare public data members, option
  names on one rule, and the raw-protocol headers named for what they declare.
- **B8 follow-up — the names freeze.** Before: bare interior-point option enums beside `Sqp`-prefixed
  ones (`AcceptanceMode`, `KktOrdering`), `kMaxIter` and `kIterationCap` for one fact, abbreviated
  `advanced` tiers (`rho_init`, `enable_soc`, `qn_*`) and result records (`IpmTiming::pre`,
  `SqpScalingReport::col_spread`), internals declared in `hven`, and a public struct whose layout
  depended on `USE_ACCELERATE_SPARSE`. After: every option enum carries its component's prefix
  (`IpmAcceptanceMode`, `IpmOrdering`, `SqpElasticRungEngine`), one `kIterationLimit`, the `advanced`
  tiers and result records in words (`primal_regularization_initial`, `second_order_correction`,
  `kkt_seconds`, `column_spread`), the IPM's linear options in the factor layer's vocabulary,
  `linear::Decomposition` (was `FactorKind`, without the refused `kLlt`/`kLu`), every internal in
  `hven::detail`, `warmstart/warm_start.h` and `drivers/json_lines_trace_sink.h`, and
  `IpmLinearOptions::accelerate_zero_tol` on every platform. Trace keys and strings are unchanged.

### The interface groups after the break

Migration lines for these groups: `docs/migration-0.2.md`.

- **G1 — the stop token and one stop reason.** Before: a solve could be stopped only from
  its iteration callback; the engines reported why they stopped through two enums
  (`IpmStopReason`, `SqpStopReason`) read off the solver (`last_stop_reason()`), and the SQP
  honoured a callback stop one step late. After: `StopSource`/`StopToken`
  (`core/stop.h`) and `SolveBudget::stop` stop a solve from any thread at its next
  iteration boundary; one `StopReason` on the result (`SolveResult::stop_reason`,
  `IpmPhaseReport::stop_reason`) with `kCallbackStop` and `kStopRequested`, `kNone`
  whenever the status names the cause; the SQP honours a callback stop at the row it was
  returned on. The trace's `stop_reason` strings follow (declared). A token stop prints its
  own console lines ("Solve stopped by a stop request (SolveBudget::stop) ...") from two new
  `ipm.message` kinds, `stop_requested_at_iteration` and `stop_requested_skipping_phases`.

### Solver work during M8

#### Repository and tests

- **Repository: the measurement evidence left the tree** (`docs/notes/data/`: 176 directories,
  299,917 files, 11.49 GB). Each directory is archived and recorded in `docs/evidence/MANIFEST.tsv`
  (git tree id, counts, archive sha256, public/private class); `docs/evidence/README.md` says how
  a row is verified. Citations of `docs/notes/data/<dir>/...` name manifest rows. New evidence goes
  to the archive, never into the tree. No build, test or installed file changes.
- **Tests: the two A4 gate CSVs `IpqpAcceptanceA4` reads are test fixtures now** (`tests/qp/fixtures/a4-gate/`, moved byte for byte from `docs/notes/data/2026-08-m6-w1-acceptance/`; sha256 unchanged). No test changes.

#### The QP walk and the SQP engine

- **QP walk: the exact-step path's one-step fallback walk is removed (EXPERIMENTAL
  `QpOptions::converged_refinement` only; the default path is unchanged).** Under that option a
  failed walk was redone once by a second complete walk with the option off and that walk's verdict
  adopted. It ran outside the per-solve minor cap (`max_iterations = 5` returned 10 minors), the
  ledger record and QP dump described the first walk while the second walk's answer was returned,
  most counters of the walk not kept were dropped, and it re-walked stagnation stops the SQP
  declines to retry (findings of an external review of the default flip). It was adopted only on QPs the default
  walk already solves (QP oracle harness, with the option on: 16 / 5 / 2 of 221 / 212 / 36 triggers). Every
  public solve is now one walk under one cap, with one ledger record and one dump. Harness with the option on
  (A default / A sqp-qn / MM): correct optima 2204 -> 2189, 2598 -> 2594, 74 -> 72 (exactly the
  adopted QPs; base arm 2081 / 2525 / 66), correct infeasibility verdicts 547 -> 546, 742 -> 741,
  no false answer; minors -19.6 % / -15.8 % / -27.6 %. The base arm is identical QP for QP.
  **Removed public fields:** `QpCounters::one_step_fallbacks`, `QpCounters::one_step_fallback_verdicts`
  (no `SqpCounters` field or trace key carried them; the oracle and trace replay tools no longer
  print them). **Removed tests** (their subject was the fallback):
  `QpCycleProof.TheOneStepFallbackSumsEveryQpdCounter`,
  `QpWalkDegen.TheOneStepFallbackSumsEveryTerminalCertificateCounter`; two converted to the one
  walk's own honest answer (CRESC100 SOC, BRITGAS major 4); two added (a capped option-on solve
  honours `max_iterations`; the ledger record and dump are the public answer).
  `docs/notes/2026-12-qp-fallback-removal.md`.
- **QP walk: the strict row certificate's gray exit returns `kInexact` (EXPERIMENTAL
  `QpOptions::strict_row_certificate` only).** A row contract still past 1x once the gray returns
  are spent returned `kNumericalError` before the terminal certificate was read. The certificate is
  now read and the answer leaves `kInexact` with reason `row_gray` (or the reading's own first
  reason), so the SQP's inexact-acceptance rule decides, as for every other gray reason.
  `optimal_row_gray_exits` counts these exits as before. Declared re-pin: LEWISPOL major 0 rung 3
  under the strict option alone, `kNumericalError` -> `kInexact` (`row_gray`). Harness on arm: 3 / 8
  QPs move `kNumericalError` -> `kInexact`, all honest failures before and after.
- **QP walk: the cycle-proof memory (default path).** The walk could go round a genuine cycle of
  working sets: on a linearly dependent working set its moving steps may ascend, and the zero-motion
  point memory, cleared by any motion, never fired (ACOPP118 default: seven subproblems to the
  4,710-minor cap; NET3's restoration QP a period-4 loop to 13,325). The walk now keeps a history
  of the level (row level, then objective) each working set was left at; a working set re-entered
  after motion at a level that does not progress is a cycle event (`QpCounters::cycle_events`). The
  first arms the QPD-P perturbation and a least-index drop; two with no progress of the best level
  between them end the walk `kIterationLimit` at its best point (`cycle_stops`), the minor cap's
  status reached early -- it certifies nothing. A moving step that does not progress keeps the
  point memory's release count, so the zero-motion cap bounds such runs (`point_memory_holds`).
  ACOPP118's seven QPs stop at 160-578 minors (32,970 -> 2,004), NET3's at 1,506; STEENBRB is
  unchanged. QP oracle harness, base arm, against m8: correct optima 2090 -> 2093 (A default),
  2531 -> 2532 (A sqp-qn), MM 68 -> 67 (STADAT1 lost, as is ACOPR118 m1 on A default: near-cycles
  the m8 walk left late are now ended); no new false optimum or false infeasibility; total minors
  -41% / -61% / -14%. NLP TRAIN 547: solved 482 -> 480. Gained ACOPR57 and YORKNET (sqp-qn); lost
  NET3 (default, sqp-ipm, sqp-ssn: a non-finite model Hessian at the optimum's point after another
  SQP path) and SAWPATH (sqp-qn: a different restoration path, then the restoration entry cap);
  both losses confirmed alone. ACOPP118 default: 14 -> 10 majors, QP minors 33,922 -> 2,108, serial
  wall 28.6 s -> 7.0 s. The dependency detector's removal pass now records a trace action (`kDependencyRemoval`). The
  design's "exemptions persist" was measured to lose correct optima and is not what runs
  (`docs/notes/2026-12-qp-phase2-degeneracy.md` section 8). Those NLP losses are closed by the
  two SQP entries that follow.
- **SQP: an exhausted elastic ladder whose next exit would end the solve takes the retry rungs
  first, in the main driver too.** The restoration phase's rule (a rung left at the iterate before the always-refused
  nested restoration request) applied only inside the restoration phase. The main driver now
  applies it wherever the exit after an exhausted ladder is terminal: the no-restoration-at-a-feasible-
  point rule (G2), a restoration request the entry rule would refuse, or restoration not allowed. A
  request restoration would service keeps its place. (Prior art: at a QP failure at a feasible
  point, shrink, then a terminal exit.) Counted in `qp_retry_rung_*`. NET3 (default, sqp-ipm,
  sqp-ssn) ended at the G2 exit with every rung unused, and SAWPATH sqp-qn at the entry rule; all
  four now solve, at m8's optima.
  - Declared re-pins: HS15's warm continuation chain takes two more majors before the same
    failure at the same stop (21 / 28 -> 23 / 30; corpus minors +12, Release and Debug).
  - Against m8 adc90f02a, TRAIN 547 solved goes 487 -> 489: sqp-qn ACOPR57 and YORKNET gained,
    no loss.
  - QP oracle harness on all three corpora and both arms: no false optimum or false infeasibility
    on either build; correct optima +1 net; minors -13% to -61%.
  - Four STEENBRD/STEENBRE cells reach lower local optima.
- **QP walk: the cycle-proof memory, review fix round.** The working-set history now compares
  one function of (point, working set): a set's leave and re-entry levels are both read under that
  set, with multiplier-free row tolerances at the feasibility floor, and a QPD-P activation clears it
  (a new data epoch). Off the rows any fall of the row level is progress (the halving rule called
  ACOPR118 m1's slow feasibility phase a cycle: a false stop at 407 minors; now optimal in 3008, as
  on m8). A kIterationLimit exit whose QPD-P pins were re-seated re-prices their bound multipliers at
  the exported point; the one-step fallback reports both walks' QPD counters; the main driver's
  rung-first exit after an exhausted ladder is counted (`qp_maxiter_exits` / `qp_numerical_exits`)
  and traced (`subproblem_failure`). Against m8 adc90f02a: TRAIN 547 solved 487 -> 489, no cell lost;
  QP harness, no false optimum or false infeasibility on any corpus or arm, minors -11% to -60%.
  Cycle tests assert invariants off the reference build (`docs/notes/2026-12-qp-phase2-degeneracy.md`
  section 9.5).
- **SQP: a first-order test at a non-finite Hessian.** Where only the Lagrangian Hessian is
  non-finite at an iterate, least-squares prices are estimated without second derivatives and
  measured by the convergence test, which alone certifies (`SqpCounters::hessian_free_kkt_tests`,
  `hessian_free_certifications`, appended last). The walk's cycle-proof counters are folded into
  `SqpCounters::qpd`. A cycle stop that swaps in a best iterate carrying cleared QPD-P shifts
  re-seats them on the exact bounds. A cycle stop stays `kIterationLimit` with its terminal
  certificate unread, so it is never a `kInexact` answer
  (`docs/notes/2026-12-qp-phase2-degeneracy.md` section 9).
- **SQP: an elastic step that cannot pass the funnel requests restoration at once, when it is the
  linearized-violation minimizer.** Before: an elastic-tier step refused by the funnel's h-type
  sufficient decrease shrank the radius, although the least linearized violation attainable inside
  the radius cannot fall as the radius shrinks, so the shrink loop ran to the radius floor before
  restoration (HS99EXP: 41 majors). After (`SqpAdvancedOptions::elastic_funnel_restoration`, default
  on): restoration is requested immediately when (a) the iterate is infeasible
  (`h_old > feasibility_tol`), (b) the elastic ladder is exhausted -- it ended at `kElasticRhoMax`
  with the last penalty increase leaving the violation bound flat, |gain| <= 0.1% of
  max(1, bound) in either direction (`ElasticLadderReport::weight_exhausted`; the test is
  symmetric because the two bounds agree to rounding at the cap and the sign of rounding differs
  between a Debug and a Release build; a real worsening, a real gain and the stall early-exit do
  not count), so the step is read as the minimizer rather than a finite-penalty trade-off (evidence,
  not proof), (c) the step's own linearized violation exceeds `kFunnelBeta` times the funnel
  width, and (d) the restoration entry rule would admit the request right now
  (`restoration_entry_admissible`, the one predicate `enter_restoration` also uses), so the
  trigger never produces a refusal the old shrink route would not. New, default off: `SqpAdvancedOptions::restoration_slack_reset` (a
  restoration trial refused by the phase funnel's ceiling is judged again with its slacks at their
  closed form and taken only if the PARENT problem's l1 violation falls below its value at the
  current phase iterate; `RestorationModel::reset_slacks`), pending a decision on its default. TRAIN 547: solved 484
  -> 487 (HS99EXP in three configurations), none lost, 528 cells bit-identical, HS74/HS75/NET1/BT7
  and BURKEHAN's certificate in fewer majors, HS91 sqp-qn 141 -> 209 majors (optimal); five-start
  ensemble: default +1 per start, sqp-qn +0, no loss. With the option off, the 19 movers equal m8. See
  `docs/notes/2026-12-restoration-speed.md`.
- **QP walk: the terminal certificate ENFORCED, with a `kInexact` outcome and one SQP acceptance rule**
  (qp-terminal-cert stage B, `docs/notes/2026-12-qp-terminal-certificate.md` section 9, and the contract
  of `docs/notes/2026-12-qp-certificate-driver-contract.md`). Every `kOptimal` of the walk and of
  `refine_on_face` passes the terminal certificate; a failure takes bounded repairs (an unregularized face
  re-solve, at most 2 per solve; a return to the walk for a gray row, or a release of the member a sign or
  complementarity failure names, at most 2; one fresh inertia read for an unverified second order). What
  survives the repairs ends **`QpStatus::kInexact`** (new) when the walk stopped at its own answer -- a gray
  row, a sign, stationarity, complementarity, an unverified second order: multipliers kept, the reason and
  readings on `QpSolution::certificate` -- and `kNumericalError` for a structural row, a bound or the
  row-accuracy cap. `kOptimal` is never returned on a point that fails the certificate; `refine_on_face`
  returns the same outcome (`QpStatus`) instead of `bool`. The SQP driver decides every `kInexact` answer
  (main QP, retry, IPQP fallback walk, SOC, elastic rung, face refinement; restoration alike) with one
  rule (`detail::qp_inexact_verdict`): accepted as an ordinary step iff every first-order reading is within
  max(its certificate tolerance, 0.1 x the SQP's own tolerance), never on a wrong sign, and with x'Hx >= 0
  when the second order is unverified; otherwise the failed-subproblem route of before. New counters:
  `QpCounters::terminal_cert_inexact`, the nested `SqpCounters::terminal_cert` (every certificate reading,
  `refine_on_face`'s included, which no SQP counter carried before), and the eleven `qp_inexact_*`.
  **Declared re-pins** (design note section 3.4): eight QP pins that held a valid but uncertifiable point
  as `kOptimal` now read `kInexact`; two pins that held WRONG answers are corrected --
  `QpWalkDegen.TheStrictRowCertificateRefusesLewispolsFalseOptimum` (a 58x gray row pinned `kOptimal`, now
  `kInexact`) and `B1Gate.TheWatchdogRestoreCarriesTheComplementarityGateWithTheMultipliers` (its
  `kIterationLimit` was the consequence of a QP false optimum; the solve now converges to the unique KKT
  point); six values a repair made correct are re-derived; the Debug dense-arm premise of
  `SqpSolverAdaptiveMu` is "no decade drop" on both builds.
  **Further declared re-premises** (the face answers and rung steps the rule now refuses, traced in
  the design note section 7): `F7ColdScaleSmoke.TheR6SignSweep*` assert that the wrong-signed face
  prices are produced and refused (no adopted face carries one) instead of swept;
  `CorpusTask6bPhaseB.TheShippedKSsnConfigurationIsUnmovedByTheFourLevers` re-derives
  f7_n1000_path_neutral's compared row in the test (the frozen artifact is untouched);
  `SqpSolverRestorationSeed.TheSeedsEvaluationIsCountedExactlyOnce*` run at feasibility_tol 1e-5,
  where the elastic rung's answer is acceptable and the take (and its counts) return; the two
  seed-offer pins run where every mode takes the seed on the sparse arm (Schur-border algebra; the
  dense twin, with the independent working set, reads walk 1 / ssn 0 / ipm 1), so a mode-gated offer
  fails them (mutation checked). **Review round** (design note section 7.1): a wrong-signed
  multiplier is never accepted -- the acceptance rule refuses whenever the certificate's sign
  conjunct failed, whichever condition is named first (`TerminalCertificate::failed` records every
  failing condition), and whenever the answer's own multipliers read past the SQP's
  `optimality_tol` in the NLP's absolute stationarity units (`TerminalCertificate::dual_sign`,
  max_j |lambda_j^-| max(1, ||a_j||inf) and the wrong-signed bound prices), so no global data scale
  can dilute a sign. On a row- or column-scaled solve both readings are taken in the caller's units
  (`detail::caller_dual_sign`), so a price cancelling a shrunk column cannot pass in engine units. **New NLP termination conjunct, always on:** convergence (and the acceptable
  tier) require `SqpKkt::dual_sign`, the same reading on the NLP's rows, <= the tolerance -- a
  wrong-signed inequality price that cancels the gradient at an active row is no longer certified
  (before: a warm start at such a point returned `kOptimal` in zero majors). The one-step
  fallback sums every `terminal_cert_*` counter of both walks; `kInexact` appears in both trace status
  tables; the STEENBRB qp5/qp6 and coupled-scaled pins assert the backend invariant (Accelerate
  certifies `kOptimal`, MKL reads second-order `kInexact`). The QP <= SQP/10 tolerance invariant holds
  at the defaults; deriving the QP tolerances from the SQP's is queued as separate work. Evidence:
  TRAIN 547 vs m8 c28a08271 487 -> 489 solved, 0 lost (+ALLINITC ssn, +WATER ssn), iterations
  +0.26 %, identical to the pre-review head, and the dual-sign conjunct moves no cell (measured as its
  own leg); QP harness: zero false optima and zero false infeasible on all three corpora and both
  arms (review-round re-run in the design note).
- **QP walk: a false `kInfeasible` on QPs with unbounded variables is fixed** (bug fix, not
  option-gated). The Farkas verifier (`farkas_certifies`, shared by the add-site, dead-end and
  terminal certificate sites) skipped any column whose aggregated coefficient `w_j = (A'y)_j` fell
  inside its rounding bound and whose needed box side was unbounded, treating it as zero. A feasible
  QP could then be declared infeasible: with `w_j` exactly `2^-53` on a free column the minimum of
  `w'x` over the box is `-inf`, not `0`. Now an unbounded needed side is never excused by a rounding
  bound; instead every column with an unbounded side (selected structurally, not by the rounded
  magnitude, which can underflow) has `w_j` evaluated exactly (error-free products and a
  nonoverlapping expansion, an exactness refusal there rejects; new internal `detail::ExactSum`, a strict-FP translation unit), so an exact
  cancellation still certifies and a nonzero exact coefficient on an unbounded needed side refuses.
  Consequence: a certificate whose `A'y` is only zero to rounding on a free column is no longer a
  proof, and the verdict is `kNumericalError`; on a few hand-built infeasible QPs with free columns
  whether the refined null direction lands on the exact cancellation differs between Release and
  Debug builds. See `docs/notes/2026-12-farkas-unbounded.md`.
- **QP walk: the terminal optimality certificate, as a READING** (stage A of
  `docs/notes/2026-12-qp-terminal-certificate.md`; review finding B1). One pure function,
  `detail::terminal_certificate` (`detail/qp/walk/terminal_certificate.h`), reads every would-be
  `kOptimal` exit of the walk and of `refine_on_face` against the full KKT conditions of the
  effective QP: every row and bound with no regularization allowance (10 `feasibility_tol`), the
  caller's row-accuracy cap over all rows when one is passed, dual signs and stationarity on every
  column over the data scale after the bound multipliers are re-priced at the exported x (10
  `optimality_tol`), the complementarity gap (100 `feasibility_tol` of `max(1, |f|)`), and a trusted
  inertia verdict for a nonconvex H. The verdict, the first failed condition
  (`detail::QpCertificateRefusal`) and the residuals are recorded on `QpSolution::certificate`, in
  eleven new `QpCounters` fields (`terminal_cert_*`, `docs/counters.md`) and, for a failed reading
  only, as a `tcr=<reason>` token on the QP dump's result line (`docs/qp-dump-format.md`; absent
  otherwise, so every other dump is byte-identical). **Nothing acts on it**: no status, iterate or
  multiplier changes (harness and TRAIN identity in the note, section 8). Enforcement is stage B.
- **QP walk: the retained-analysis list adapts from 8 up to 32 entries** (`detail::kRetainedAnalysesFloor`
  = 8, `detail::kRetainedAnalyses` = 32, `KktFactor::retained_capacity` / `evicted`). On the
  bound-elimination path a KKT matrix's sparsity pattern is set by the walk's FREE SET, so one
  bound pin entering or leaving moves it and the walk pays a backend symbolic analysis unless the
  pattern is still in the per-factor LRU of analyzed sessions. A walk crawling a degenerate face
  revisits a few hundred free sets thousands of times, and 8 was too few to catch that: ACOPP118
  default paid 16,214 backend symbolic analyses for 33,922 QP minors, 38% of its serial run time in
  Pardiso's reordering phase. The list now starts at 8 and grows by one, up to 32, on each miss
  whose pattern was recently evicted (an ARC-style ghost list of hashes, reset with the list at each
  QP-solve exit). ACOPP118 default then pays 4,221 analyses (a flat 32: 4,162, measured 1.46x
  faster serial; the adaptive arm was not re-timed). A
  flat 32 (this branch's first version) cost real memory where it bought nothing -- peak RSS MSS2
  sqp-ipm 659 -> 959 MB, BIGBANK sqp-qn 341 -> 434 MB, ACOPR118 default 53 -> 123 MB -- and a
  budget on K's size was measured not to fix it (a session's memory is mostly fixed overhead);
  adaptive, all four are back at their cap-8 footprint. **Numerics are untouched**: a hit
  refactorizes into a symbolic analysis of the identical pattern, confirmed index array by index
  array, so the trajectory cannot depend on the list's size; the TRAIN 547 sweep is row-identical
  to m8 outside `backend_symbolic_analyses`, `backend_symbolic_repeats` and
  `symbolic_analysis_reuses`. No `iparm` change; the Accelerate path is unchanged. The diagnosis
  (why a numeric factorization and a symbolic analysis per minor, why the Schur-border path is off
  on these solves) and a prototyped, measured and NOT landed fixed-pattern eliminated KKT (exact in
  exact arithmetic, but not on Pardiso under the walk's 1e-8 regularization, because the pivot
  order matters; mixed cost) are in `docs/notes/2026-12-qp-linear-algebra-cost.md`.
- **SQP + QP walk: the row-accuracy cap (inexact-SQP condition for the exact-step QP options).**
  Under the EXPERIMENTAL `QpOptions::converged_refinement` (default off; nothing changes with it off:
  547 of 547 TRAIN cells bit-identical to m8, and an uncapped QP dump is byte-identical to the old
  format) the SQP hands each main-iteration QP solve a cap `kappa * h_k` (kappa = 0.1, `h_k` the
  funnel's own l1 infeasibility) through the new `QpSolveOverrides::row_accuracy_cap` /
  `row_accuracy_eq_rows`, recorded in the QP dump after the `overrides` levers only when finite
  (`docs/qp-dump-format.md`). The walk opens its unregularized terminal polish when the mandatory rows'
  l1 residual exceeds the cap (new counter `QpCounters::row_accuracy_polish_opens`,
  `docs/counters.md`); it cannot certify anything the walk would not. Fixes ALLINITC (major 20: a row
  violated four times the NLP's own infeasibility, certified `kOptimal`, then cycled in the funnel).
  Option defaults are NOT flipped; the evidence for that decision is
  `docs/notes/2026-12-row-accuracy.md` section 7.
- **QP walk: two EXPERIMENTAL options for degenerate faces, both default off.**
  `QpOptions::converged_refinement` (exact face steps: every walk EQP solve converges its
  dual-regularization-free refinement, so a step meets its own working rows instead of leaving the
  `dual_regularization * |lambda|` footprint that made implied constraints block) and
  `QpOptions::strict_row_certificate` (`kOptimal` reads a priced working row on both sides, and a
  gray-zone row contract refuses the certificate). With `converged_refinement` on, the walk also
  arms the mechanisms the exact path needs: a dead-end row certificate, a one-step fallback walk,
  a verified zero-multiplier probe, an ascent saddle ride / refusal, and a 10% rate rule on the
  refinement. Measured against independent QP oracles (the QP oracle harness), both on: more
  correct optima (corpus A default 2090 -> 2221, A sqp-qn 2531 -> 2601, Maros-Meszaros 68 -> 77),
  fewer false optima (9 -> 4, 13 -> 5), more correct infeasibility verdicts, no false
  infeasibility. Why off: at NLP level (TRAIN) three cells the default solves are lost (ALLINITC,
  BRITGAS, CRESC100: outer-iteration defects exposed by more exact QP answers, under diagnosis), and
  large QPs cost about 1.5-2x. Default behaviour is unchanged; the options fold into the QP
  options fingerprint and the QP dump (`cr=1`, `src=1`) only when set. Eight new `QpCounters`
  fields (`docs/counters.md`). See `docs/notes/2026-12-walk-degenerate-faces.md`.
- **QP walk: an add-site infeasibility certificate is read a second time with its rounding floor
  before it may end `kInfeasible`** (not option-gated). Before: the walk could return a false
  `kInfeasible` when the certificate's implied bound sat inside its own rounding. After: such a
  certificate ends `kNumericalError` (`QpCounters::farkas_rounding_refusals`).
- **SQP restoration follow-ups.** (1) The trust-region-floor exit now reads every feasibility gate
  of the convergence test: on a row- or column-scaled solve it could end the solve
  `kStalled`/`kTrustRegionFloor` at a point the caller-unit gate refuses, ahead of restoration.
  (2) The guard's stasis window resets where a restoration entry is created, not on a refused
  request (no behaviour change). (3) An exception out of the restoration phase now closes its
  `restoration_entered` with `restoration_exited{s: interrupted}` (`a` absent), folds the
  sub-solve's work into the interrupted solve's counters and propagates unchanged;
  `restoration_entries` counts measured excursions only, so this exit and the non-finite exit are
  paired in the trace and not counted (documented in `docs/counters.md` and the trace schema).
- **SQP: no restoration for a QP solver failure at a feasible point.** Before: a subproblem that
  failed numerically (or hit its iteration cap) at a point already feasible was routed, once its
  retry ladder or elastic ladder was spent, into feasibility restoration, which resumed at once,
  reset the radius and met the same failure, up to `max_restoration_entries` times. After: such a
  failure ends the solve with the subproblem failure (`StopReason::kSubproblemFailure`, or
  `kSubproblemIterationLimit` with kStalled). The earlier rule "a failure that promises a decrease requests
  restoration" is reversed.
- **SQP restoration: a failed restoration no longer reports a worse point.** Before: a restoration
  that neither resumed nor certified reported its restored point even when that point's constraint
  violation (the convergence test's inf-norm) was larger than where restoration was entered. After:
  the entry point is reported in that case; the status is unchanged. Only a CERTIFIED
  `kInfeasible` exit keeps the restored point (an uncertified one -- second-order refuted, or the
  certificate gate refused -- is held to the rule too). On a row- or column-scaled solve every
  feasibility comparison reads the convergence test's whole test (engine and caller units: worse
  in either measure rolls back). And on a reduced equality basis, a phase run over the retained
  rows that leaves the full violation no lower is retried once over every row, as ONE restoration
  entry (one `restoration_entered` / one exit, one escape budget; the undeclared
  `retained_rows_not_reduced` exit value is gone). `restoration_h_out` / `f_out` / `feas_out`
  document the phase candidate, which after a rollback is not the reported point. A no-restoration
  exit through an exhausted elastic ladder is counted (`qp_maxiter_exits` / `qp_numerical_exits`)
  and traced (`subproblem_failure`). See `docs/notes/2026-12-restoration-invariant.md`.
- **SQP, SSN subproblem mode: no more start-price exception.** Before: when the previous
  subproblem was finished by the walk, a wrong-signed price it kept on an active lower (upper)
  bound was handed to the SSN engine as a price on the opposite bound. Where that bound did not
  exist, `SqpSolver::solve` threw `SsnEngine::solve: start.z(j) ... prices variable j's UPPER bound,
  but that bound is absent`. After: the SQP projects each seeded bound price onto what the SSN start
  can carry (0 when it is wrong-signed for the side the seed reports active, or names a bound the
  subproblem does not have). A caller-supplied SSN start that prices an absent bound is still
  refused. The same projection now also guards the IPQP seed built after a disproved relaxation, which
  used to turn a kept wrong-signed lower price into an upper-bound multiplier. See
  `docs/notes/2026-12-ssn-start-price.md`.

#### stat-guard (the residual false-`optimal` class on column-scaled solves)

- **The caller-unit stationarity guard is componentwise (replaces the ceiling of 1).** On a
  column-scaled solve an `optimal` now needs every component r_j of the caller-unit Lagrangian
  gradient to pass `|r_j| <= optimality_tol` (the unscaled absolute test) or
  `|r_j| <= optimality_tol * (|grad f_j| + sum_i |J_ij lambda_i|)` (a componentwise relative
  backward error; floored at 2^-40). Neither test reads a quantity of another component. The old
  bound, caller-unit stationarity `<= 1`, passed hs033/HS33 from starts perturbed by ~1e-10..1e-8
  at major 0 with residual exactly 1. Refusals are counted in `scaled_convergence_refusals` as
  before. (An interim SNOPT-style normwise arm, `optimality_tol * (1 + ||lambda||inf)`, was removed
  in review: a large price on an unrelated row, even a zero row, let it certify a component with
  residual 1.)
- **A refusal now makes progress or ends.** A refused point first gets a least-squares
  re-estimate of its row prices at the same x, in the guard's own componentwise weights
  (`detail::polish_stationarity_multipliers`, one `hven::linear` factorization); the candidate is
  re-measured and adopted only when the convergence test and the guard both pass at it. New
  counters `stationarity_polishes` and `stationarity_polish_adoptions` (appended to
  `SqpCounters`; one more trailing key each on the trace's `sqp` counters, golden lines
  re-derived). A refusal streak in which the guard's measure stops falling by 10% for 10 majors
  ends the solve `stalled` with the new `StopReason::kCallerStationarityStalled`
  (`caller_stationarity_stalled`), labelled `acceptable` only when every caller-unit component
  passes the guard at `termination.acceptable_stationarity_tol`. Before, a refused point repeated
  to `max_iter`.
- **The column gate's confirmation read.** When `column_scaling` would install factors, the
  Jacobians are read once more at `x + 0.1 max(1, |x|)` (IPOPT's perturbation radius) and the rule
  re-run on the entrywise max of the two reads; if that does not fire, nothing is installed. A
  column small only because its variable starts near a zero of its derivatives is no longer taken
  for a unit; a problem the gate fires on for real keeps its factors unchanged. Cost: one more
  `evals_values` on a solve whose one-point rule fires (eval-count pin: a fired solve is the kOff
  solve's `evals_values + 2`, was `+ 1`).
- **Review fixes (stat-guard).** The guard reads bound activity in the caller's units
  (`feasibility_tol / d_j`; a large column factor no longer turns an interior point into an active
  one) and fails closed on non-finite or mis-sized inputs. A confirmation read that cannot be made
  (no finite probe point, `EvaluationError` at the probe, a non-finite probe Jacobian entry) vetoes
  the scaling and is counted; the probe steps the other way instead of overflowing. A carried
  column decision is taken only under the policy that made it (`SqpWarmState::column_policy`);
  otherwise the rule and its confirmation re-run. The non-finite-subproblem exit, which returns
  zero prices, reports `stationarity` and `complementarity` as NaN rather than at the old prices.
- **Re-review fixes (stat-guard).** The guard's `stalled` exit now needs actual stasis: 10 refused
  majors that each left x unchanged to rounding level (componentwise `10 eps max(1, |x_j|)`) with
  the measure not falling by 10%; a moving iterate or an elastic/restoration phase entry restarts
  the window. The multiplier polish is polled against `max_factorizations` before it factorizes and
  each factorization is charged to `factorizations` (+1 per polish on column-scaled solves that
  polish), and a failure of its factorization or any refinement solve is no proposal rather than an
  escaped exception. `stationarity_polishes` / `stationarity_polish_adoptions` are declared after
  `witness` (offsets of the earlier groups preserved; `sizeof`, JSON and goldens unchanged).
- **Docs:** what an SQP `optimal` guarantees on a column-scaled solve (`options-reference.md`,
  `getting-started.md`, `counters.md`, the SNOPT-like guide);
  `docs/notes/2026-12-caller-stationarity-guard.md`.

#### false-opt (a false `optimal` from degenerate column scaling)

- **The column rule's no-data floor (a declared change to the SCW rule).** `column_scaling = kAuto`
  (the default) read every finite nonzero Jacobian entry at the start point as scale data, so a
  variable started at zero and moved by rounding (entries ~1e-15 of their row) got a 2^39 factor,
  fired the gate, and the objective factor derived after it fell to ~1e-11: hs033/HS33 from a
  rounding-level start returned `optimal` at major 0 with caller-unit stationarity 1. An entry is
  now data only above 2^-40 of its row's largest entry (`detail::kColumnNoDataFloor`); below that it
  counts as a zero, so the rule is continuous at zero. On the TRAIN set this un-fires the rule on 38
  rounding-level member cells and changes nothing on SAWPATH, the one problem it scales
  (`docs/notes/2026-12-scaling-degenerate-column.md`). A start coordinate of ~1e-10..1e-8 can still
  produce the false verdict; that class is open.
- **No NaN on an optimal exit.** When the export's sign sweep zeroed a negative inequality price,
  `SolveResult::stationarity` and `complementarity` were NaN; they are now measured at the returned
  multipliers (every such row measured within `optimality_tol`).
- **Trace / history: `stationarity_caller` on a column-scaled solve** now divides each variable's
  residual by its own column factor as well as the objective factor, and `feasibility_caller` is the
  caller-unit measure also without the row layer (`trace-schema-v1.md` section 6, pre-tag meaning change;
  no golden line moves).
- **Docs:** what `optimality_tol` is tested against and what an `optimal` guarantees, in
  `options-reference.md` (common options) and `getting-started.md`. The caller-unit stationarity
  ceiling (1, on column-scaled solves) is unchanged.

#### The stationarity-witness reading

- **One new `QpOptions` field, default off.** `stationarity_witness_reading` (`bool`, default
  `false`; listed as `qp.stationarity_witness_reading` in `docs/options-reference.md`). When true,
  the walk's `kOptimal` exit searches the exported point for a multiplier vector under which every
  free column's stationarity residual passes, and only COUNTS the outcome: status, point and every
  other counter are unchanged. Off reads nothing. It has not been evaluated as a default; no
  default changes.
- **A new counter group, `witness`.** `StationarityWitnessCounters` carries 26 `Index` counters
  (the `witness_*` fields), nested in `QpCounters::witness` and, summed over every walk subproblem,
  in `SqpCounters::witness`, declared last so no earlier offset moves. `sizeof(QpCounters)` grows
  from 1096 to 1304 bytes and `sizeof(SqpCounters)` from 1744 to 1952 (+208 each; measured with
  clang 22 on x86-64). The JSON trace's `counters` object gains a trailing `"witness":{...}` with
  the 26 keys after `"qpd"`, and `dump_counters` gains 26 `witness.*` lines; all 26 are 0 unless
  the option is on. A consumer that compares the counter structs byte-wise or reads the trace
  counters tree by position sees the extension.
- **One default-path change claimed behaviour-neutral: the terminal certificate gate.** The QP
  terminal certificate gate is refactored into `terminal_certificate_gate`
  (`src/qp/walk/walk_engine.cpp`); no decision is meant to move. Evidence: on 543 solved cells of
  the 141-problem TRAIN set (547 planned cells; the four SSN start-price cells BRITGAS, DECONVC,
  STEENBRG and YORKNET throw the same error with no row in all three builds) with
  the `default`, `sqp-qn`, `sqp-ssn` and `sqp-ipm` labels, the branch with default options
  matches `m8` (1e8034590) in every status, iteration, evaluation and other counter, in every
  residual column bit for bit, and in the returned point bit for bit; with the option on, those
  columns and the point are also unchanged, and 463 cells record at least one witness read. The 17
  cells that were deadline-truncated in earlier sweeps were excluded up front; no cell hit a time
  budget in this sweep. The four SSN start-price cells were not compared. The sweep is an identity check, not a
  governed measurement round; its evidence was kept outside the repository.

#### QPD (degeneracy options in the QP walk)

- **Five new `QpOptions` fields, all default off.** `degeneracy_repair_key`, `degeneracy_drop_band`,
  `degeneracy_ratio_band` and `degeneracy_exchange_band` (`bool`, default `false`), plus the
  experimental `degeneracy_perturbation` (`bool`, default `false`; not combined with
  `degeneracy_ratio_band`). They are listed as `qp.degeneracy_*` in `docs/options-reference.md`.
  With all five off the walk's decisions are the previous ones.
  They have not been evaluated as defaults; no default changes.
- **A new counter group, `SqpCounters::qpd`.** `QpdCounters` carries 14 `Index` counters (the walk's
  QPD fields summed over every QP solve of an SQP solve), declared after every existing field, so no
  earlier offset moves; `sizeof(SqpCounters)` grows by 112 bytes. The JSON trace's `counters` object
  gains a trailing `"qpd":{...}` with the 14 keys after `"ipqp"`; the 14 are 0 wherever the options are
  off. A consumer that compares `SqpCounters` byte-wise or reads the trace counters tree by position
  sees the extension.
- **One default-path behaviour change: the zero-motion cap.** The walk's zero-motion cap was
  `2(n + mi)`; it is now `2(n + mi + repair re-releases)`, the dead-end repair's re-releases being
  counted. It differs from the old cap only on a walk the old cap would have ended
  (`zero_motion_cap_hits`), which then continues. Evidence: baseline-identical on 4,388 of 4,389
  compared cells (`docs/notes/data/2026-12-m8-qpd-l0/RESULT-QPD-L0.md`); the options were not
  evaluated as defaults.

#### ainf-fix (false infeasibility verdicts in the SQP engine)

- **The equality basis no longer ends a solve.** Before: when a dropped equality row's combination
  gap read inconsistent at two iterates whose group Jacobian values were byte-identical, the SQP
  solve ended `kInfeasible` with `StopReason::kInconsistentEqualities`, uncertified. Identically
  zero rows (FLETCHER) passed that test trivially. After: the evidence is still reported
  (`SqpEqualityBasisReport::inconsistent_row` and its fields, the `kInconsistentEqualities` notice),
  but every row is handed back to the QPs (`handed_off`) and the elastic ladder and the restoration
  certificate decide. A row whose gradient is negligible (`sum_i |dc/dx_i| (|x_i| + |dx_i|) <=
  1e-10 |c|`, zero rows included) is not evidence: it is reported in the new
  `SqpEqualityBasisReport::negligible_row`, never in `inconsistent_row`, and hands the rows back
  without the notice. `StopReason::kInconsistentEqualities` is kept (value and name) and no engine
  produces it; the internal `MajorOutcome::kFinishInconsistentEqualities` is gone. Re-derived pins:
  `EqualityBasisModes.F2*` (x6) and `SqpSolverCertifiedFallback.E1*` now read the restoration's
  certified `kInfeasible`.
- **The negligible-row predicate gains a coordinate-scale floor** (second design revision, after review): the
  reach is `sum_i |dc/dx_i| (|x_i| + |dx_i| + 1)` (one unit of the engine's column metric), so an
  affine row whose support stands at `x_i = 0` is no longer "negligible". Re-derived pin:
  `EqualityRowNegligible.TheVerdictIsRowAndColumnScaleInvariant` becomes
  `...TheVerdictIsRowScaleInvariant` (the floor is not column-scale invariant by design).
- **A certificate of local infeasibility is checked to second order (third design revision).** Before: a
  `kOptimal` restoration sub-solve at a point that still violated the constraints was certified
  `kInfeasible` on first-order stationarity alone, also at saddles and maxima of the violation
  (FLETCHER, LOOTSMA, HS88, HS92). After: at that event only, AFTER the existing first-order
  certificate gate, the point is checked (`detail/sqp/globalization/second_order_certificate.h`;
  `docs/notes/2026-12-ainf-second-order-certificate.md`, section 13 for v3). The decision is the
  multiplier-free composite second derivative of the violation along a critical line, and what an
  outcome claims depends on the second derivatives. EXACT: the curvatures come from the model's
  Hessian (the violated rows' sum in one evaluation, each kink row in its own, objective weight 0,
  at most 106 per check), so a negative reading proves the point is not a local minimizer; three
  shrinking probes of the true violation guard against evaluation noise only. DIFFERENCED
  (quasi-Newton): the curvatures come from one Jacobian difference and three shrinking probes must
  agree with them; what is verified is exactly that a strictly lower-violation point exists within
  the local radius of the point, confirmed at three shrinking scales -- nothing about local
  minimality. Either way the phase then restarts from the lower point (an escape;
  `SqpAdvancedOptions::max_restoration_escapes`, default 3 per entry). A PASS needs exact second
  derivatives and an exhaustive search, and holds to the stated tolerance: n <= 105, every face
  fully eigen-decomposed, no reduced eigenvalue below the eigen-solver's backward error; larger, a
  clean inertia read, no reduced eigenvalue below `-1e-6 max|H_ij|`. A critical cone of dimension 0
  passes in BOTH modes: it is a first-order fact (the exact Jacobian and the multipliers; no second
  derivative enters, and none is evaluated -- the cone is determined before any curvature). Apart
  from that, differenced mode never passes: a search that finds nothing is LIMITED ("no negative
  curvature was found at the differencing resolution"). Otherwise the result is LIMITED: still
  certified, to first order, and it says so.
  New `SolveResult::infeasibility_second_order` (`SecondOrderCheckState`:
  `not_run`/`passed`/`limited`/`refuted`); new `StopReason::kRestorationSecondOrderRefuted`
  (`restoration_second_order_refuted`): a lower point no escape went to (escape or iteration budget
  spent, or the point could not be evaluated -- the message says which) ends `kInfeasible`
  UNCERTIFIED with this reason (kNone stays the certified verdict's); certified messages now say
  "passed the second-order check" or "certified to first order". Limits are honoured before every
  operation of the check: one arriving inside it ends the solve with that limit
  (one arriving during the operation that completes a verdict leaves the verdict standing); a stop,
  deadline or exhausted factorization budget already in force when the check starts makes it do no
  work and return LIMITED -- one rule for every stop source: a callback's `kStop` returned on the
  restoration's converged terminal row is a stop in force exactly as a token requested there. As
  released, that LIMITED result was still reported `infeasible`: see the fix under 0.2.3. Every
  LAPACK decomposition and
  factorization the check performs is in `factorizations` and counts against
  `max_factorizations`; `common.threads` applies to them. New internal helper
  `hven/detail/linear/dense_spectral.h` (LAPACK `dsyev` / `dgesvd`; Accelerate shim entries added). New
  counters `SqpCounters::restoration_second_order_{checks, passed, limited, escapes,
  refuted_stops, limit_stops, factorizations, jacobian_evals}` (appended; `kSqpCountersFieldCount`
  131 -> 139, `sizeof(SqpCounters)` 1568 -> 1632), new `MessageKind::kRestorationSecondOrder`
  (`restoration_second_order`; 18 kinds), new `SqpTiming::restoration_second_order_seconds`;
  `sizeof(SqpOptions)` 768 -> 776. A solve that never reaches a certification event is unchanged,
  counter for counter. HS88 and MSS1 under the `sqp-ssn` label are no longer falsely certified but
  still do not solve (unresolved). LEWISPOL under `sqp-qn` stays certified infeasible and passes
  (its critical cone has dimension 0). The large tier's behaviour on macOS/Accelerate is UNOBSERVED.

#### The trace prints what the tolerances test

- **Scaled measures in the trace; no legend.** Before: the console `stat feas comp` columns and the
  JSON `iter` keys `stationarity`/`feasibility`/`complementarity` printed the measures mapped to the
  caller's units (IPM: divided by the objective scale; SQP: row/column scaling removed), so under
  scaling the printout hid why a solve continued (a printed stationarity of 1.4e-11 against an
  `optimality_tol` of 1e-6, with the objective scaled up 7e4 times). After: those columns and keys are
  the scaled problem's values, exactly what the convergence test compares with the tolerances; the
  headers read `stat_scl feas_scl comp_scl`; the caller-unit values are the new trailing `iter` keys
  `stationarity_caller`, `feasibility_caller`, `complementarity_caller` and the unchanged
  `IterationRecord::{stationarity, feasibility, complementarity}` (`history`, callback).
  `IterationRecord` gains `tested_stationarity`, `tested_feasibility`, `tested_complementarity`. The
  printed `legend` block and `ConsoleTraceSink::Format::legend` are removed; the column reference is
  `docs/trace-schema-v1.md` section 8.1. Unscaled solves print the same numbers as before.

#### I18 (issue 18: a feasible walk QP ended kNumericalError)

- **The walk's EQP accuracy stop.** Before: the EQP answer was accepted once its residual fell
  below the regularization's footprint, which on a narrow box (an SQP trust region of 3.8e-6) let an
  answer off by three radii through, and the walk ended `kNumericalError` on a feasible QP. After: on
  the independent working set's walk, when the first refinement moves a free variable farther than
  the trust-region radius, refinement continues until the last correction is at most half the step,
  keeping only steps that contract tenfold. Both working-set algebras.
- The test loader (`tests/qp/support/qp_dump.h`) sets `hessian_known_convex` from a dump's `hkc=`.

#### I17 (issue 17: weak columns under `column_scaling = kAlways`)

- **Ladder diagnostics.** Before: an exhausted elastic ladder printed only its rung count, and the
  `sqp.major` row's `qp_status` was overwritten by the last rung's. After: the row keeps the main
  QP's status and carries a `ladder` block (also on a usable ladder, the certified fallback's
  included); the console line and the `elastic_exhausted` message (its `ladder` key) state the
  entry route, both statuses, the final penalty and `closed`/`reduced`/`promises_f`/`slack_l1`;
  restoration QPs are recorded in an attached `Ledger`
  (`<prefix>_resto<entry>_<run>_<lifetime run>_qp_<k>`).
- **`SqpOptions::caller_step_limit`** (default 0, off): `|dx_j| <= r (1 + |x_j|)` in caller units,
  folded into every QP box, restoration's x-block included; a variable stopped by it is reported
  free and the step trust-region-limited.
- **`SqpOptions::column_scaling_factor_max`** (default 1024): the clamp on the `kAlways` column
  factors; `scaling_factor_max` keeps the rows and objective, and `kAuto`'s columns.
- **`SqpAdvancedOptions::qp_dump_dir` / `qp_dump_policy`** (`QpDumpPolicy`): the walk's QPs as
  "D4QP 1" files (`docs/qp-dump-format.md`).
- These options are SQP-only: the interior-point solver has no trust region, column layer or walk QP.

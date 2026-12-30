# Changelog

### Unreleased (0.2.3)

Kept under a level-3 heading until the version moves: `Version.ProjectLibraryPackageAndChangelogAgree`
reads the first level-2 heading as the release's version. At the release it becomes `## 0.2.3`.

#### SQP: the reset and the curvature limits of the quasi-Newton matrix

- **Changed (`hessian_mode = kLbfgsDamped`): every refused update counts towards the reset of the
  matrix, also one of a step too short to measure.** Before, such an update did not count, so a
  solve whose steps had become very short kept its matrix. The reset comes after 5 refused updates
  in a row.
- **Changed: that reset keeps the diagonal of the matrix** where an update was taken since the last
  reset, and the next update does not rescale it. Before, the matrix became a multiple of the
  identity and the next update set its scale anew, so one stiff variable could make every
  direction stiff. A diagonal is kept at most once until a full reset: the next reset for refused
  updates goes to the start value. Only where the matrix carries at most
  `advanced.max_lbfgs_full_memory_dimension` variables; above that, and on every other reset,
  nothing changes.
- **Changed: the two upper limits on the curvature of an update, on the scale of the matrix and in
  the conditioning test, are `1e8` times its start value**, not `1e8` outright. Before, a problem
  whose curvature is above `1e8` everywhere had nearly every update refused and crawled. The start
  value follows the first gradient ([statuses.md](docs/statuses.md)); where it is 1 the limits are
  as before.
- **Fixed (`hessian_mode = kLbfgsDamped`): a finite first gradient whose quotient with the first
  trust radius overflows no longer throws `std::invalid_argument`.** The start value was infinite;
  it is now the largest double.
- *For you:* quasi-Newton solves that never had 5 refused updates in a row, those of short steps
  included, and that reached neither of the old `1e8` limits are unchanged. Exact second
  derivatives are not affected.

#### SQP: the active-set QP kernel can be chosen

- **Added: experimental key `sqp.active_set_kernel` (id 30, bool, default false).** Set, the SQP's
  QP subproblems are solved by the active-set QP kernel and not by the walk: each iteration's, the
  second-order correction, the elastic rungs, those of feasibility restoration, and the check of an
  optimal end (with exact second derivatives only). The entries of this release that speak of the
  kernel describe solves with this key.
  Without the key nothing changes. The key brings more than another QP solver: with it a step that
  leaves constraints open must bring them closer, the trust radius also grows on a fall of the
  violation, restoration judges its steps by the violation and an optimal end is checked once more
  for a way down by negative curvature (all below). The kernel factors the reduced Hessian, exact or
  quasi-Newton, with the library's dense Cholesky at `common.threads`, so its results can depend on
  the thread count (`docs/known-limitations.md` entry 36).
  - *Quasi-Newton second derivatives* (`hessian_mode = kLbfgsDamped`): where the Hessian covers
    more than `advanced.max_lbfgs_full_memory_dimension` variables, the kernel solves the
    subproblem itself, with the Hessian as a sparse and a low-rank part. It can be slower than the
    default engine where many variables are strictly between their bounds at the solution; with more
    than 3000 variables strictly between their bounds a subproblem can end without an answer, and
    the solve can fail (`docs/known-limitations.md` entry 43). An optimal end of a quasi-Newton
    solve is not checked for a way down.
  - *Refused, with `std::invalid_argument` naming both options:* `qp_mode` other than `kWalk`;
    `advanced.elastic_rung_engine = kTier`; the
    experimental `qp.` keys; and a value other than the default of `qp.primal_regularization`,
    `qp.dual_regularization`, `qp.max_schur_border_dimension`, `qp.schur_condition_max`,
    `qp.working_set_algebra`, `qp.independent_working_set`,
    `advanced.adaptive_dual_regularization`, `advanced.adaptive_dual_regularization_max` or
    `advanced.qp_iteration_limit_retry`.
  - *QP dumps:* `advanced.qp_dump_policy` writes the kernel's subproblems too, except one whose
    quasi-Newton Hessian has a low-rank part (`docs/qp-dump-format.md`).
  - *Not there with it:* the second order of an answer is not proved
    (`sqp.certify_second_order` asks for a proof); a hot start's factorization is not used; an
    attached ledger gets no record of a subproblem, and the trace no `qp.mode` line. More in
    `docs/known-limitations.md`.

#### SQP: time limit inside an active-set QP

- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): the SQP's
  `common.time_limit_seconds` is also read inside a QP subproblem, not only between subproblems.**
  A kernel QP that reaches the deadline ends with `kIterationLimit` and `kTimeLimit`; the solve ends
  `kTimeLimit` at the current iterate with the same message and `return_best` rule as a limit hit
  between two QPs, without retry, elastic step or restoration. No other solve changes.

#### SQP: false verdicts on scaled solves

- **Fixed: a solve scaled by columns or rows could report `optimal` or `acceptable` at a point that
  was not.** The test of the stationarity in your units let a component pass when it was
  small against the terms it sums (`|grad f_j| + sum_i |J_ij lambda_i|`). Such a residual is a small
  relative change of the data, but the point can be far from every solution: where the terms are
  large and nearly cancel, a long way down the objective can be left. Now every component is held to
  `optimality_tol`, or to `termination.acceptable_stationarity_tol`, in your units, as on an
  unscaled solve.
  - *Which releases:* 0.2.0 to 0.2.2 where the columns are scaled, which `column_scaling = kAuto`,
    the default, does when the columns of the start Jacobian are badly scaled; 0.2.2 also with
    `row_scaling` alone (0.2.0 and 0.2.1 had no test in your units there, see 0.2.2). An unscaled
    solve was never affected, and none changes.
  - *For you:* most scaled solves end as before. Where large terms cancel, a solve that ended
    `optimal` can go on to a better point, or end `stalled`, `acceptable`, at a limit or, rarely,
    `numerical_error`.
  - The re-estimate of the multipliers after a refusal, and the measure whose decrease keeps such a
    solve going, are now taken against `optimality_tol` in your units as well. The re-estimate is
    not repeated from the same point and multipliers; `stationarity_polishes` can be lower or
    higher than before.
- **Fixed: `infeasible`, also certified, on a column-scaled solve at a point where the violation still
  falls.** This is a separate fault, in 0.2.0 to 0.2.2. The restoration phase measured the slope of the
  violation in the solver's scaled variables, where it can be thousands of times smaller than in
  yours, and its result was reported without measuring it again. The verdict is now given only where
  that slope, measured in your units at the returned point and multipliers, is within
  `optimality_tol`. So a solve that ended `infeasible` can now end `numerical_error` with stop
  reason `restoration_no_claim`, or `acceptable` where the point passes that tier.

- **Fixed: with scaling active, `optimal` or `acceptable` could contradict the stationarity
  returned with it.** The test in your units divided an already summed, scaled gradient by the
  factors, which where large terms cancel is not what your functions give. The word is now compared
  with the returned measures: where they miss its tolerances the solve ends `acceptable`, `stalled`
  or with the ending the label was put on, and the message says so. A fault of released versions,
  from 0.2.0. Unscaled solves do not change.

#### SQP restoration

- **Fixed: above 105 variables, the second-order check of a restored point could end `kLimited`
  where active constraints couple variables, with Intel MKL (Linux and Windows).** A fault of
  released versions, 0.2.0 to 0.2.2: the matrix the check projected with had a zero block, the
  backend perturbs pivots there, and a perturbed factorization is not accepted.
- **Fixed: above 105 variables, the check could report `kPassed` at a point with a way down where
  active constraints depend on each other.** A fault of released versions, 0.2.0 to 0.2.2: it
  could take dependent constraints for independent ones and conclude that no direction was left.
- **Fixed: above 105 variables, the search of the check could report a curvature that does not
  exist**, and then end `kLimited` instead of finding a way down.
  - *For you, the three entries above:* the check above 105 variables now takes constraints that
    depend on each other, also a constraint equal to a variable bound. An `infeasible` can now
    report `kPassed` or find a lower point where it reported `kLimited`, and the solve then goes on
    from that point. The limited reason `kRankUnestablished` is no longer given. The number of
    factorizations a check takes can differ. Problems of up to 105 variables do not change.
  - *Known:* with exact second derivatives and more than about 105 active constraints the check
    still does not find a way down, and can end `kLimited` (every platform, 0.2.0 to 0.2.2 too).
    With quasi-Newton second derivatives, a solve that ended `infeasible` before can now end
    without a verdict in rare cases.
- **Changed: a restoration over a reduced equality basis goes on over every row while a row it set
  aside is violated.** Before, the phase carried only the rows the basis kept, and once it had
  lowered the violation the solve could end, or go on, with a row that was set aside still violated:
  such a row is dependent on the kept ones only to first order at the point of the split. Now the
  phase is continued over every row, from the point it reached where that is better than where it
  was entered, within the same restoration entry and the same budget.
  - *Which solves:* those with linearly dependent equality rows at the point of the split
    (`advanced.equality_basis`, on by default) that enter restoration and leave a set-aside row off
    by more than `feasibility_tol` in your units. No other solve changes.
  - *For you:* such a solve can end differently (`optimal` where it ended `numerical_error`, for
    one), and its counters can differ. An `infeasible` after it rests on multipliers and a
    second-order check over every row.
- **Fixed: a second restart of one restoration read an object that had already ended** (undefined
  behaviour, in 0.2.0 to 0.2.2). No wrong result is known.
- **Fixed: `infeasible`, also certified, although the second-order check had not run.** A fault of
  released versions, 0.2.0 to 0.2.2, with two causes: a factorization limit, a deadline, a stop
  token or a callback's stop that was already in force when the check was due; and a model that
  could not give what the check asked for (`EvaluationError`, or a value that is not finite): second
  derivatives, or the constraints at a trial point near the returned one. In
  both the solve could end `infeasible` on a feasible problem, for example at a start point that
  maximizes the violation.
  - *Now:* a limit or stop ends the solve with that limit or stop. A check that cannot evaluate the
    model ends it `numerical_error` with stop reason `evaluation_failure`; the SQP engine had not
    used that reason before.
  - *For you:* a solve that ended `infeasible` in one of these two cases no longer does, also where
    the problem is in fact infeasible. A stop requested on the restoration's last iteration now ends
    the solve `interrupted` at the point restoration was entered from. Solves with no limit or stop
    in force and a model that can be evaluated do not change. `restoration_second_order_limit_stops`
    now counts the limits that were in force, which `restoration_second_order_limited` counted.
- **Fixed: `infeasible`, also certified, at a point that was not shown to be stationary for the
  violation**, although the verdict says that it is. A fault of released versions, 0.2.0 to 0.2.2.
  The restoration phase can end with a multiplier on an inequality that is satisfied by more than
  `feasibility_tol`; without that constraint the multipliers found leave a slope. The
  second-order check found this, and the solve reported `infeasible` all the same, on feasible
  problems too. It is rare, and less so with quasi-Newton second derivatives than with exact ones.
  - The same where a variable is at one of its bounds and the slope falls away from it, in the same
    releases: the returned point was not shown to be stationary for the violation, because the check
    worked with multipliers that do not fit the constraints it counts. There it could even report
    that the point had passed (`infeasibility_second_order` at `kPassed`).
  - In the same releases `kPassed` could be reported although, over the constraints the check counts,
    the multipliers were not stationary to `optimality_tol` in your units. Such an end is now
    `kLimited`, and the message says why; its status and `infeasibility_certified` do not change.
    What a passed check can still miss, above all with variables in very different units and with
    column scaling, is in `docs/known-limitations.md`, entry 6. The gap named there for a constraint
    that is close to its limit and changes only slightly along a direction is in 0.2.2 too.
  - *Now:* the check looks for a point of lower violation there too. Where it finds one the solve
    goes on from it, and can end `optimal`. Where it finds none the solve ends `numerical_error`
    with stop reason `restoration_no_claim`, and the message says why; one that had evaluated a
    feasible point ends `stalled`, as before.
  - *For you:* a solve that ended `infeasible` this way no longer does, also where the problem is in
    fact infeasible. With `advanced.max_restoration_escapes` at 0 or used up, a solve that ended
    `acceptable` can now end `numerical_error` with stop reason `restoration_second_order_refuted`,
    and its message says that a point of lower violation was found. Where the slope at the point is
    not small against the violation that is left, the solve can still end `acceptable`, or
    `numerical_error` with `restoration_no_claim`, and the message names only that. Under a small
    `max_factorizations` the longer search can use the limit up, and the solve then ends
    `work_limit`.
- **Fixed: `infeasibility_second_order` could be `kPassed` at a maximum of the violation where second
  derivatives of the constraints are above about 1e154.** A fault of released versions, 0.2.0 to
  0.2.2, up to 105 variables: the size of the matrix of second derivatives overflowed, and with it the
  curvature that the check counts as rounding, so every curvature passed. Such a check now ends
  `kLimited`. This changes no status except under a `max_factorizations` that the check uses up.
- **Fixed: `infeasible`, also certified, although an equality constraint set aside as dependent was
  violated by more than `2 * feasibility_tol` and no check had counted it.** A fault of released
  versions, 0.2.0 to 0.2.2: the second-order check did not see that constraint and could report
  `kPassed`. Restoration now goes on over every constraint, and where no iteration is left for that
  the solve ends without that claim: `numerical_error` with stop reason `restoration_no_claim`, or
  `acceptable` where the point meets those tolerances.
- **Changed: the message of an `infeasible` whose second-order check could not decide opens with
  that.** It began with "locally infeasible (certified to first order: ...". A
  point of lower violation, also a feasible one, can be close to such an end, and
  `infeasibility_certified` proves nothing about it: the flag speaks of the constraints linearized
  at the returned point. The message now begins with "locally infeasible to first order only" and
  names that proof after it. Status, flag and `infeasibility_second_order` (`kLimited`) are the same.
  `docs/known-limitations.md`, entry 6, names the kinds of problems where we have seen feasible
  problems end so.

#### SQP: rows in your units on row-scaled solves

- **Changed: a row-scaled solve reads its rows in your units on the way, not only at the end.**
  A row scaled down by a factor could hold to `feasibility_tol` in the solver's units and not in
  yours. The convergence test refused such a point, while the handling of steps, of dependent
  equality rows, of the elastic QP and of restoration took it for feasible, so the solve could go
  on to a limit or an error. Those places now ask for both. (The active-set QP kernel,
  `sqp.active_set_kernel`, solves each QP with a row tolerance small enough for the most scaled
  row, though not below the rounding of its rows. On it, the promise of a lower objective that
  keeps an elastic step reads the rows in the solver's units, as a merit, and so does the reading
  of a relaxed step that lets the radius grow.)
  - *Which solves:* only those with row or column factors. An unscaled solve does not change.
  - *For you:* some solves that ended at a limit, `stalled`, `acceptable` or `numerical_error` end
    `optimal`. Others go to restoration now and can end `infeasible` where they ended with one of
    those words before, and a few that ended `optimal` no longer do and can rarely end
    `infeasible`. The path, and with it the counters, can differ.
- **Fixed: a row-scaled solve could miss a dependent equality row in your units and end `stalled`
  or at a limit.** The miss of equality rows set aside as dependent is now shared out, and their
  multipliers are lifted, in your units. Unscaled solves do not change; a row-scaled solve with such
  rows can take another path, and a few end with another status in either direction. Where such rows
  differ in size by a factor of about 1e7 or more, the split of dependent rows can be refused, every
  row then goes into the QP, and some solves that ended `optimal` before no longer do.
- **Changed: a solve whose point was refused for a row or bound in your units, and which then asks
  the same QP again, unchanged and with no step judged between, ends `stalled`** instead of running
  to the iteration limit (`qp_mode` `kWalk`).
- **Changed: the message of a solve that ends at a row it cannot meet says so.** Where the message
  names a violated row, it adds how much the rounding of the variables alone can change that row,
  and says when the violation is not above it. A solve that reaches its iteration limit just after
  such a refusal now names the row or bound. No status, iterate or counter changes.

#### SQP stalls

- **Changed: a solve whose QP subproblems repeat without a judged step between ends `stalled`**
  (`qp_mode` `kWalk`). A step within the no-motion tolerance is taken without the globalization
  judging it. Where that leads back to a subproblem already solved, every input equal bit for bit,
  it is solved once more with nothing kept from earlier ones; at the next repeat the solve ends with stop
  reason `none`. Before, it ran to the iteration or another limit.
- **Changed: that stall's message says why**: the variable with the largest stationarity residual,
  the size of its terms and what double precision resolves there, or the row or variable with the
  largest violation.
- **Added: where x stands and only the stationarity fails, the multipliers are estimated once
  more** by least squares; they are adopted, and the solve ends `optimal`, only if the whole
  convergence test passes at them. The factorization is counted.
  - Four experimental counters say when either happened, written only where they are not 0:
    `sqp.repeated_qp_ends`, `sqp.unjudged_qp_list_peak`, `sqp.standing_price_fits` and
    `sqp.standing_price_fit_adoptions`.
  - A solve in which every step is judged is unchanged in status, iterations and counters.

#### SQP iteration limit

- **Changed: the SQP's default `common.max_iterations` is 1000.** It was 100. The default now sits in
  `CommonOptions` itself; `IpmOptions` already had 1000 per phase and does not change.
  - *For you:* a solve that ended at the iteration limit after 100 can now go on and solve, or run
    up to ten times longer before it stops. Set `common.max_iterations = 100` for the old behaviour.
  - *Why:* on our 2,356 test solves from 124 real problems the default QP engine solved 55 more and
    lost none; factorizations were typically 3 % more, and 26 % more in total, spent on solves that
    ended at 100 before.

#### SQP: removed experimental options

Code that uses the typed tag of a removed key, such as
`set<experimental::SqpTrustRegionReset>(…)`, no longer compiles.

- **Removed: experimental key `sqp.trust_region_reset` (id 19).** An accepted step carries its radius
  on, as with the key off, which was the default. Our test runs showed no gain from the key, and the
  convergence proof does not need it: a carried radius never falls below `trust_region_min`. Setting
  the key throws and names it as removed.
- **Removed: experimental key `sqp.row_scaling_power_of_two` (id 6).** Row factors are used as they
  are computed, as with the key off, which was the default. Setting the key throws and names it as
  removed.
- **Removed: experimental key `sqp.restoration_slack_reset` (id 4).** In a restoration phase judged by
  the funnel, a trial refused for the funnel's ceiling stays refused, as with the key off, which was
  the default. The active-set kernel's restoration phase (`sqp.active_set_kernel`) measures
  every trial at its closed-form slacks and has no use for the key. Setting the key throws and names
  it as removed.
- **Removed: experimental key `sqp.restoration_proximity` (id 5).** The restoration phase minimizes
  the violation alone, as at the key's default 0, and is not held near the point it was entered
  from. No weight showed a gain. With it goes the refusal of the key together with `kLbfgsDamped`.
  Setting the key throws and names it as removed.
- **Corrected: what the savings of `sqp.trust_region_shrink_to_step` rest on.** The totals given for
  the key under 0.2.1 should not be read as typical. Most of the quasi-Newton saving comes from one
  problem: iterations fall by 13.8 % with it and by 5.7 % without it. The typical saving in
  factorizations is about 5 %. The key and its default (off) are unchanged.

#### SQP warm start

- **Changed: a refused warm start says whether the declared dimensions or the bound structure
  moved.**

#### Build and dependencies

- **Fixed: hven compiles for macOS before 26** (affected: 0.2.0 to 0.2.2). The library read a
  double from text with a function that Apple's C++ library has only from macOS 26 on, so the
  build stopped with an error on an older system, or with an older `CMAKE_OSX_DEPLOYMENT_TARGET`.
  hven needs macOS 13.3 or newer, because Accelerate's LAPACK interface starts there; CMake now
  refuses an older target with a message that says so.
- **Added: lusol-cpp, a sparse LU factorization, as a vendored dependency** (`dep/lusol-cpp`, tag
  v0.3.2, MIT OR BSD-3-Clause, `notices/lusol-cpp-mit-bsd3.txt`): a static library hven links
  privately, installed as `libhven_lusol.a` beside `libhven.a` and exported with hven's targets, so
  `find_package(hven)` and `add_subdirectory(hven)` consumers need no change; the
  active-set QP kernel (`sqp.active_set_kernel`) uses it. **If you link `libhven.a` by hand**, add
  `libhven_lusol.a` after it (`-lhven -lhven_lusol`); without it the link fails on missing
  `lusol::` symbols.
- **Changed: the strict floating-point exception is a checked set of directories.** The QP kernel's
  certificate translation units and `exact_sum.cpp` (`src/strict_fp/`), their bit-reproducible
  tests (`tests/qp/strict_fp/`) and lusol-cpp compile with no fast-math-class flag and no
  contraction. Everything in those directories is strict and nothing outside them is;
  `cmake/hven_strict_fp.cmake` fails the configure if that stops holding.
- **Removed: `HVEN_FP_MODE=FAST`.** It built hven with `-ffinite-math-only`, under which a compiler
  may remove the library's checks for NaN and infinite values, so that a solve could end with a false
  `optimal`; use `STRICT`, the default, or `SAFER_FAST`.
- **Changed: hven is compiled without fast-math by default.** `HVEN_FP_MODE` is now `STRICT` unless you
  set it, in `CMakeLists.txt` and in every preset; it was `SAFER_FAST` (`-ffast-math
  -fno-finite-math-only`; with clang-cl `/fp:fast /clang:-fno-finite-math-only`). The compiler no
  longer reorders sums, replaces divisions by products with a reciprocal, or ignores the sign of zero
  in hven's code. It may still contract a product and a sum into one fused operation where it does so
  by default, and the optimization level is the same.
  - *For you:* a solve can take another path than with 0.2.2: other last digits, other iteration
    counts, and on a problem at the edge of what the solver can do another status, in either
    direction. The interface, the binary layout and the flags your own files need do not change.
  - *Among hven's own tests* (7,141; Linux, Release) two solves are lost by the change and one is won,
    all three decided by last digits. Lost: a QP subproblem of an optimal power flow problem on the
    border algebra, which now ends `kIterationLimit`, and a second restoration phase of the SQP with
    dense factorizations, which now ends `kNumericalError` as it already did with sparse ones. Won: a
    QP subproblem that ended `kNumericalError` and is now `kOptimal`. The two weaknesses are not new;
    `docs/known-limitations.md` describes them (items 26 and 5).
  - *To get the old build:* `-DHVEN_FP_MODE=SAFER_FAST` when you configure hven. The expected values in
    hven's tests are those of `STRICT`, so some tests fail in that build.
  - A build directory configured before keeps its mode in the CMake cache: configure it afresh, or with
    `-DHVEN_FP_MODE=STRICT`.
  - *On Windows* `STRICT` itself changed, from `/fp:strict` to `/fp:precise`, so that the mode means the
    same everywhere.

#### Both engines

- **Fixed: `solve()` called on a solver from inside its own running solve is now refused.**
  - `SqpSolver`: refused; before, such a call could return a wrong result. Made from inside the
    model's gradient or Hessian evaluation it could change the running solve's answer, in rare
    cases to `optimal` at a point that is not stationary. Made from the iteration callback it was
    not seen to change the answer, only the reported work counts and the order of the multipliers
    in later iteration events.
  - `IpmSolver`: refused; before, such a call could crash. The running solve read a null pointer at
    its next factorization, at default options, whichever `Problem` the second call was given.

  Every `solve()` overload now throws `std::logic_error` ("a solve is in flight on this solver")
  when it is called from the solver's own callback, KKT hook, trace sink or model. It refuses before
  it changes anything: a solve whose callback catches the exception goes on as if the call had not
  been made, and one whose callback does not catch it ends as with any other exception from a
  callback. Stopping a solve through its stop token, and replacing the callback from inside a
  callback, work as before.

  `set_options` and `attach_trace` were already refused during the iterations. They are now refused
  during the whole solve, also while it reads the model's declaration (`bounds()`, the structures)
  and in the sink's `on_solve_end`. Before, options changed from `bounds()` were accepted: with
  another `common.infinite_bound` the running `IpmSolver` solve threw, and an `SqpSolver` solve went
  on under the new options.

  For a solve inside a solve use a second solver with a second `Problem`. A `Problem` serves one
  running solve at a time; a second solver on the same `Problem` is not refused and can still make
  the running solve fail or return a wrong result.
- **Changed: `set_options` and `attach_trace` called from a trace sink's `on_solve_end` now throw.**
  Both were accepted there before. They now throw `std::logic_error`, as during the rest of the
  solve, and if your sink does not catch it, the exception leaves `solve()` and you get no result.
  Call them after `solve()` has returned.
- **Fixed: `SolveResult::g` lost digits with a large row bound.** The engines work on
  `g(x) - bound`, and the value was formed again by adding the bound: for `1 <= g(x) <= 1e19` a
  solve that ended at `g(x) = 1` reported 0, and with a bound of 1e10 the error was 9e-8. Released
  versions up to v0.2.2 have this fault. `g` is now the model's own value at every `kOptimal` exit,
  also where another point was evaluated last, and on other exits wherever the returned `x` is the
  last point the engine evaluated; no model call is added. Other exits (an iteration limit or a stop
  after a rejected trial step, a best iterate returned) keep the former value where it is not. The
  same holds for `g` of the iteration event and of `best_iterate`, which is the result's `g` where
  the two are at the same `x`.

#### Models

- **Fixed: a solve no longer evaluates the derivatives at a point you did not give it to learn where
  their nonzeros are.** Both engines called `eval_jacobian` and `eval_hessian` once at the origin
  projected onto the variable bounds, before they looked at the start point, and the SQP engine
  called `eval_hessian` again each time feasibility restoration started. An `EvaluationError` thrown
  at that origin left `solve`, even where the start point could be evaluated. The positions now come
  from `jacobian_structure` and `hessian_structure` alone. A case that threw and now solves:
  `min x + y` subject to `1/x + 1/y = 1` from `(3, 1.5)`, whose callbacks are undefined at 0. The
  iterates of a problem that did not throw do not change. Its derivative callbacks are called fewer
  times by those evaluations, and `work.jacobian_evals` and `work.hessian_evals` are lower by as much
  (the Jacobian count is unchanged where the start point is that origin: its value was already
  reused). Under `SqpHessianMode::kLbfgsDamped`, `eval_hessian` is now never called, as its
  documentation says.

#### Interior point

- **Fixed: a solve could end `optimal` or `acceptable` at an infeasible point, or at a feasible
  point that is not stationary, right after it entered feasibility restoration.** A nested
  restoration phase (`advanced.restoration_mode` `kL1Nested`, the default) starts with auxiliary
  variables that absorb the constraint violation, so its first point has almost no violation of the
  phase's own constraints. If that point also passed the phase's own convergence test, the phase's
  verdict was returned as the verdict of the whole solve, with `convergence.feasibility` near 0
  while the shared `feasibility` and `stationarity` fields were NaN. Two wrong answers were
  possible:
  - an infeasible point. The complementarity the phase starts with is at least as large as the
    violation, so this needs a complementarity tolerance above the violation and a feasibility
    tolerance below it. For `optimal` these are `termination.complementarity_tol` (by default it
    follows `common.optimality_tol`) and `common.feasibility_tol`; for `acceptable`,
    `termination.acceptable_complementarity_tol` and the acceptable equality and inequality
    tolerances (or the convergence tolerance, where that is the larger). The phase's stationarity
    must pass its tolerance too. The smallest case found for `optimal` is: minimize `x^2/2` subject
    to `x^2 + 1e-3 <= 0` from `x = 0` with `optimality_tol = 1` and `feasibility_tol = 1e-6`, which
    ended `optimal` with a violation of 1e-3. The same program ended `acceptable` with
    `optimality_tol = 1e-6`, once the acceptable stationarity and complementarity tolerances were 1,
    the acceptable feasibility tolerances 1e-6 and `acceptable_iterations` 1. With the default
    tolerances the violation is within what each status allows: 1e-6 for `optimal`, 1e-4 for
    `acceptable`;
  - a point within the feasibility tolerance at which the objective is not stationary, because the
    phase's test does not contain the objective's gradient. This does not need unequal tolerances:
    it was seen with the optimality and feasibility tolerances both 1. The default tolerances do not
    exclude it; we have not observed it with them.

  Now a convergence verdict taken while the phase is active does not end the solve as `optimal` or
  `acceptable`. Such a solve goes on in the phase. It either returns to your problem and continues,
  or ends there: `infeasible`, `stalled`, at a limit, `diverging`, `numerical_error`, or
  `interrupted`. A callback or stop token that stops the solve at that point now ends it
  `interrupted`, where the false verdict used to win. One related gap remains with loose tolerances:
  the window of consecutive acceptable iterates also counts iterates of a restoration phase. See
  [known limitations](docs/known-limitations.md), "Interior-point restoration exits".

  If you use loose tolerances with the interior-point solver, re-run the solves that ended `optimal`
  or `acceptable` with NaN in `feasibility`, and those that ended `acceptable` with
  `returned_best_iterate` true and `counters.restoration_entries` above 0 (under
  `common.return_best` `kOnAnyNonOptimal` the false `acceptable` returned the best iterate, whose
  `feasibility` is finite).
- **Fixed: a solve could end `optimal` or `acceptable` at a point outside your variable bounds.**
  The solver moves every finite variable bound outward by `bound_relax_factor` (default 1e-8) times
  `max(1, |bound|)`, and its convergence test did not measure how far the point was outside the
  bound you declared. With the default options the violation could exceed `common.feasibility_tol`
  (1e-6) wherever a bound larger than 100 in magnitude was active: a variable bound of 1e8 was
  missed by 1. An infeasible problem could end `optimal` too (`x >= 1e8` with a row
  `x <= 1e8 - 0.5`).

  `optimal` now also needs the declared variable bounds within `common.feasibility_tol`, and
  `acceptable` needs them within `termination.acceptable_inequality_tol` (or `feasibility_tol`,
  where that is the larger). The best iterate of `common.return_best`, `best_iterate` and
  `kStopReturnBest` is ordered by the same violation. The next entry caps the move at that
  tolerance, so below `|bound|` about 1e10 the move alone no longer costs a solve its `optimal`;
  where a point fails this test alone, the message says by how much it violates a declared bound.
  `SolveResult::feasibility` always included this violation, so you can recognize an affected result
  of an earlier release: `feasibility` above `feasibility_tol` on an `optimal` solve. Solves whose
  finite bounds are all at most 99 in magnitude keep their iterates and results at the default
  tolerance and relaxation. The `feasibility` columns of the console, the trace and `history` and
  the `convergence` block keep their meaning, the constraint rows only.
- **Changed: `bound_relax_factor` moves no variable bound by more than `common.feasibility_tol`**
  (nor by more than 1e-4). This is a change of solve paths at default options for problems with
  `|bound|` above about 100. The solver moves every finite bound outward by the factor times
  `max(1, |bound|)`; without a cap it moved a bound of 1e8 by 1. Ipopt caps the same move at its
  `constr_viol_tol`. Such problems now converge to the bound you declared: `x` and `f` differ from
  earlier releases by what the old move was worth, iteration counts change, and some solves that
  converged end otherwise, or the reverse. Solves whose bounds are all smaller keep every bit at the
  default options.

  The cap also holds for a factor you set: a larger one moves no bound further. No option restores
  the uncapped move. With a feasibility tolerance below 1e-8 every bound moves by less than before,
  so `optimal` stays attainable there: the old move of 1e-8 alone would put a point outside such a
  tolerance.

  Where the cap is smaller than the spacing of the numbers at the bound (at the default tolerance
  from `|bound|` about 1e10 on) the bound moves by one such spacing, so equal bounds under
  `IpmFixedVariableTreatment::kRelaxBounds` always keep an interior. From `|bound|` about 1e9 on the
  numbers are too coarse for the default tolerances: a solve with an active bound usually ends
  `acceptable`, and from about 1e11 on `stalled` or at the iteration limit. Those solves used to end
  `optimal` at a point outside the bound.

  A problem whose bounds and rows leave no strictly feasible point can now end `stalled` where it
  ended `optimal`: the wide move used to give it an interior. An infeasible problem with bounds from
  about 1e7 on often runs to the iteration limit instead of ending `infeasible`.
- **Changed: with `objective_scale` other than 1, `optimal` and `acceptable` are also
  tested in your units.** The factor multiplies the stationarity and the complementarity that the
  tolerances are compared with, so a small factor could make a point far from any solution
  `optimal`: minimizing `x^2` from `x = 3` with a factor of 1e-7 ended `optimal` at `x = 3` after
  one iteration. The documentation already promised a check in your units; it ran only under
  `ipm.gradient_scaling`. Now an `optimal` solve also needs, in your units, stationarity at most 1,
  constraint violation at most 1e-4 and complementarity at most 1e-4 (Ipopt's bounds), and an
  `acceptable` one needs the `termination.acceptable_*_tol` tolerances in your units. With a factor
  below 1 the barrier parameter may go low enough for that, below a `barrier_min` you set. With a
  factor of 1 or more your `barrier_min` holds, now also under `ipm.gradient_scaling`, which
  lowered it at every factor.

  Who is affected: solves that set `objective_scale` to something other than 1, and solves under
  `ipm.gradient_scaling` that raise `barrier_min` to about `optimality_tol` or more. With factors
  below 1 they can take more iterations, and a solve that ended `optimal` or `acceptable` too early
  can now end at a better point or with another status. With any factor other than 1, tolerances
  looser than these bounds (for example `feasibility_tol` above 1e-4) no longer decide alone. The
  bounds are fixed and are not your tolerances. At small factors most `optimal` points pass them and
  still miss `optimality_tol` in your units (factors of 1e-7 and below: 191 of 200 random convex
  test problems by more than 10 times). To hold the result to a tolerance in your units, multiply
  `optimality_tol` by a factor below 1, and `termination.complementarity_tol` too where you set it.
  Where the point meets the tolerances of the scaled problem and one of these bounds refuses it, the
  message names the measure, its value and the bound.
  An `IpmPhase::kSolve` phase that solves the constraints does not carry the objective and is
  unchanged. Re-run solves that used a factor below 1 if you relied on their status.
- **Fixed (`advanced.watchdog`, off by default, on in the preset `soc_recovery_l1`): a result could
  describe two points.** When the watchdog gave up a trial and went back to its saved point, `x`
  and the multipliers were the saved point's, while `f`, `g`, `stationarity`, `feasibility` and
  `complementarity` were the trial's. A solve that ended in that iteration could be reported
  `optimal` without meeting its tolerances. Going back now takes effect after the exit test, so
  every number belongs to the returned `x`. Some such solves now end `acceptable` instead.
- **Fixed (`common.return_best` `kOnAnyNonOptimal`): an `acceptable` result's returned point meets
  the acceptable tolerances.** The best iterate is chosen by violation and objective alone, and
  could miss them. Where it does, the last iterate is returned.
- **Fixed: the interior-point solver could end `infeasible` at a point that meets your
  constraints.** Inside a restoration phase the solver judged a point by the size of `g(x) + s`,
  where `s` is the slack it keeps for a row `g(x) <= 0`. That size can stay above the tolerance at a
  point that satisfies the row: with row values near 1e10 one rounding step is already larger than
  the default tolerance, and with loose tolerances the slack may simply not have caught up. The
  solver now measures your constraints and variable bounds at the point it returns. When both hold
  within `common.feasibility_tol`, the solve ends `stalled` instead of `infeasible`, and the message
  says why. The iterates and the returned point are the same as before, except under a
  `common.return_best` mode, which applies to `stalled` as it does elsewhere. A problem that is
  infeasible by less than `feasibility_tol` can therefore end `stalled` too. A feasible problem can
  still end `infeasible` at a point that violates your constraints by more than the tolerance: the
  verdict is about that point's neighbourhood, and it is not certified (`infeasibility_certified` is
  false).
- **Fixed: a declared bound with one side could be read with the other side at about zero.** In a
  program compiled by clang with `-ffinite-math-only` (contained in `-ffast-math`), a `VariableBound`
  with only one side given could be read with the other side at about zero instead of unbounded. The
  solve then returned `optimal` with a wrong answer, or `infeasible` for a feasible problem. This
  concerns problems built from pieces, and so the interior-point engine.
  `AssemblyDeclaration::set_bounds` with both sides given was not affected in our runs; with GCC 15,
  and with clang without optimization, every such bound was right. The infinite default of
  `qp.trust_region_radius` had the same fault: an SQP solve could run with a limit on its steps that
  nobody set. What counts are the flags of your program, not those hven was built with. Observed with
  0.2.2; 0.2.0 and 0.2.1 have the same lines. **Until you have this release:**
  - compile the files that include hven with `-fno-finite-math-only` behind `-ffast-math`;
  - or give every bound both sides, `d.set_bounds(i, i, 0.0, hven::kInfinity)`, and write
    `options.qp.trust_region_radius = hven::kInfinity;` after the options are built. Do not write
    `std::numeric_limits<double>::infinity()`, which clang drops in your code too.
- **Fixed: the flags of a program could change which warm start `IpmSolver` accepts.** hven compared
  the bounds of two problems through `materialized_bound_digest`, an inline function of its headers.
  In a program compiled with `-ffinite-math-only` that also calls this function, the linker could use
  the program's copy for hven's calls too, and that copy can take an unbounded side for a bounded
  one: a warm start taken on `x >= 0` was accepted on `x <= 5`, and a saved one that fits was
  refused. Seen with a program compiled by GCC 15 with `-Os`, and with `-O2 -fno-inline`. hven now
  has a digest of its own with the same values, so saved warm starts stay valid.
  `dump_counters` and the JSON trace now have their own test for an absent counter for the same
  reason. A call that your program makes itself is not changed (item 37 of
  [known-limitations.md](docs/known-limitations.md)).
- **Fixed: when the model threw at the start point of an `IpmSolver`'s first solve, every later
  solve of that problem on that solver threw too** (`std::logic_error`, "called before analyze()"),
  although a solver stays valid after an exception. The next solve now runs as on a new solver, and
  `kkt_pattern_is_analyzed` no longer reports the unfinished analysis as done. The same held for the
  first solve after anything that makes the solver analyze again: a changed set of fixed variables
  or finite bounds, a changed `linear` option other than `linear.dense_policy`, another `Problem`.
  `SqpSolver` was not affected.
- **Fixed: a model evaluation that fails around feasibility restoration, or at a returned point, no
  longer escapes from `solve` or passes as a number.** An `EvaluationError` or a non-finite value
  there is counted in `evaluation_errors`, the value is reported NaN, and the status says why the
  solve stopped. Any other exception still propagates. A `IpmPhase::kSolve` phase no longer asks for
  the objective to return from restoration.
- **Fixed: an `EvaluationError` from a later evaluation of the start point left the solve.** After an
  iteration that takes no step, because every trial is rejected, the interior-point solver evaluates
  the start point again. A model that had answered there and failed at the later call (one with a
  state of its own) made `solve` throw, or, with a NaN, end with `kNonFiniteStart`. The failure is
  now counted in `evaluation_errors` and the solve ends `numerical_error` with `kNonFiniteIterate`.
  A failure up to the first iteration's evaluation of the start point is reported as before.
- **Fixed (experimental `ipm.gradient_scaling`): a scaling that cannot be evaluated at the start
  point is counted in `evaluation_errors` and named in its message.** The solve goes on without the
  scaling. A non-finite value there is treated like a thrown `EvaluationError`.
- **Fixed: the tiny-step rule no longer acts inside a proximal restoration phase**
  (`kProximalSwitch`). Two numerically insignificant steps in a row ask the solver to reduce the
  barrier parameter or, when it cannot, to stop. In a `IpmPhase::kSolve` phase with a line search
  on, a restoration phase could start between the second such step and that request, which could
  then stop the solve at the phase's first iterate.
- **Fixed: a step that was not taken left an entry in the filter.** When the inertia correction was
  exhausted or a refactorization left no numerics, the line search had already recorded its accept.
  The record is now taken back.
- **Changed: `common.return_best` and `best_iterate` also consider the point a phase ends on when
  its last allowed iteration leaves or, in a solve phase, enters restoration.** That point was never
  compared with the others, although it can be the best one.
- **Changed: with several phases and `common.return_best`, the next phase always starts at the
  point the previous one returned.** Before, a phase that ended as above could report its best
  iterate and hand on another point. The new start can have a larger violation at `x` than the old
  one: on inequality constraints the order of "best" reads the solver's own residual, which
  includes the slack variables. The next phase can take another path and end with another status,
  better or worse. Solves with one phase, and all solves with `return_best` off, keep their path.
- **Changed: `common.return_best`, `best_iterate` and `kStopReturnBest` also consider the point at
  which feasibility restoration was entered.** It is an ordinary iterate, but it was not compared,
  so a worse one could be returned. A solve that enters restoration in its first iteration now has
  a best iterate. No evaluation is added. With several phases this too can move the point the next
  phase starts at, with the consequences named in the entry above.
- **Changed: `common.return_best` and `best_iterate` also consider the iterate at which a work or
  time limit stops the solve** (`common.max_factorizations`, `common.time_limit_seconds`). It was
  not compared, so an earlier and worse iterate could be returned.
- **Changed: a solve whose last phase that ran is a feasibility phase
  (`IpmPhase::kSolve`) no longer shows a stationarity.** Such a phase tests feasibility and not
  optimality, but its `kOptimal` said "converged: optimality and feasibility tolerances met", also
  at points that are not stationary. The message, and that of `kAcceptable`, now says that
  optimality was not tested. `convergence.stationarity` was 0 (with variable bounds a small
  number formed from their multipliers), is NaN: not measured, as `stationarity` already was; so is
  `history[].stationarity_caller` on the phase's rows. In the trace event `ipm.phase.exit` of such a
  phase, `stationarity` is NaN for the same reason and `prim_obj` was 0, is NaN. Statuses, `x`, `f`
  and paths do not change. `phases = {kSolve}`, and `{kOptimize, kSolve}` where the first phase
  does not end `kOptimal`, are affected; the default `{kOptimize}` is not. In the second case the
  feasibility phase runs also after a `kAcceptable` end and decides the status and the point, which
  can be further from optimal: this is as before and now documented at `phases`.
- **Changed: a linear solve that the backend fails now throws `hven::BackendError`, not a plain
  `std::runtime_error`.** A failure of the backend inside a solve with a finished factorization
  (Pardiso's solve phase, or Accelerate's error report from it, for example when it cannot
  allocate its workspace) left `IpmSolver::solve` as `std::runtime_error`, against the contract in
  `hven/core/errors.h`; a failed analysis and a failed dense solve already threw `BackendError`.
  The type is now `BackendError` there too, for `SqpSolver::solve` and for
  `linear::SymmetricFactor` and its shared handles as well. `BackendError` derives from
  `std::runtime_error` and the text is unchanged, so code that catches `std::runtime_error` still
  works; code that catches `hven::Error` now sees this failure as well. `last_result()` holds the
  interrupted solve, as after every exception. No solve that returned before is affected.
- **Fixed: two reporting errors of `common.return_best`, and of a callback that returns
  `CallbackAction::kStopReturnBest`, after a restoration phase.** The callback action reaches the
  first one with every option at its default. When a phase
  had returned to the original problem before the solve ended, the result's `convergence` fields
  could describe another iterate than the best one that was returned (or read past the end of the
  iteration history). They are now the best iterate's whenever the best iterate is returned. And a
  solve whose last allowed iteration left restoration set `returned_best_iterate` although it
  returned the point restoration had reached. It now returns the best iterate, as at every other
  limit, and `f` and the `convergence` fields describe it. The option is off by default.

  The same two corrections reach some solves that never enter restoration: in a
  `IpmPhase::kSolve` phase with the watchdog and a restoration mode on, a feasibility stall
  detected inside an open watchdog window also drops an iterate from the history. After it the
  `convergence` fields could describe the wrong iterate, and when it happened in the last allowed
  iteration `returned_best_iterate` was claimed for a point that was not the best one.
- **Fixed: a solve that reached its iteration limit just as feasibility restoration returned
  reported another point's numbers.** `f` was the restoration problem's, the `convergence` fields
  came from an earlier iterate, and the shared `feasibility` and `stationarity` were NaN. Every
  number, the message and the phase-exit trace event now describe the returned `x`. An optimize
  phase evaluates the objective and its gradient there once more; if that fails, `stationarity` is
  NaN and the failure is counted in `evaluation_errors`. A solve phase that enters restoration in
  its last allowed iteration is corrected in the same way, without another evaluation.
- **Fixed: the history and trace record of the iteration that enters a nested restoration phase held
  the restoration problem's numbers.** `stationarity`, `feasibility`, `complementarity` (also in
  your units) and the multiplier norms of that record were taken after the entry, although the
  record is not marked `recovering` and its point is one of your problem. They are now the ones
  measured at the point, as the iteration callback already showed them. The same holds for a record
  inside the phase whose iteration re-centred the phase's auxiliary variables: it showed the next
  record's numbers. When the entry is made in the last allowed iteration, the result's `convergence`
  fields describe the returned `x` instead of the restoration problem. No solve we tried with the
  default tolerances changed its path. With loose acceptable tolerances or low divergence thresholds
  the status can change: the entering iterate now counts by your problem's residuals in the window
  of consecutive acceptable or diverging iterates.
- **Fixed: the result of a solve that ends at a point whose evaluation failed** (`stop_reason`
  `kNonFiniteStart` or `kNonFiniteIterate`, no best iterate returned). The solve returned that point
  with zero multipliers, but `g` of a one-sided row was its value less its slack, `convergence`
  described the multipliers it had just cleared, and a single value that was not finite left
  `stationarity`, `feasibility` and `complementarity` all NaN. All of them now describe the returned
  `x` with zero multipliers, and are NaN only where a value they are formed from was not finite, or
  where the evaluation threw. Where that happened inside a feasibility restoration, `convergence`
  and the last history row no longer show the constraint residual of the point before. `warm_start`
  of such a solve leaves out its `hven.ipm.polish.v1` extension where the rows are not finite: the
  next solve refused it with `std::invalid_argument`, and starts from the point now. Statuses, `x`
  and paths do not change.
- **Fixed: the documentation of the interior-point option `max_restoration_entries`.** It was
  described as a cap on the feasibility restorations of a phase. Since 0.2.1 that is not so by
  default: a restoration that returned does not count, so 0 refuses restoration and every other
  value gives the same solve, which only the iteration limit bounds. The option's text says so now,
  and the message of a solve that stops because restoration was refused no longer speaks of a spent
  budget. It is still a cap for `restoration_mode` `kProximalSwitch` and with
  `ipm.line_search_alpha_min` off. No solve changes.
- **Documented: `-ffinite-math-only` is not supported in any translation unit linked into the same
  program as hven**, also not in one that does not include hven
  ([getting-started.md](docs/getting-started.md), item 37 of
  [known-limitations.md](docs/known-limitations.md)). The repaired defaults are a defence, not a
  promise.

#### SQP

- **Changed: the SQP's `optimal` tests price times distance at a bound too.** The test read a
  bound multiplier for its sign only, so a variable within `common.feasibility_tol` of a side
  passed at any price: `min -1e7 x, 0 <= x <= 1e-6` ended `optimal` at its start, a loss of 10,
  and a feasible problem with a steep constraint beside a bound could end `infeasible`. Now, for
  each variable within `common.feasibility_tol` of the side its multiplier pays for, the
  multiplier times the distance to that side must be at most `common.optimality_tol`, in your
  units too. A multiplier that pays for a side the variable is not near counts in full as
  stationarity, as before, and is not multiplied by the distance. `acceptable` and `infeasible`
  use the same term, and `SqpResult::convergence.complementarity` and the trace's
  `complementarity` include it (the former is NaN where the gradient at the returned point could
  not be measured and a variable is near a bound but not on it). In 0.2.0 to 0.2.2 a failed solve
  could also end `acceptable` with such a product far above
  `termination.acceptable_complementarity_tol`, also with the tolerances at their defaults; on an
  unscaled solve `acceptable` now reads the products at the returned `x` and `z`.
    Where that term is all that keeps a point from passing, a step onto a bound that is within the
    no-motion tolerance is now taken instead of being replaced by a zero step.
    Where only that term keeps a point from passing, the solver first tries the point with those
    variables moved onto their bounds, at the cost of one evaluation; if it ends there, the returned
    `x` differs from the point the iteration held by at most `feasibility_tol` in each moved
    variable (read in the solve's units or in yours), a warm start can report 0 iterations with another `x`
    than the one given, and the message says so.
  - *For you:* some solves take more iterations or end at another point, and a solve that ended
    `optimal` at its start can now move. Where the objective is too coarse to show the gain, a
    solve can end `stalled` or at a limit where it ended `optimal`. A problem without variable
    bounds is unaffected unless the solve enters the elastic tier or restoration, whose slacks are
    bounded variables. In the elastic tier, a zero step at a point that already passes the
    convergence test is now taken instead of requesting restoration. A failed solve that ended
    `acceptable` can now keep the status it failed with.
- **Fixed: the bound multipliers are formed at the returned row multipliers.** Small negative
  inequality multipliers are set to zero before they are returned, and `z` was formed before that,
  so the returned `x`, `lambda` and `z` (and `best_iterate`'s) could miss the tolerance their status claims, or an exact
  solution was lowered to `acceptable` or `stalled`. `z` is now formed again, at no evaluation,
  and a solve without scaling can now say `optimal` where it said `acceptable`. Nothing changes
  where no multiplier was set to zero.
- **Fixed: with column scaling, `best_iterate` could hold a bound multiplier where the result held
  none.** The solver's own activity tolerance, taken in your units, is `feasibility_tol` times the
  column's factor, and a variable within it kept a price in `best_iterate` (and in the iteration
  events) although it is off its bound for you. There `z` now follows your bounds and your
  tolerance alone, as the result's does.
- **Fixed: on a scaled SQP solve the best iterate was chosen by the solver's scaled violation.**
  The order behind `common.return_best`, `best_iterate` and `kStopReturnBest` compared, within
  `feasibility_tol`, the violation in the solver's units, so with row or column scaling it could
  keep a point that violates your constraints by more than your tolerance although a feasible one
  had been seen. It now compares the violation of the rows and bounds in your units. Which point is
  returned or recorded can change on a scaled solve, and with it what is read at that point. A
  solve without scaling is unchanged.
- **Fixed: `kAcceptable` without scaling reads the returned point.** The label now also requires the
  stationarity of the returned `x`, multipliers and `z` to be inside the tier; a failed restoration
  could return bound multipliers that miss it.
- **Changed: no `kInfeasible` after a feasible point.** Once a solve has evaluated your constraints
  at a point where every constraint and bound holds to within `feasibility_tol` in your units (the
  start point, an iterate, or a point that was tried and rejected, in the main iteration or inside
  feasibility restoration), a later restoration that ends at a point that still violates the
  constraints no longer ends the solve `kInfeasible`. It ends `kStalled` with stop reason `kNone`,
  `infeasibility_certified` is false, `infeasibility_second_order` is `kNotRun`, and the message
  says that feasible points were evaluated. If the feasible point is an iterate of that restoration,
  and the objective, its gradient and the constraint Jacobian are finite there, the solve can go on
  from it instead (see the entry on better points among restoration's iterates). The returned point
  follows the ordinary rules of a failed restoration and of `kStalled`, so it need not be feasible;
  with `common.return_best` set, `best_iterate` has the best iterate of the main iteration
  (docs/statuses.md). A point does not count if your constraint function threw there or gave a value
  that is not finite for a constraint that has a bound. A point whose constraints and bounds hold
  counts also where the objective is not finite, and where the objective's gradient or the
  constraint Jacobian is not finite or its evaluation throws. A point that does not count does
  not keep the solve from ending `kInfeasible`, certified or not.
  Versions 0.2.0 to 0.2.2 have no such rule: they can end `kInfeasible`, with
  `infeasibility_certified` true, after a feasible point.
- **Fixed: a crash on finite data whose equality rows overflow.** With linearly dependent equality
  rows, the right-hand side of the rows the solver sets aside is projected onto the rows it keeps.
  Where that right-hand side was too large for a double, the projection was refused and its missing
  answer was read all the same. The refusal is now respected: the solver goes on with all rows.
- **Changed: an exception inside a QP subproblem solve is a failed subproblem, not the end of
  `solve()`.** The code that solves a QP subproblem, sets redundant equality rows aside or builds
  the quasi-Newton form throws when it refuses its input or cannot continue. That exception left
  `SqpSolver::solve` as if you had passed something wrong. It is now answered as a numerical failure
  of that inner solve: the solver takes the route such a failure always took (a retry, the relaxed
  subproblem, feasibility restoration, or the end of the solve with `kNumericalError`), and the
  engine concerned starts its next solve from nothing. `message` says how many inner solves ended
  this way, where the first one was, and its text; they have no counter of their own, and the work
  such a call did before it stopped is not in the counters. What your own code throws still reaches
  you unchanged, the trace sink's exceptions included, and so do a `BackendError` that leaves a QP
  engine, `std::bad_alloc` and the error of a QP dump file that cannot be written. The work in
  `last_result()` after an exception is not complete either: the factorizations, analyses and
  iterations of the subproblem that was interrupted are missing from it, as before this change. A
  `BackendError` from the search for redundant equality rows, or from the solves behind their
  multipliers and right-hand sides, used to be taken for "no redundant rows found" or for a refused
  solve; it reaches you now too. A matrix that the backend refuses for its numbers is still such a
  refusal, and the solve goes on with all rows. Such a matrix inside a QP subproblem could leave
  `solve()` as a `BackendError`; the subproblem counts as failed now, as after the exceptions above.
- **Changed: the SQP's iteration-limit message names the iterations spent in feasibility
  restoration.** `max_iterations` counts them, `iterations` does not, so a solve could report 38
  iterations and a limit of 100 without a word on the difference. The message now reads
  `iteration limit reached (max_iterations = 100: 38 main iterations and 62 in restoration)`. A
  solve without restoration iterations keeps the old text.
- **Changed: the messages of a failed QP subproblem and of a QP subproblem stopped at its
  minor-iteration cap say "no retry was left".** They read "the QP subproblem failed and its retry
  budget was spent" and "the QP subproblem reached its minor-iteration cap and its retry budget was
  spent", also where retries were left in number but none applied. Only the text changes.
- **Changed: the console line for an elastic ladder that gives no usable step.** It read `elastic
  ladder exhausted after 6 rungs` and now reads `elastic ladder without a usable step, 6 rungs above
  the first`. The number always was that of the rungs above the first, and the line never said
  whether the penalty was at its last value. The trace's keys, `elastic_exhausted` and
  `ladder.exhausted`, are as they were; the schema now says what the second means.
- **Fixed: an `EvaluationError` the model throws during feasibility restoration no longer leaves
  `solve()`.** It escaped when the model could not be evaluated where a restoration phase starts:
  at the phase's first evaluation, and at a start moved onto the variable bounds. Each of them now
  does what a non-finite value there does, and the solve returns with an honest status. Only `EvaluationError` is contained; any other exception still
  propagates unchanged.
- **Fixed: examining the equality rows could lose a few bytes of memory with the MKL backend.**
  `SqpSolver` examines the equality rows for dependence (`advanced.equality_basis`, on by
  default). When only one of them had entries in the free variables, or when the problem's only
  equality row was dropped, that factorized a 1 x 1 matrix with the sparse backend, and each such
  analysis left a few bytes allocated. Such a matrix now goes to the dense
  factorization. No result changes. For these problems `backend_symbolic_analyses` is smaller, and
  with Apple Accelerate so is `equality_basis.gram_perturbation_unobserved`.
- **Fixed: a scaled solve whose final measurement fails keeps its answer.** A scaled solve
  measures the point it returns once more, in your units. A model that threw `EvaluationError`
  there escaped `solve()`, and with column scaling (on by default for badly scaled problems)
  `last_result()` held the start point instead of the answer; a model that returned a non-finite
  value there gave `kOptimal` with NaN residuals. Such a solve now returns the iterate it had
  reached with its multipliers (whatever `common.return_best` says), NaN for the diagnostics it
  could not measure, and one count in `evaluation_errors`. The status changes only if it rests on
  what failed: `kOptimal` becomes `kNumericalError` with stop reason `kNonFiniteIterate`;
  `kInfeasible` does so where the constraints or their Jacobian failed, and stays where only the
  objective or its gradient did, with `f` or `stationarity` NaN; a solve that would have been
  labelled `kAcceptable` keeps the status, the stop reason and the best iterate it had before the
  label; any other status stays. The message names the failed measurement. What has failed at a
  point is not asked for again. Any other exception thrown there still propagates, and
  `last_result()` holds what the solve had reached.
- **Changed: on a scaled SQP solve `f` is the objective exactly as your model returned it** in the
  final measurement. It was multiplied by the objective scale and divided by it again, which could
  change the last digit when that scale is not 1.
- **Changed: a restoration that finds the problem locally infeasible at a point where only the
  objective or its gradient cannot be evaluated ends `kInfeasible`**, with `f` (or the
  stationarity) NaN, as the interior-point engine does. It ended `kNumericalError` /
  `kRestorationNonFinite` before, at the point restoration was entered from with zero multipliers.
  The result is the restored point with its multipliers, also under
  `common.return_best = kOnAnyNonOptimal`, which returned the best iterate for the old status.
  Such an entry now counts in `restoration_entries`, writes the `restoration_*` record
  (`restoration_f_out` is NaN where the objective is missing), and its trace message
  `restoration_exited` reads `locally_infeasible` with the violation. `kRestorationNonFinite`
  stays the end where the constraints or their Jacobian are not finite, and where the objective is
  missing at a point the solve would have gone on from.
- **Fixed: an exit that clears `lambda` clears `z` too.** A restoration that ended where the model
  is not finite (`kRestorationNonFinite`) returned the bound multipliers that belong to the
  discarded row multipliers; `z` is now zero there, in the warm starts as well. With column scaling
  a solve that ended at a point that is not finite (`kNonFiniteStart`, `kNonFiniteIterate`)
  returned `lambda` zero and, at an active bound, a `z` measured again for that `lambda`; it too is
  now zero, in the result and in the warm starts.
- **Changed: a scaled solve that ends with its multipliers cleared** (`kRestorationNonFinite`, or a
  subproblem that is not finite) reports `stationarity` and `complementarity` as NaN (not
  measured), as an unscaled solve already did. It reported numbers for multipliers of zero. Status,
  point, objective and feasibility are unchanged.
- **Fixed: no subproblem is solved at a point whose objective is NaN.** Where the solve moved an
  iterate that was outside its bounds by rounding back onto them and the objective was NaN there,
  the next subproblem was built with a zero gradient and empty Jacobians. The solve now stops at
  that point or steps back from it, as after a thrown `EvaluationError`.
- **Fixed: a restoration that ends at a point where the model returns a non-finite value counts
  that evaluation in `evaluation_errors`**, as a thrown `EvaluationError` there already did.
- **Fixed: `evaluation_errors` counts a failed trial evaluation the same whether the model threw
  or returned a non-finite value.** Not counted before: a non-finite value at a point offered as a
  restoration start, where a restoration phase was to restart, at the lower point the second-order
  check hands over, and at the acceptable label's read on a scaled solve; and either kind of
  failure in the derivatives of a rejected trial (offered as a restoration start, or read under
  `advanced.lbfgs_update_on_reject`). `solver/solve_result.h` now says what is counted and what is
  not. No status, point or other counter changes.
- **Fixed: the second-order check of a restored point no longer swallows a model's own exceptions.**
  An exception of any type out of the model during the check was read as a failed evaluation. Only
  `EvaluationError` is now; any other exception propagates out of `solve()` unchanged, as from
  every other evaluation, and `last_result()` includes the work the check had done.
- **Changed: a restoration phase that starts again at a lower point starts with a smaller radius.**
  When the second-order check refutes the point where a restoration phase ended, it hands over a
  point nearby with a lower violation, and the phase starts again there. It started with the same
  radius as before and could walk back to the refuted point each time, until the restarts were
  spent and the solve ended `kInfeasible` with `kRestorationSecondOrderRefuted`. The radius is now
  at most half the distance between the two points, or `trust_region_min` if that is larger. The
  first step can then not go back; a later one still can. A solve whose restoration does not start
  again in this way is unchanged. One that does can end at another point than before, or with
  another status.
- **Changed: a restoration phase that ends at a point its own second-order check refutes no longer
  reports `kInfeasible`.** The check has then found a point of lower violation nearby, so the
  returned point is no evidence that the problem is infeasible, and a feasible problem could end so.
  Such a solve now ends as every other failed restoration does, `kNumericalError`, with the same
  stop reason as before, `kRestorationSecondOrderRefuted`; or, if the slope there is also not small
  against the violation that is left, or the violation may be rounding, with `kRestorationNoClaim`,
  and it can then end `kAcceptable`. With the first reason the message says what the check found and
  no longer contains the word "infeasible"; the trace's `restoration_exited` line says `failed`
  instead of `locally_infeasible`. The point, the multipliers and the counters are the same,
  `infeasibility_certified` stays false and `infeasibility_second_order` stays `kRefuted`, but is
  `kNotRun` with `kRestorationNoClaim`. Code that
  looks for this end under `kInfeasible` must look at the stop reason. With
  `common.return_best = kOnAnyNonOptimal` the solve now returns its best iterate, which it does for
  `kNumericalError` and not for `kInfeasible`.
- **Changed: with exact second derivatives, the second-order check of a restored point also follows
  curved paths.** Where a constraint is nearly flat at the end point and bends towards feasibility
  farther away, the violation can fall along a curve and along no straight line. The check looked
  along straight lines only, and such a solve could end `kInfeasible`, with
  `infeasibility_certified` true in some cases, although the problem had a feasible point. Now,
  where the check could not decide, it computes for each direction it found a curved path that keeps
  the constraints at their kink, and evaluates the violation on it. A fall larger than an allowance
  for rounding refutes the point, and the restoration phase goes on from the lower point. **This
  changes results of the solver as released: exact second derivatives are the default, and no option
  has to be set.** A solve that ended `kInfeasible` can now end `kOptimal`, but also
  `kNumericalError`, `kStalled` or at a limit; some ends labelled `kAcceptable`, of problems whose
  constraints nearly cancel, are failures now. Where a constraint has no value beyond some point, a
  solve can now end `kNumericalError` where it ended `kInfeasible` before; the last good point is
  returned. A check that decides without the curved path does the same work as before; one that
  tries it evaluates the second derivatives of each constraint and a few constraint values more, and
  its factorizations count. With quasi-Newton second derivatives nothing changes. The rule for steps
  that leave constraints open, which holds with the active-set QP kernel only (below), and this check
  are released together.
- **Fixed: a point moved onto its variable bounds is measured there.** Where the Hessian or a
  Jacobian is not finite at an iterate that is outside its bounds by rounding only, the solve moves
  the iterate onto them. It then went on with the residuals of the point before the move. If the
  model changes fast just outside the bound, a solve could end `kOptimal` at an infeasible point
  (through the first-order test that is used where the Hessian is not finite) or `kAcceptable` at a
  point that is not stationary; and `z`, `f`, `convergence` and the warm starts of a solve that
  ended in that iteration were those of the point before. All of them now describe the returned
  point, and so does that iteration's record. A Lagrangian gradient that overflows at the moved
  point ends the solve as not finite.
- **Changed: with column scaling, a solve that ends at a point where the model is not finite reports
  `f`** where the objective was evaluated there, as every other solve does. It was NaN.
- **Fixed: the SQP engine reports `f` as NaN where the objective is infinite at the start point**,
  under every scaling, as documented: an infinite value was not evaluated. Without column scaling
  `f` was the infinity.
- **Fixed: `kOptimal` and `kAcceptable` hold at the multipliers that are returned.** The result's
  negative inequality multipliers are set to zero after the convergence test. The test bounds what
  each contributes to the stationarity; several rows that share a variable could together leave it
  above `optimality_tol` at a solve labelled `optimal` (by a factor of 47.5 with 50 such rows), with
  the default options. Such a solve now ends `kAcceptable` if the point is inside the acceptable
  tier at the returned multipliers and `kStalled` otherwise, with stop reason `kNone` and a message
  that says so. The point, the multipliers and the counters are unchanged; it is the converged
  point also under `common.return_best = kOnAnyNonOptimal`. The label a failed solve gets at an
  acceptable point is held to the returned multipliers as well.
- **Documented: how far the negative multipliers set to zero can move the stationarity.** It is
  their largest size times the largest column sum of |J| over the rows concerned; the bound stated
  before was right for one row only. The two counters of that step are not always zero under the
  default `qp_mode`.
- **Fixed: a solve could end `kInfeasible` with stop reason `kNone` although a constraint had been
  left out of the verdict.** When some equality constraints depend on the others, the solver sets
  them aside, and feasibility restoration works on the rest. The verdict was then given for the
  rest: a constraint that was set aside had the multiplier 0 whatever its violation, and
  `infeasibility_second_order` could read `kPassed`. A feasible problem could end so:
  `x - 2 = 0`, `2x - 4 = 0`, `2x - x^2 <= 0` from -3 was reported infeasible at 0, and now ends at
  its solution 2.

  Restoration now goes on over every constraint where one that was set aside is violated by more
  than `2 * feasibility_tol`. The verdict is tested on all constraints, in your units, just before
  it is given; where it does not hold, the solve ends `kNumericalError` with
  `kRestorationNoClaim`, and the message says what was missing. The second-order check speaks of
  all constraints too, and so do the multipliers from which `infeasibility_certified` is proved.
  Where the check without the constraints set aside finds a point whose total violation over all
  constraints is strictly lower, restoration goes on from that point, also where the point it
  leaves is a local minimum of the violation. It does so once per restoration entry, and the step
  counts against `advanced.max_restoration_escapes`.

  Three kinds of solves can end otherwise than before. Solves with dependent equality constraints
  can take another path in restoration. With column scaling, the slope of the violation is judged
  in your units, by the rule of `kOptimal`; before, it was judged in the scaled variables, and some
  points no longer pass. And with the experimental `sqp.restoration_proximity > 0`, a point ends
  `kNumericalError` with `kRestorationNoClaim` where the slope of the violation is above the
  tolerance, or where it is within it but the bound multipliers found do not fit it. It was
  `kInfeasible`.
- **Fixed: a feasible problem with a constraint in a small unit could end `kInfeasible` with stop
  reason `kNone`.** Feasibility restoration ended where the slope of the total violation was below
  `common.optimality_tol`, whatever the violation was. `5e-7 x = 3e-6` with `x >= 0` from 0 and no
  objective was reported infeasible beside the bound, with an uncertified verdict and
  `infeasibility_second_order` at `kPassed`; it now ends `kOptimal`. (With an objective such a
  problem can still end as a failed restoration, at a point within the tolerance: `x` itself as the
  objective and a first trust radius of 0.1 give `kRestorationRefused` with exact second
  derivatives.) Two constraints with entries near 1e7 whose slopes almost cancel could end the same
  way. The slope must now also be small against the violation that is left: what it could take off
  within `max(1, |x_j|)` of each variable, or up to its bound, with the rounding of the slope added,
  is at most one millionth of the violation beyond `common.feasibility_tol`. Until then restoration
  goes on, and it may find a feasible point. If it gets no further, the solve ends as a failed
  restoration: as `kNumericalError` with `kRestorationNoClaim`, or before that with another stop
  reason, `kStalled` where a subproblem comes up again, or at a limit. `docs/statuses.md` lists
  these ends, and says what the verdict means now and where it can still be wrong or missing. The
  second-order check is asked before the slope is compared with the violation.

  **The price:** some correct verdicts are lost, certified ones among them. Expect this above all
  where some point misses the constraints by less than about ten times `feasibility_tol`, and more
  often with large variables: such a solve often ends `kNumericalError` with `kRestorationNoClaim`,
  or `kAcceptable`. The verdict is then withheld, not wrong. Where a variable is large, where the
  violation is little more than the tolerance, or where the gradients of the violated constraints
  vanish at the point, a problem without a feasible point can end as a failed restoration. A solve
  that ended with a wrong `kInfeasible` can now run to its iteration limit. And a restoration that
  goes on because of this comparison leaves a point at which the second-order check could have found
  a way down. It can then fail, stall or run to the iteration limit, or reach the constraints at
  another point, from which the main iteration does not get on. A solve that ended `kOptimal` can
  then end `kNumericalError`, `kStalled`, `kAcceptable` or at its iteration limit; none of these
  says that the problem is infeasible. This concerns every QP engine, the default one included.
- **Fixed: a constraint that is violated only by its own rounding could end a solve `kInfeasible`.** A
  square written out, `x^2 - 2*a*x + a^2 <= 0` with `a` near 1e5, can be evaluated above
  `common.feasibility_tol` at `x = a`, where its slope is zero. With exact second derivatives the
  rounding of the terms is now allowed for before that verdict, at the cost of one Hessian of the
  constraints; the solve then ends `kNumericalError` with `kRestorationNoClaim`, or `kAcceptable` if
  the point is within the acceptable tolerances, and the message names rounding as the reason. The
  allowance is derived for the case that every constraint with a nonzero multiplier, times the sign of
  the multiplier, is convex and at most quadratic; for others it is an estimate. With a quasi-Newton
  Hessian nothing changes. Where the exact second derivatives cannot be evaluated or are not finite,
  no verdict is given: the solve ends `numerical_error` with stop reason `evaluation_failure`. Correct
  verdicts can be lost where the violation is within that rounding, for instance where such a row is written out
  with a large coefficient far from zero.
- **Fixed: restoration could pass over a better point among its iterates.** It went on or ended with
  its last one. A feasible iterate is now where the solve goes on, so a solve that ended `kStalled`
  or `kInfeasible` beside such a point can now be solved.
- **Changed: a restoration that ends without a verdict returns the best of its iterates**, with the
  multipliers it had there: the least `result.feasibility`, the largest violation in your units. It
  returned its last one. All its iterates count, also those before it went on over every constraint,
  and every constraint does, also an equality set aside as dependent. If none is better than the point restoration began at, that one is returned
  with its own multipliers, as before. The same holds where restoration ends at a point at which the
  model is not finite; the point it began at was returned there. If you stop the solve inside
  restoration, that point is still returned. On a scaled solve the comparison with it no longer reads
  the scaled violation. The status and the stop reason are chosen as before, except that a returned
  point within the acceptable tolerances gives `kAcceptable`.
- **Changed: the message of an uncertified `kInfeasible` that states a distance.** It now says what
  the distance belongs to: "every solution of these linearized constraints within the bounds moves
  at least one variable by more than M from the returned point, in a direction in which it has no
  bound". It read "every such solution moves ...". What is proved has not changed.
- **Changed: `kInfeasible` no longer comes with stop reason `kSubproblemFailure`.** An infeasible QP
  subproblem that ends the solve ends it as the failed subproblem it is, `kNumericalError`. No solve
  is known that reached the old pair.
- **Changed: `infeasibility_certified` is true only after a proof.** It now means that the
  constraints linearized at the returned point have no solution within the variable bounds, whatever
  the length of the step, proved in exact arithmetic from the constraint values and the Jacobian as
  they were evaluated. Before, it meant that the restoration phase had converged at an infeasible
  point, with a slope of the violation below `common.optimality_tol`; a feasible problem with a
  small slope could get it. **A solve that returned true before can return false now**, also on a
  problem that is infeasible, above all when variables have no bounds; code that reads false as "no
  local infeasibility found" must read the status and the stop reason instead. This change alone
  does not move the status: a solve that stops where the slope is small, and small against the
  violation too (the entry above on a constraint in a small unit), still ends `kInfeasible`, also on
  a feasible problem, and `infeasibility_second_order` keeps its value there. The flag proves the
  problem itself infeasible only for affine equality and convex inequality constraints, and only if
  the values and derivatives of the caller's functions are exact.
- **Added: a proved distance in the message of an uncertified `kInfeasible`.** Where it can be
  proved, the message says that every solution of the linearized constraints within the variable
  bounds moves at least one variable by more than a stated distance, in a direction in which it has
  no bound.
- **Changed: the message of a `kInfeasible` with stop reason `kNone` says what it leaves open.**
  With `infeasibility_certified` true it adds that, if the constraints are nonlinear, the problem
  may still have a feasible point and another start point may find it: the proof is one about the
  constraints linearized at the returned point. Without the flag it adds that the problem may still
  have a feasible point. Only the text changes, not the flag, the status or the stop reason; both
  messages still begin with "locally infeasible (certified:" or "locally infeasible (uncertified:".
- **Documented: what "infeasible" and `infeasibility_certified` prove.** `docs/statuses.md` defines
  "locally infeasible" (the point is stationary for the constraint violation within a tolerance; a
  local minimum of the violation is not claimed) and states when the flag is a proof about the
  problem itself: when all constraints are affine, or the equality constraints are affine and the
  inequality constraints convex, and the values and derivatives of your functions are exact. The
  guide for SNOPT users said that every restoration that ends at a stationary point still
  infeasible sets the flag; it does not.
- **Fixed (the active-set QP
  kernel, `sqp.active_set_kernel`): the code that reads the
  kernel's answers compares with flushing of subnormal numbers off.** In a program that has the
  processor read subnormal numbers as 0 (on x86-64 the mode denormals-are-zero, on arm64
  flush-to-zero), a number below about 2.2e-308 was taken for 0 there; for instance the bounds
  [0, 4.9e-324] were read as equal, and a Hessian entry of -4.9e-324 as convex. The caller's mode
  comes back after each call. What was flushed before the call stays lost.
- **With the active-set QP kernel only: a subproblem step that leaves constraints open must bring
  them closer; otherwise feasibility restoration begins.** The walk and the interior-point and
  semismooth modes keep the former rule. Where the linearized constraints cannot be met
  within the trust region, the solver relaxes them, with a rising weight on their violation. Under
  the former rule the step that comes out is taken also when it only promises a lower objective, and
  an infeasible problem whose objective has no lower limit can go on so until the iteration limit:
  `min -x` with the constraint `1 <= 0` ends `kIterationLimit` on the walk. Where the kernel solves
  the subproblems, and in the restoration phase of such a solve, the step has to lower the
  linearized violation (the sum over the constraints) by more than a millionth of it, whatever the
  unit of a constraint; with a trust radius `r` below 1, by more than `r` millionths. That problem
  then ends `kInfeasible`, certified, after one iteration. At a point that already meets
  `common.feasibility_tol`, the promise of a lower objective is still enough. The millionth was
  found by measuring and is not a published constant. A feasible problem can end `kInfeasible` where
  the step found lowers the linearized violation by no more than that share, although the violation
  itself can still fall. Where the subproblem carries only some of the dependent equality
  constraints, the linearized violation that a step has to lower is read over all of them. The
  step is the best one for the constraints carried, not for all: where restoration begins for this
  reason, it is not proved that no step could have lowered the violation by more than that share.
- **With the active-set QP kernel only: the trust radius also grows on a fall of the violation, and
  restoration hands its radius back.** A step accepted for feasibility with the radius active used
  to widen it only where the objective reached three quarters of the fall predicted for it, which
  says nothing about the constraints, and a solve could keep a small radius until the iteration
  limit. Now such a step also widens it when it meets the linearized constraints of its subproblem;
  a step that still misses some does so when the linearization promised a fall of the violation and
  the violation fell by at least three quarters of it (an empirical value). A corrected step and a
  failed subproblem's own step are judged as before. A relaxed subproblem that ends with a small
  positive slack, within the tolerance, counts as meeting the constraints; part of what the rule
  gains comes from there. After a feasibility restoration the solve goes on with the radius the
  phase ended with, at least 1e-4 and within `trust_region_min` and `trust_region_max`, instead of a
  tenth of `trust_region_initial`. More solves end `kOptimal` than before, but some that did no
  longer do: they can end at a limit, `kNumericalError` or `kInfeasible`, also on a feasible problem
  and with `infeasibility_certified` true, which speaks of the constraints linearized at the point
  returned.
- **Changed: with dependent equality constraints, feasibility restoration can begin earlier.**
  Where the equality constraints are linearly dependent, the subproblem carries only some of them.
  A step that the globalization refuses because it does not lower the violation enough begins
  restoration at once if no smaller step could do better (`advanced.elastic_funnel_restoration`).
  With dependent equality constraints this was never asked, and the trust region shrank to its
  lower limit first. Now the violation that the step leaves in the linearized constraints is read
  over all of them. That is evidence, not proof: the step has the least violation of the
  constraints that the subproblem carries, not of all. Some solves with dependent equality
  constraints therefore take other steps; no status changed in our tests.
- **Changed: `h_lin` in the iteration record and the trace has a value also with dependent
  equality constraints.** This changes what the released solver records, on every setting. `h_lin`
  is the violation that the step leaves in the linearized constraints. It was `null` where the
  subproblem carried only some of the dependent equality constraints. It is now read over all
  constraints, in your units, and is `null` only for a step that is not finite.
- **Fixed: `SqpSolver` checked or recorded a warm start's structure with a call to your model.** A
  solve that ended before its first subproblem called `eval_hessian` once more for the exported
  warm start, and a warm-started solve evaluated your model at its `x0` argument, which a warm
  solve otherwise ignores, to check the incoming one. An `EvaluationError` at either left
  `solve()`. Both now use the positions you declare. Only where those differ from the warm start's
  and there are equality rows (`equality_basis`) are the values and the Jacobians evaluated, at the
  point the solve starts from. A warm-started solve that computes row factors (`row_scaling`, or
  `column_scaling` engaging them) evaluated your model at `x0` for them; they are now read at the
  point the solve starts from. Such a warm solve can have other row and objective factors than
  before, and with them another iteration and another end; with `row_scaling`, a warm point where
  the objective gradient is nearly 0 gets a large objective factor (at most `scaling_factor_max`).
  Apart from that the status and the point of a solve that did not throw are unchanged, and where the Hessian call of
  an ending solve failed and was contained, the exported warm start now has its structure hash.
  **Declared change:** under `SqpHessianMode::kExact`, `diagnostics.eval_hess_calls` is one lower
  for each solve, and each restoration phase, that ended without a subproblem, and
  `work.hessian_evals` with it where that call reached your model; a solve that ends because its
  start point cannot be evaluated never made that call. A warm-started solve makes one
  `eval_hessian` call fewer, and where the declared positions match also one
  `diagnostics.evals_values` and one Jacobian evaluation fewer, without the equality split the
  check formed (`SqpResult::equality_basis`).
- **Fixed: `SqpSolver` could set `returned_best_iterate` and leave `best_iterate` empty.** With
  `common.return_best = kOnAnyNonOptimal` a failure exit that returned the best iterate and was then
  reported `kAcceptable`, because that point passes the acceptable tolerances, dropped
  `best_iterate`. It is kept now; the returned point and the status do not change.

#### QP

- **Added (the active-set QP
  kernel, `sqp.active_set_kernel`): the kernel leaves a point
  where the objective still falls by its curvature.** Where the first order holds and only the
  second is not verified, it looks for a side with the multiplier 0, or a variable between its
  bounds, that leads down, and goes on from there. If that ends without an answer, the point it left
  is returned.
  After an accepted step of this kind it looks again only once the objective is lower by a share of
  what was promised, so that a solve does not go round along a curve of solutions. `optimal` claims
  the first order, as before; if the last subproblem ended where a way down is known and was not
  taken, the result's message says so. The price: a problem without a lower limit that ended
  `optimal` at a point of the first order can now run to the iteration limit, and some solves with a
  constraint whose curvature counts only through a large multiplier end `acceptable` or `stalled`,
  rarely `numerical_error`, where they ended `optimal`, with the same objective: the step along that
  curvature is rejected, and the subproblems after it start with the side released and go the same
  way.
- **Added (the active-set QP
  kernel, `sqp.active_set_kernel`): a step along negative
  curvature that is not taken gives multipliers.** A subproblem passed a point of the first order,
  went on from there, and its step is rejected or it ends without an answer. The iterate stays, the
  multipliers of that point replace those in hand, unless these already pass the first-order test,
  the Hessian is formed again, and the next subproblem starts from there in a region at most half as
  large. Before, a constraint that had been closed with a large multiplier and is no longer active
  could go on bending the Lagrangian, and the solve ended `acceptable`, `stalled` or
  `numerical_error` at a solution. At one iterate this can happen at most as often as the region can
  be halved before it reaches `trust_region_min`. No result carries such multipliers without the
  residuals measured for them.
  - After such a step the solve does not end `optimal` at the same point before the subproblem in
    the smaller region has been asked: the first-order test does not see the way down. If no step
    comes of it, also because a limit or a stop is reached, the solve ends `optimal` there, and the
    message says that a way down was found and no step along it was accepted.
  - At such an end `g` is the problem's own value at `x`, although the problem was evaluated last at
    another one, such as the trial point of a rejected step.
- **Added: with the active-set QP kernel an optimal end is checked
  once more.** The first-order test can pass at a saddle point. The Hessian is evaluated once more
  at the final point, and unless it is diagonal without a negative entry the kernel solves the
  subproblem there; where it falls by more than the first-order residuals of the point can
  explain, which only negative curvature can give, the solve goes on (HS25 from its standard
  start: 0 in the place of 32.835). Of two ends the lower one is returned, and one that has passed
  the check also where it is higher by no more than the feasibility tolerance can move the
  objective. The first end stays the answer as long as the solve has reached no feasible point with
  a lower objective; after one, the status says how the solve ended, and the message names the
  objective of the end that was left. That holds also where the last measurement of a later end takes its
  "optimal" away. Where the second order could not be verified the message says so, and where the
  Hessian is missing or a way down was seen it says that too. Such an end has not passed the check
  in the choice between two ends either. Where the check has passed, but by a factorization in
  double precision alone, the message says that nothing is proved. This second remark alone is left
  out where a certificate was found or the Hessian is declared convex. There is no remark where the
  diagonal Hessian settles it. Without the kernel, or with a quasi-Newton
  Hessian, nothing changes. Setting `qp.hessian_known_convex` does not switch it off. The price:
  one more Hessian and one small subproblem at an end that stands; and a problem without a lower
  limit that ended `optimal` at a saddle point can now run to the iteration limit.
- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): in the elastic ladder a
  relaxed answer that is refused as inexact is still used if its step really lowers the
  subproblem's objective.** Some solves that stopped in restoration now go on. The price: some
  problems without a feasible point that ended `infeasible` can now run to the iteration limit
  instead. That is no false statement about them, but it is a weaker one.
- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): a row that the rounding
  explains keeps its multiplier.** A row further from its side than the feasibility tolerance lost
  its multiplier at the end of a solve, also where the rounding of the row's value is larger than
  that: `min x` with `3x >= 2^25` ended with the multiplier 0 in the place of 1/3. Now, at a point
  that does not pass without it, the multiplier stays if every variable then passes its test; the
  answer is still not called optimal. Some solves that ended `infeasible` or stalled beside a
  solution are now optimal. The price: some that ended with a numerical error now run to the
  iteration limit, and a few that ended `infeasible` end with a numerical error.
- **Fixed (the active-set QP
  kernel, `sqp.active_set_kernel`): a variable that is in no
  term of the problem no longer hides the second order.** With no cost, no entry of the Hessian and
  none of a row, its label was still read: between its bounds, or at a bound with the multiplier 0,
  the answer was "second order not verified". Such a variable is now left aside: along it the
  objective of the subproblem is constant, so what the answer says of the second order is said of
  the other variables only. The point that is returned does not change. Where the check of an
  optimal end solves a subproblem, it still says "second order not verified": the problem itself need not be
  constant along a variable that its subproblem does not see, as with `y - y^2/2 - x^4` at 0.
- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): "optimal" rests on one
  factorization in double precision.** At a point that passes the first order the kernel now
  factorizes the Hessian over the free variables together with every bound whose multiplier is not
  above ten times the optimality tolerance of its column, and every row of which that is true in one
  of its columns or more. The answer is `optimal` if each pivot is more than a rounding of its own
  diagonal entry and more than the estimated rounding error of that entry, which grows with the
  condition of the basis and the size of the Hessian. Before, the kernel asked for a proof with an
  error bound for every number and called an answer inexact without it, also where a bound was held
  at a zero price or the basis was large; many of these are now `optimal`. A few that had a proof
  are not any more: a curvature 1e-15 times the largest one is below that estimate. A factorization
  in double precision is no proof: `optimal` can be said at a point that is no minimizer. Through
  rounding, with one free variable, that takes a basis whose condition is far above its estimate;
  with several a right estimate does not exclude it, because a later pivot carries the error of the
  earlier ones. A small price is a cause of its own, at any condition: above the limit it counts as
  holding its side, and a movement off that side can still have a slope too small to count, as in
  `min y^2/2 - 20xy + 2e-8x - 9e-10y` with `0 <= x <= 1` and `|y| <= 1` at 0. The message that the
  second order could not be verified at an optimal end is given less often.
- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): what the kernel finds of
  the second order is used at an optimal end only.** At a point that fails a test of first order a
  factorization or a certificate says nothing about a minimizer. An answer whose objective curves
  downwards along its own step is now refused there, unless the Hessian is convex by its entries or
  declared so. Before, a certified one was accepted.
- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): a step is an ordinary
  one.** After the first feasible point the kernel goes along a direction of descent to its
  minimizer or to the nearest side, whichever comes first, and the new point is computed in double
  precision as it is written. Before, it asked at each step for a proof that the objective falls,
  and ended without an answer where rounding left the proof out. Now a direction ends where no step
  along it can be made, or where a side cannot be added; the variable stays at the point reached and
  another one has its turn. What stands behind `infeasible` and `unbounded` has not changed. A
  curvature along a direction counts as zero where it is below the rounding of its own terms, plus
  an estimate of what the rounding in the direction can add. Where the objective is flat or falls
  without limit, rounding therefore seldom makes a minimizer far away. It still can: the estimate
  does not know the condition of the basis. The price: such a small curvature can be real, for
  instance where a variable that moves too has an entry in the Hessian that is 1e25 times as large.
  Then a step can go past the minimizer, and a solve can end without an answer. The price of the
  ordinary steps: more solves run to the iteration limit where the kernel gave up earlier. That is so
  where a side can only be added on a pivot below about 4e-11, because each step then goes as far as
  the tolerance of the side lets it, and seldom, without a lower limit, with ordinary data.
- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): whether a free variable
  moves with the others is one test of its own curvature.** The free variables that take a Newton
  step together are those of a factorization of the Hessian over them. A variable is taken in if
  what is left of its curvature beside the others is more than about a hundred roundings of the
  curvature itself, and this is asked before anything changes. Before, the kernel also carried a
  lower bound of the smallest curvature over all of them, asked for a new one with each variable,
  and stopped, or took several variables in at once, where rounding left none. A variable that is
  refused stays at its value and is moved by itself. What `optimal`, `infeasible` and `unbounded`
  rest on has not changed: the finished point is tested as before. A solve whose free variables
  come in one after another can need far fewer iterations. The price: two such variables that belong
  together come nearer to the minimizer over both only in turns. Where the objective has no lower
  limit and the variables grow beyond about 1e25, that can go on to the iteration limit. And a free
  variable with nothing to be gained by it now waits for the test of the end. A few problems end
  "second order not verified" that did not before, and about as many no longer do. Convex problems
  and problems in a box are among both.
- **Added: experimental key `sqp.certify_second_order` (id 28, bool, default false).** Set, the
  active-set QP kernel asks for that proof after the solve, on a basis factorization of its own, and
  where it finds one the message of an optimal end does not say that nothing is proved. A point is
  certified only if no price is too small to count. The proof
  is about a problem that differs from the one given within the tolerances, and about a
  neighbourhood that can be very small: the point 0 in the example above is certified too. The key
  is read by that kernel alone (`sqp.active_set_kernel`). The step, the multipliers and every later
  subproblem are the same with it and without. With a quasi-Newton Hessian the key does nothing
  where the model reads positive definite (the Hessian is then declared convex, so no proof is
  asked for), and acts as usual where it does not.
- **Added: experimental key `sqp.relative_optimality_test` (id 29, bool, default false).** Set, the
  SQP calls a point optimal when its stationarity and complementarity are within `optimality_tol`
  times the largest multiplier (if that is above 1), at most 1 and 1e-4, and never less than
  `optimality_tol`. This can end a solve
  whose multipliers are large and whose residuals rounding keeps above an absolute tolerance. It is
  a weaker statement, and `docs/statuses.md` says how. Feasibility is tested as before, the
  residuals are reported as before, and the message says so where `stationarity` or
  `convergence.complementarity` is above `optimality_tol`, or where, after negative multipliers
  were set to zero, the test at the returned multipliers passes only relatively. Without the key
  nothing changes.
- **Changed (the active-set QP
  kernel, `sqp.active_set_kernel`): a call keeps the memory
  of the one before.** Vectors, work arrays, the storage of the LU factors and the adapter's copies
  of a subproblem go from call to call, so that a small subproblem spends less on allocation. No
  result and no counter changes.
- **Fixed (the active-set QP
  kernel, `sqp.active_set_kernel`): with a QP feasibility
  tolerance below 1e-9, a small shift of a row is taken back before the end.** A working row stands a
  little off its side during a solve and was put back at the end only if off by more than 3.7e-11,
  whatever the tolerance; the last test could then find the row missed and refuse the answer. Below
  1e-9, the default, the shift is now compared with the tolerance too. At 1e-9 and above nothing
  changes.
- **Added: the exact Farkas verifier as a standalone module** (`detail/qp/kernel/farkas_verifier.h`,
  `detail::cert::verify_farkas_exact`). Given the constraint data, the box in force and a candidate
  multiplier vector, it decides in integer arithmetic whether the candidate proves the constraints
  infeasible over the box, and reports the gap it compared. It reads every value from its bit
  pattern, so neither fast-math compilation nor a flush-to-zero environment changes a verdict;
  input with bounds crossed after the absent-side cutoff is refused rather than read. The
  active-set QP solver's exact infeasibility reading now calls it. No change in behaviour: on a
  box whose finite bounds cross by no more than the feasibility tolerance (admitted at entry;
  a larger crossing is reported infeasible there), which the verifier refuses, the solver keeps
  its previous reading.
- **Fixed: a constraint row or Hessian line with only tiny entries could end a solve with
  `std::invalid_argument`.** When the dense factorization of a KKT matrix is judged numerically
  singular, the matrix is scaled, shifted and factorized again. The scale of a line is the inverse
  of its size, so for a line whose largest entry is near 1e-310 it was infinite, and the
  factorization refused it as if the caller had passed it; for two lines near 1e-160 the product of
  their scales was infinite and the shifted factorization was lost to NaN. No scale now passes
  2^511, the largest power of two whose square is finite, and a line at that limit is left
  unscaled, as a line of zeros always was. A matrix whose scales stay below the limit is factorized
  exactly as before. A scale that cannot be used is from now on a failed factorization, answered by
  the platform's sparse solver, never an exception. **Changed by this:** `diag(1, 1e-310)` and
  matrices like it, which the sparse solver used to answer after both shifted attempts had failed
  (with an infinite entry for the tiny line), are now answered by the first shifted attempt.
  Some matrices with such a line, which the dense factorization answered directly, are now
  answered by the shifted attempt too.
- **Fixed: a QP subproblem with every variable on a bound could end a solve with
  `std::invalid_argument`** from the multiplier fit of the terminal certificate, which has then
  nothing to fit and is now refused before anything is factorized.
- **Fixed: a matrix with a NaN or an infinite entry is no longer handed to the linear solver.** The
  data of a problem can be finite and a matrix formed from them not: with `qp_mode` `kIpqp`, bounds
  closer together than about 1e-155 give a curvature that overflows (`minimize x^2/2 + x` subject to
  `x = 1` and `|x| <= 1e-160` does it), and data of very different sizes can overflow when the
  matrix is scaled for a second factorization, in the other modes too. What a sparse backend does
  with such a matrix is not defined: it can report a clean factorization of it, which the solver
  could then read as an indefinite Hessian, or fail in ways hven cannot catch.
  `linear::SymmetricFactor` and `linear::DenseSymmetricFactor` now look at every value first, after
  hven's own scaling, and refuse the matrix. `SymmetricFactor::factorize` returns `kBackendError`
  with the new `backend_code` `INT_MIN + 3`; `analyze` takes the pattern of such a matrix and leaves
  the symbolic analysis to the first `factorize` with finite values.
  `DenseSymmetricFactor::try_factorize` returns `kExactlySingular` for it, and `factorize` throws
  `hven::BackendError`. A refused matrix is not counted as a factorization, and the text of
  `ipqp_pattern_verifies` says what it counts then. A solve in which every matrix is finite is
  unchanged. One that meets such a matrix can end differently than before: among random problems
  with data from 1e-308 to 1e308, a few that ended `optimal` now end at the iteration limit or in
  `numerical_error`.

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

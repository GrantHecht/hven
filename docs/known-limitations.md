# Known limitations

These are the known gaps in hven 0.2.4: places where the code does less than a reader might
assume, or less than the method's theory asks for. Each entry says what is true today and, where
an option, status or counter helps, what you can do about it. Each group is tagged with the theme
of the planned work that addresses it; no dates are promised.

Option names are as in [options-reference.md](options-reference.md), counter names as in
[counters-reference.md](counters-reference.md), and statuses as in [statuses.md](statuses.md).

## Globalization soundness

*Planned theme: globalization soundness.*

1. **Interior-point line search.** Since 0.2.1 the default search runs
   `experimental.ipm.line_search_alpha_min` and `kL1Nested` restoration, which close this gap; the
   rest of this item describes a configuration with the key off. When every backtracking trial of
   an iteration is rejected and restoration is off (`advanced.restoration_mode` `kOff`), a step is
   committed without passing the acceptance test, unless a trial evaluation failed in that
   iteration. The ladder tries `advanced.max_line_search_backtracks` steps (default 2: the full step and half of
   it) and the step committed is the ladder's next one (by default a quarter of the full step).
   - With extended backtracking off (`advanced.max_extended_backtracks` 0, the default), that step
     was never tested. This happened at the v0.2.0 default settings.
   - With extended backtracking on and every extended trial rejected, the committed step is one
     that was tested and rejected: the first extended trial is that same step.

   Under `advanced.acceptance_mode` `kFunnel` (not the default) the committed point can lie
   outside the funnel. *Today:* `advanced.restoration_mode` `kL1Nested` or `kProximalSwitch` (both
   experimental) route that case to restoration instead, while their entry is permitted. The
   experimental key `experimental.ipm.line_search_alpha_min` (0.2.1, on by default) closes the
   gap under `kFilter`, `kFunnel` and `kMerit`: the ladder runs down to a minimum step (it does not
   read `max_line_search_backtracks`, and tests at most 100 trials) and a ladder that finds no
   acceptable trial is never committed -- restoration when configured, else the phase stops, as
   `kAcceptable` at an acceptable iterate or as `kStalled` (stop reason `kStageStalled`). In a
   multi-phase configuration the next phase may then run from that point. Under the key the
   filter's and funnel's acceptance comparisons carry Waechter-Biegler 2006's round-off relaxation
   (section 3.10), and three published exceptions still commit a step the acceptance test did not
   accept, each counted: the tiny step (section 3.9, `ipm.line_search_tiny_steps`; after two in a
   row the barrier parameter is reduced, and at its floor the phase stops as above), the
   watchdog's relaxed step (section 3.2, `ipm.line_search_watchdog_steps`), and the soft
   feasibility pre-stage of `kL1Nested` restoration (section 3.3.2, `ipm.line_search_soft_steps`,
   after the filter is augmented with the iterate). The merit test (`kMerit`) has no published
   round-off relaxation and is not relaxed. The experimental counter `ipm.untested_step_commits`
   counts the untested commits of a solve.

   Under `kFilter`, `kFunnel` and `kMerit` the line search's model slope -- the switching
   condition's and the Armijo test's predicted decrease, and the filter's minimum step -- is the
   Lagrangian's directional derivative, `(grad f + J'lambda + bound terms)'dx + (lambda_I -
   mu/s)'ds`, while the function the ladder tests is the barrier objective. The two differ by
   `lambda'(J dx + ds)`, which on a step that satisfies the linearized constraints is `-lambda'c`:
   away from feasibility, with large multipliers, the model can predict a decrease where the tested
   function increases (HS99EXP: -1957 against +5.2e7), so the Armijo test is unsatisfiable and the
   ladder runs out. *Today:* the experimental key `experimental.ipm.barrier_model_slope` (0.2.1,
   on by default) uses the barrier objective's own directional derivative `grad phi_mu(x)'d`
   (Waechter-Biegler 2006 Eqs. (19), (20), (23)): the objective term's gradient (objective scaling
   included; inside a restoration phase the restoration objective's, the nested phase's elastic
   term included), `-mu/s` on the slacks and the variable bounds' barrier gradient (one-sided
   damping included), on the fraction-to-boundary scaled step. Not part of the slope: the trial
   evaluation's slack reset (a row whose constraint is strictly satisfied at the trial takes the
   slack that closes it; on a row whose current residual is zero its derivative equals the slack
   term to the accuracy of the linear solve). Lean: `corrected_27b`
   (`proofs/lean/GlobalizationProofs/IpmConformed.lean`, IC-2) proves the one-dimensional Taylor
   bound `|phi(alpha) - phi(0) - alpha phi'(0)| <= L alpha^2` on `(0, 1]` for a function whose
   derivative is `L t`-Lipschitz at 0 -- the shape of Waechter-Biegler 2005 Lemma 3's (27b) for the
   model `alpha phi'(0)` -- and `T4_27b_fails` (`ModelConsistency.lean`) that (27b) cannot hold for
   the Lagrangian slope at an infeasible iterate with `lambda'c != 0`. It does not prove that the
   C++ expression computes `phi'(0)` (the finite-difference tests in
   `tests/ipm/test_barrier_model_slope.cpp` check that) or that `L` is uniform over a run. A
   second-order correction's trial is judged on the original direction's first step and slope, as
   Waechter-Biegler 2006 A-5.7 states, while `experimental.ipm.line_search_alpha_min` is on (the
   default since 0.2.1); with that key off, on the slope of its own corrected direction.
2. **Interior-point barrier parameter in free mode.** Since 0.2.1 the default search has no free
   mode (`experimental.ipm.monotone_barrier`, on by default); this item describes the key off.
   Under the barrier governor `kMonitored`, free mode may change the barrier parameter at
   every iteration. The acceptance state (the filter, or the funnel under `kFunnel`) is reset only
   when a monotone barrier subproblem begins: at the switch to monotone mode and at each decrease
   of the parameter there. A change of the parameter in free mode, and the return to free mode, do
   not reset it, so trials are judged against entries recorded under earlier values of the
   parameter. The experimental key `experimental.ipm.acceptance_reset_on_free_mu` (0.2.1, off by
   default) empties the filter at every free-mode iteration instead -- Nocedal, Waechter and Waltz
   2009, section 5: in the free mode the line search enforces progress in "a filter (without
   history)" for the current barrier problem, and global convergence there is the governor's own
   progress test (their Algorithm A). The filter's clear budget, its theta bounds and a
   restoration stash are kept, and a nested restoration phase is not affected. The funnel's width
   bounds the constraint violation only, which does not depend on the barrier parameter, and is
   not reset. Counted by `ipm.acceptance_free_mu_resets`.
3. **Interior-point restoration exits (only where restoration is on).** Since 0.2.1 the default
   is the nested l1 mode (`kL1Nested`). The presets `filter_l1`, `soc_recovery_l1` and `merit_l1` select the nested l1 mode
   (`kL1Nested`) and `soc_proximal` the proximal mode (`kProximalSwitch`); setting
   `advanced.restoration_mode` selects them too.
   - In the proximal mode, when the restoration subproblem converges at a point whose sum of
     violations is within `100 * common.feasibility_tol`, the phase resumes from it without the
     infeasibility-reduction test against the entry point that its other exit requires. The nested
     mode has no such exit: it returns only from a point that passes its return test. A converged
     point the test refuses is a candidate for local infeasibility: it ends the solve `infeasible`,
     or, if its largest violation is within that bound, tightens the phase's tolerances (once) and,
     refused again, ends it `stalled` or `infeasible`. The word is given only after either mode tests
     the violation itself ([how](statuses.md#kinfeasible-certified-or-not)). In both modes the end
     is `stalled`, never
     `infeasible`, at a point that meets your constraints and variable bounds within
     `common.feasibility_tol`. So a problem that is infeasible by less than that tolerance can end
     `stalled` too. *Today:* the shared `feasibility` field is NaN at such an end unless a best
     iterate is returned, so evaluate your constraints at the returned `x`, and if you set a loose
     `common.optimality_tol`, solve again with a tighter one.
   - **An infeasible problem can end `stalled`.** Restoration stops at tolerances that do not know
     how small the slopes of your constraints are, and keeps its points near the one it started
     from. The point or its multipliers can then be too inaccurate for the test of the violation. It
     happens mostly where constraints or variables are in very small or very large units, where the
     slope of the violated constraints vanishes at the least violation, where the start was very far
     away, and where `common.optimality_tol` is loose. It also happens where large derivatives of
     opposite sign cancel in a variable, since the rounding error allowed for their sum counts as
     slope. In the proximal mode, which takes the signs of the violated constraints for multipliers,
     it also happens where a constraint that holds with equality at the point is what keeps the
     violation from falling. The message says that the point looks locally infeasible. *Today:*
     solve again from the returned `x`, or scale the problem.
   - **A feasible problem can still end `infeasible`**, where its feasible points are at least a
     hundred lengths of the variables away or can only be reached along a curved constraint. An
     example of the first kind are two constraints that contradict each other but for a relative
     difference of 1% or less in their coefficients.
   - The `acceptable` status needs `termination.acceptable_iterations` consecutive iterates inside
     the acceptable tolerances, and the count includes iterates recorded during a restoration phase,
     whose residuals are the restoration subproblem's. The first iterate after a return can
     therefore complete the window. That iterate passes the acceptable tolerances for your problem,
     but the ones before it may not have. We have seen this only with very loose acceptable
     tolerances.
   - With a divergence tolerance lowered far below its default, a solve can end `diverging` on the
     residuals of the restoration subproblem instead of your problem's.
4. **SQP restoration hand-back.** The Lean proofs establish `h → 0` across resumes from
   restoration only as a conditional result, under a hypothesis the shipped SQP does not meet:
   every other accepted step must be judged by the funnel. Warm full-step accepts, the watchdog
   restore and zero-step commits are not (`proofs/lean/GlobalizationProofs/README.md`,
   `SqpResume`). A run of zero-step commits that comes back to a QP subproblem it has already asked
   ends `stalled` (limitation 18); the unjudged commits themselves remain.
5. **SQP restoration: the point reported when restoration fails.** When a restoration phase ends
   the solve without resuming, the point with the least `result.feasibility` among its iterates is
   reported, and the point restoration was entered from if none is better: the largest violation
   over rows and bounds, in caller units. The restoration phase minimizes, and the funnel measures,
   the sum of the row violations, which this comparison does not read, so the reported point can
   have a larger sum than the entry point. A `kInfeasible` exit with stop reason `kNone`
   keeps the restored point without the comparison, whether `infeasibility_certified` is set or
   not.
   A phase can fail where the violation could still be reduced. It is a solve of its own that has
   no restoration to fall back on: where it would ask for one, the phase ends, and with it the
   solve, `kNumericalError`. *Seen:* one of hven's tests
   (`SqpSolverRestorationEntries.ASecondRequestAfterProgressIsServicedOnlyAboveACapOfOne`), where
   the violated row's gradient vanishes nowhere, ends its second phase this way. *Today:* the
   result's message says so, and the reported point is no worse than the entry point in the measure
   above.
6. **SQP restoration's second-order check refutes on probe evidence.** Before the solve ends
   `kInfeasible` with stop reason `kNone`, the restored point is checked to second order
   (`SolveResult::infeasibility_second_order`). With exact second derivatives, the code's own
   documentation calls a negative curvature reading of the violation along a critical direction a
   proof that the point is not a local minimizer of the violation
   (`detail/sqp/globalization/second_order_certificate.h`). What the code verifies is narrower:
   the violation, evaluated at three probe points along that direction within a local radius,
   falls by more than a stated noise bound, with the direction's criticality and each row's
   classification (violated, at its kink, inactive) decided to tolerances. The noise bound is
   built from the constraint values and Jacobian magnitudes at the current point only, not at
   the probe points. A refuted point is never certified: the phase restarts from the lower point
   (an escape), or the solve ends `kNumericalError` with stop reason
   `kRestorationSecondOrderRefuted`, or without a claim
   ([when](statuses.md#kinfeasible-certified-or-not)).

   With exact second derivatives the check also follows curved paths; there one evaluation decides:
   the violation on the path is below the violation at the point by more than an allowance for
   rounding at both. The allowance is estimated from the sizes of the terms of each constraint;
   larger errors in the values your model returns are not covered.

   Where the second derivatives of the constraints vanish at the point as well as the slope of the
   violation, a maximizer of the violation can pass the check: `2 - x^4 = 0` started at `x = 0`
   ends `kInfeasible` although `x = 2^(1/4)` satisfies it.

   **What a passed check can miss.** `kPassed` can be reported although the violation falls along a
   direction, where the negative curvature along it is small against the second derivatives of the
   constraints as a whole (each constraint weighted with its multiplier). With up to 105 variables
   the check does not count curvature within `64 n eps` times the norm of that matrix, an allowance
   for the rounding of the whole matrix (`n` the number of variables, `eps` = 2.2e-16); with more
   variables, within one millionth of its largest entry. Variables in very different units bring this
   about: the entries grow with the square of a variable's unit, so one variable can hide the
   curvature of another. With column scaling the check reads this limit in the solver's scaled
   variables. It also reads there which variables are at a bound, and whether the multiplier of a
   bound is large enough to hold its variable. So it can also miss a slope or a curvature along a
   variable near its bound. With or without scaling, a constraint within `feasibility_tol` of its
   limit can block a line however small its gradient, if that is not exactly zero, and the check can
   then miss that the violation falls along the line. This includes a gradient of the size of
   rounding errors; we have seen it close to points where the gradient of such a constraint
   vanishes. No `qp_mode` avoids this. *Today:* bring the variables to comparable size, and start
   again from another point where an `infeasible` is in doubt.

   The check counts a constraint violated by at most `feasibility_tol` as met, so `kPassed` does not
   exclude that the total violation still falls, by an amount of the order of that tolerance for each
   such constraint, summed over them. The first-order test behind `kInfeasible` counts such
   constraints as met too, so the fall can be of first order.

   **Where the check cannot decide.** The solve then ends `kInfeasible` with
   `infeasibility_second_order` at `kLimited`: with the multipliers returned the point is stationary
   for the violation ([in this sense](statuses.md#kinfeasible-certified-or-not)), and whether it is a
   local minimizer of it is not known. A point of lower violation, also a feasible one, can be close
   by, and `infeasibility_certified` can be true there: the flag speaks of the constraints linearized
   at that point. We have seen feasible problems end so:
   - where several sets of multipliers fit the point, because constraints that are active there have
     gradients that depend on each other: the check takes its directions from the one set it has;
   - where many bounds or inequalities are active without a multiplier: it tries at most 64
     combinations of them;
   - where a constraint that is satisfied by more than `feasibility_tol` carries a multiplier: the
     check counts only the constraints that are violated, or satisfied by at most that, so its
     directions and its curvature leave this one out, also where bending along it is the way down;
   - with more than 105 variables and quasi-Newton second derivatives: it searches only a few of
     the directions there are, and it computes them less accurately, so a way down of small
     curvature can stay unfound, and the solve can fail after one was found;
   - with up to 105 variables and quasi-Newton second derivatives, where a constraint bends very
     little: the check takes the curvature from differences of the Jacobian over a small step, and
     curvature below about 1e-7 times the size of the Jacobian's entries is lost in their rounding;
   - with quasi-Newton second derivatives, where the way down is curved: a constraint is nearly flat
     at the point and bends towards feasibility farther away, and the check looks along straight
     lines only;
   - with exact second derivatives, where more than about 105 constraints are active: it
     evaluates the second derivatives of each, up to a bound.

   Two of these are open above 105 variables. In both a way down can stay unfound. The check then
   ends `kLimited`; neither of the two makes it report `kPassed`. *Today:* start again from another
   point.
   - With exact second derivatives and more than about 105 active constraints, on every platform.
   - Where the way down is curved and either the library uses Intel MKL (Linux and Windows) or
     active constraints depend on each other: the search along curved paths factors a matrix with a
     zero block, which is then not accepted.

   A curved way down that second derivatives do not show can still pass, on every platform.

   How often, on our test problems: with quasi-Newton second derivatives nearly every `kInfeasible`
   has a limited check. With exact ones, most ends of problems without a feasible point have passed
   it, except where many constraints depend on each other, as in network models: there limited checks
   are common.

   **Where the solve ends without a statement.** An equality constraint that the solver set aside as
   dependent (`equality_basis.dropped_rows`) has no multiplier of its own where a restoration phase
   ends. Where it is violated there, restoration goes on over every constraint. If
   `common.max_iterations` leaves no iteration for that, the solve can end `kNumericalError` with
   stop reason `kRestorationNoClaim`, also where the problem is infeasible.

   **SQP: a certified infeasibility is about the evaluated Jacobian.** `infeasibility_certified` is
   proved from the constraint values and the Jacobian as your functions returned them. For a
   variable without a bound on one or both sides, a rounding error in one derivative can decide the
   answer: two constraints whose gradients are equal as returned, but differ slightly before
   rounding, can have no common solution as returned and one very far away before rounding. The
   flag can be true there. *Today:* give the variables finite bounds where you know them. The
   proof's margin then covers ordinary rounding errors in the rows; it is a safeguard, not a
   guarantee.
7. **SQP warm full-step mode.** `advanced.warm_full_step` (default true, labeled experimental)
   applies to warm solves only (`start_level` resolved to `kWarm` or above). While it is armed, an
   accepted step is not checked against the funnel; only a non-finite guard runs. *Today:* set
   `advanced.warm_full_step = false`. `diagnostics.full_step_majors` counts the majors taken in the
   mode.
8. **SQP with no trust region.** `trust_region_initial` and `trust_region_max` may both be +inf.
   Then a rejected step leaves the radius at +inf, and the radius floor (`trust_region_min`), whose
   crossing turns repeated shrinking into a restoration request or a trust-region-floor stop, is
   never reached. With `trust_region_initial` +inf and a finite `trust_region_max` (default 1e10),
   the first rejection sets the radius to `trust_region_max`. *Today:* keep `trust_region_max`
   finite.
9. **What the proofs cover.** The Lean proofs merged for this release (`proofs/lean/`) are
   machine-checked, and their statements were reviewed independently for faithfulness, within the
   scope each review states (reviewed 2026-12-14). The convergence results are conditional
   schemas: they establish the feasibility half of convergence (`h → 0`) on an abstract model of
   the acceptance core, under stated hypotheses, and are not guarantees about any solver run. No
   stationarity (optimality) result is proved for either engine. For a line-search funnel, the
   interior-point engine's `kFunnel` mode, such a result is open in the literature. The
   feasibility result does not cover that mode (not the default) with
   `experimental.ipm.line_search_alpha_min` on, for a further reason than the slack named below: it
   assumes a minimum length for the steps accepted for their decrease of the objective, and the
   line search does not compare its first trial with the minimum. The SQP
   engine's step does not yet guarantee a sufficient decrease of the model, which the convergence
   theory of its trust-region funnel method assumes of every step; that is planned work. The
   convergence results use the acceptance tests without the round-off slack of the interior-point
   line search. With the slack, the default search can repeat steps that do not decrease the
   objective, when the objective is very large compared with its possible decrease, for example
   because of a large constant part. *Today:* subtract the constant from the objective.
10. **Non-finite Hessian after a restoration resume (SQP).** The resume does not re-evaluate the
    model. If the Hessian at the resumed point is not finite and the Hessian-free certificate does
    not apply, the solve ends `kNumericalError` with stop reason `kNonFiniteIterate` on a
    well-posed problem: an honest failure, not a wrong answer. The step rollback cannot help,
    because a resume is not a commit, so no rollback snapshot covers it. In warm full-step mode the
    non-finite step rollback is refused by design.
    `tests/sqp/test_resume_nonfinite_hessian.cpp` holds a reproducer:
    - `ResumeNonfiniteHessian.ShippedDefaultsFailHonestly` pins today's behaviour;
    - the disabled `ResumeNonfiniteHessian.DISABLED_ShippedDefaultsSolveTheWellPosedNlp` states
      what the fix must deliver.

11. **In-house SQP restoration rules without a proof.** The Lean proofs do not cover three rules:
    - the elastic early-restoration trigger (`advanced.elastic_funnel_restoration`, default true);
    - the restoration phase funnel's absolute width floor;
    - the switch to regularized curvature (`advanced.restoration_curvature`
      `kModelThenRegularized`, the default; `kModel` turns the switch off).
12. **Interior-point funnel update.** Under `kFunnel` with `experimental.ipm.line_search_alpha_min`
    false, the funnel width update uses a different form from the one in the published method
    (`detail/ipm/globalization/funnel_acceptance.h`). With the key on (the default since 0.2.1) the
    update is the published one, Kiessling-Leyffer-Vanaret Eq. (13). The default `kFilter` is not
    affected.
13. **Interior-point filter across a slack-bound relaxation.** Under
    `experimental.ipm.slack_reset_rule` 2 (the default since 0.2.1) a committed inequality slack
    that falls below `eps_mach * min(1, mu)` has its bound relaxed (Waechter-Biegler 2006
    section 3.5): the slack rises, by at most `eps_mach^(3/4)`, and the row's residual is kept.
    The filter is neither reset nor re-measured when this happens. Its entries made before a
    relaxation were measured in the earlier barrier problem, whose barrier term at the same point
    is larger, so their barrier objective is overstated afterwards, and the published convergence
    argument applies between relaxations, not across them. Ipopt does not reset its filter
    either, but it applies its safe slack at the trial point, before the acceptance test; hven
    applies the relaxation at the committed point, after acceptance. *Today:* the relaxation fires
    only when a slack falls below `eps_mach * min(1, mu)` (about 2.2e-16 times the barrier
    parameter, below 1); `experimental.ipm.slack_reset_rule` 0 or 1 relaxes nothing.
14. **A relaxed slack's multiplier for one iterate.** Under `experimental.ipm.slack_multiplier_clamp`
    (on by default since 0.2.1) every commit holds each inequality slack's multiplier within
    `[mu/(kappa_sigma s), kappa_sigma mu/s]` (Waechter-Biegler 2006 Eq. (16)). The relaxation of
    item 13 runs after that clamp in the same commit, so the clamp is measured against the slack
    before it was raised: for one iterate the relaxed row's multiplier can lie outside the interval
    measured at its relaxed slack. The next commit's clamp measures the relaxed slack. *Today:*
    only an iteration that relaxes a bound (item 13) is affected.
15. **Interior-point soft restoration step.** Under `kL1Nested` restoration with
    `experimental.ipm.line_search_alpha_min` (both the default since 0.2.1), a line search that
    finds no acceptable step first tries soft restoration steps (Waechter-Biegler 2006 section
    3.3.2): the full fraction-to-the-boundary step, taken when it reduces the 1-norm of the
    primal-dual equations, at most 10 in a row before restoration proper. It departs from the
    paper and from Ipopt (`BacktrackingLineSearch::TrySoftRestoStep`) in four ways:
    - No filter-membership test at the soft trial point. The paper (step R-4) and Ipopt return to
      the ordinary method when the soft trial is acceptable to the filter; in hven the soft steps
      end when a later ordinary line search accepts a step.
    - A full backtracking line search precedes each later soft step. The paper and Ipopt, once in
      the soft steps, try the next one directly.
    - The error must fall by the factor `1 - 1e-4`, as in Ipopt; the paper's `kappa_F` is 0.999.
    - The error is the plain 1-norm, as in the paper; Ipopt divides each part by its number of
      entries.

    *Today:* the soft steps are counted by `ipm.line_search_soft_steps`.

## Termination and reporting

*Planned theme: termination and reporting.*

16. **SQP complementarity is a per-variable and per-row limit.** The SQP's convergence test holds
    the largest price times distance to `common.optimality_tol`, over the rows and over the
    variables near the side their bound multiplier pays for ([statuses.md](statuses.md)). What it
    does not do:
    - It does not limit the sum. With many variables near a side but not on it, the first-order
      gain still open can reach their number times the tolerance.
    - It does not multiply by a long distance to a bound. A bound multiplier that pays for a side
      the variable is not near is held to `common.optimality_tol` as stationarity, so the
      first-order gain still open there can reach that tolerance times the distance.
    - It does not charge the feasibility tolerance. A row or bound passed within
      `common.feasibility_tol` costs nothing here, and an equality row met only to that tolerance
      at a large multiplier can leave the objective that multiplier times the tolerance from its
      value on the row.
    - Where the gain from moving onto a side is below the rounding of the objective (an objective
      of 1e15 with a gain of 0.05), a solve may be unable to finish and ends `stalled` or at a
      limit, where earlier releases ended `optimal`.
    - The second-order check of a restoration still holds a variable between two nearly equal
      bounds, whatever its multiplier.
    - The reported `SolveResult::complementarity` is another reading: two-sided and at any
      distance, so it can exceed `common.optimality_tol` at an `optimal` solve.

    *Today:* `SqpResult::convergence` holds the values the test actually compared.
17. **Absolute tolerances.** `common.optimality_tol` and `common.feasibility_tol` (both 1e-6) are
    absolute. Neither engine scales them by the size of the multipliers, so a badly scaled problem
    can sit at a rounding floor above them. The opposite happens too: in a variable whose units make
    its values very large the slopes are very small, and a point far from the minimum can pass the
    test and end `optimal`. The SQP's automatic column scaling acts only where the spread of the
    column factors reaches `column_scaling_threshold` (default 2^26), and the interior-point engine
    does not scale variables: choose units in which variables and slopes are of moderate size.
    *Today:* the SQP's `column_scaling` (default `kAuto`)
    and `row_scaling` (experimental), and the interior-point engine's `objective_scale`, change the
    problem the tolerances are compared against. An interior-point `optimal` with `objective_scale`
    other than 1 is held in your units only to fixed bounds (stationarity 1, constraint violation
    1e-4, complementarity 1e-4), not to these tolerances; with a very large factor (about 1e8 or
    above) they can fall below the rounding level, and the solve ends `acceptable` or `stalled`.
    A scaled SQP `optimal` is also held to them in
    your units, whatever the size of the terms a stationarity component sums; so a scaled solve
    meets the same floor as an unscaled one where large terms cancel, and can end `stalled` or
    `acceptable` there. The test itself is made in double precision, so an `optimal` point can miss
    `optimality_tol` by the rounding of those terms
    ([options-reference.md](options-reference.md#what-optimality_tol-and-feasibility_tol-test-and-what-optimal-guarantees)).
    Without rows the floor is plain: for `min 2.5e10 x^2 - 1.1e11 x` the computed gradient is at
    least 1.5e-5 at every double near the minimizer 2.2, so no point passes 1e-6; such an SQP solve
    ends `stalled`, and the message gives the residual and what double precision resolves there. With `row_scaling` and a
    very small objective scale factor (about 1e-6 or below), or with a small column factor, the
    scaled iteration may stop before `optimality_tol` holds in your units; such a solve ends at the
    caller-unit stall exit, labelled `acceptable` if inside that tier, otherwise `stalled`. Where
    very small steps keep moving the point, it can run to a limit instead.
18. **SQP zero steps at a non-KKT point.** A QP step shorter than the no-motion tolerance is taken
    without being judged, also where the point does not pass the convergence test. When a
    subproblem comes up again with no step judged since, every input equal bit for bit, it is solved
    once more with nothing kept from earlier ones, and at the next repeat the solve ends `stalled` with
    stop reason none ([statuses.md](statuses.md)). What it does not end: a run
    of zero steps that keeps changing the multipliers, the radius or the last bits of `x` without
    repeating exactly runs to the iteration cap; and the non-default QP modes (`kSsn`, `kIpqp`)
    have no such rule. With a quasi-Newton Hessian, steps too short to measure (no variable moves
    by more than `1e-12 max(1, |x|)`) give the matrix no update, and its reset after 5 refused
    updates does not end the solve: it can run to its iteration limit.
    *Today:* bound the solve with `common.max_iterations` or `common.max_factorizations`.
19. **QP `kOptimal` is certified only from the active-set walk and the active-set kernel.** An SSN
    answer without the walk's refinement, an answer from an IPQP elastic rung, and an accepted `kInexact` answer are reported
    `kOptimal` without the walk's terminal certificate. On an IPQP elastic rung, `kIterationLimit`
    is stamped on any refused exit. An SSN answer kept without the refinement (`qp_mode` `kSsn`,
    and the SSN stage of `kIpqp`, both experimental) is first-order accurate to within a small constant factor of the SSN engine's
    own tolerance (per-row complementarity within about 1.7 times it, and the trust-region violation the SQP admits within about twice that), `min(common.optimality_tol, common.feasibility_tol)` absolute (1e-6 at the
    defaults), not to the walk's `qp.optimality_tol` and `qp.feasibility_tol`. *Today:* `qp_mode` `kWalk` and `elastic_rung_engine` `kWalk`
    are the defaults. Details are in [statuses.md](statuses.md).
20. **QP infeasibility is verified only on the walk and the active-set kernel.** There every
    `kInfeasible` is proved: either a variable's bounds cross by more than `feasibility_tol`, or a
    Farkas certificate's value has been verified in exact integer arithmetic. Under a caller-enabled flush-to-zero /
    denormals-are-zero mode the engines' floating-point arithmetic treats subnormal data as zero,
    but the exact reading decodes the stored bits, so a walk `kInfeasible` stays sound. The SSN
    engine's infeasibility verdict is a diagnosis from the solver's behaviour, not a certificate,
    and the IPQP engine never reports `kInfeasible` ([qp-subproblems.md](qp-subproblems.md),
    `kInfeasible`).
21. **QP multipliers differ by engine.**
    - At a trust-region-held variable, the walk and IPQP report `z = 0`; SSN can still report a real
      bound's multiplier there.
    - On `kInfeasible` and `kNumericalError`, the walk zeroes every multiplier, while SSN and IPQP
      keep the final iterate's. The SQP solver never uses those as a step's multipliers.

    See [statuses.md](statuses.md).
22. **`QpInexactReason::kComplementarity` is reached rarely.** The walk produces it only when its
    face re-solves are spent and the release step is not allowed or is out of budget.

23. **An `optimal` solve is first-order only.** `kOptimal` means the engine's convergence test
    passed: the first-order (KKT) conditions hold to `common.optimality_tol` and
    `common.feasibility_tol`. Neither engine proves that the returned point is a local minimizer,
    so `kOptimal` can be reported at a saddle point, or at a point where the gradient is only
    smaller than the tolerance. Restoration checks its local infeasibility verdict (item 6).
    With the active-set kernel and exact second derivatives, SQP also checks an optimal end
    for a way down ([statuses.md](statuses.md)). The walk has returned these two points on the
    Hock–Schittkowski set:
    - *HS33, SQP engine:* the solve stops at (0, 0, 2) with f = −4. That is a KKT point, but a
      saddle: x2 sits at its lower bound with a zero multiplier, and along increasing x2 (a
      direction in the critical cone) the Hessian of the Lagrangian has negative curvature. The
      feasible points (0, t, √(4 − t²)) have a lower objective for every small t > 0. The published
      minimum is √2 − 6 ≈ −4.586, which the interior-point engine reaches from the same start.
    - *HS25, SQP engine:* at the standard starting point (100, 12.5, 3), with x1 at its upper
      bound, the gradient is of order 1e-8 and smaller, so the start already passes the
      stationarity test. The SQP stops there without an iteration, with f ≈ 32.835. The
      published minimum is 0, and the objective still decreases as x3 moves down from 3 inside
      its bounds, so the point is not a local minimizer. The interior-point engine at its
      0.2.1 default leaves that start and reaches the minimum (39 iterations, f ≈ 1e-12); with
      the v0.2.0 search it stopped next to the start, also at f ≈ 32.835.

    *Today:* read `kOptimal` as a KKT point. Where a minimizer matters, compare against a known
    value or solve from other starting points.
24. **Constraints whose terms are near 1e10 or larger cannot be judged at the default feasibility
    tolerance.** `common.feasibility_tol` (default 1e-6) is absolute, and a constraint is judged by
    the value that your function returns, in double precision. Where the terms of a constraint are
    of magnitude about 1e10, one unit of rounding at that magnitude is about 2e-6 (1e10 times the
    machine epsilon 2.2e-16), already above the tolerance. On which side of the tolerance the
    returned value falls is then partly chance: the solve can stall or run to its iteration limit,
    and it can also end `optimal` at a point where the constraint, computed without rounding,
    misses the tolerance by about the size of that rounding. *Today:* scale such a constraint so
    that its terms are of moderate size, or raise `common.feasibility_tol` above the rounding of
    its largest terms.

38. **A solve can evaluate a feasible point and return another one.** Where feasibility restoration
    ends at a point that violates the constraints, but the solve had evaluated a point that meets
    every constraint and bound within `feasibility_tol`, both engines end `stalled` and not
    `infeasible` ([statuses.md](statuses.md#kinfeasible-certified-or-not)). The feasible point is
    not kept, so the returned one can violate the constraints. *Today:* set `common.return_best` to
    `kOnAnyNonOptimal`: if an iterate of the main iteration was feasible, the best one is returned.
    A feasible point that was only tried, or only reached by restoration, you have to record in
    your own constraint function.

39. **Contradicting constraints can keep an SQP solve running to its iteration limit.** Where
    constraints contradict each other and the objective has no lowest value, the solve can run to
    its iteration limit instead of ending `infeasible`, whatever the size of the contradiction. With
    `row_scaling` on, this can also happen with a bounded objective, where the contradiction is below
    `common.feasibility_tol` in the solver's units. The default limit is 1000 (100 up to 0.2.2), so
    such a solve can now run up to ten times longer before it stops; `common.max_iterations` bounds
    it. *Today:* where a solve ends at the limit and the violation does not fall, look for
    constraints that contradict each other.
40. **Where constraint gradients vanish or become dependent, `optimal` can be reported beside a
    point that is no minimizer (SQP).** There the multipliers can grow without bound, and a large
    multiplier makes up for a small gradient: the first-order tests pass, and so does the curvature
    along the constraints. *Example:* minimize x^2 + y^2 + x + y subject to x^2 - y^2 = 0. The two
    lines of the constraint cross at the origin, and the minimizer is (-1/2, -1/2). Started at
    (1e-7, -1e-7), the SQP engine at its default options ends `kOptimal` next to the origin, with a
    multiplier of about -5e6. *Today:* look at `result.lambda`: a very large value is the sign.
    Solve from another start point, and where the problem allows it, write the constraint so that
    its gradient does not vanish.
41. **Dependent equality rows of very different sizes can cost the split of dependent rows
    (SQP).** On a solve with row factors, where equality rows that depend on one another differ in
    size by a factor of about 1e7 or more, a solve with the split can fail its accuracy test. The
    split is then refused and every row goes into the QP, and a solve can end `stalled`, at a limit
    or `numerical_error` although a point meets every row. *Today:*
    `result.equality_basis.lift_refusals` counts the refusals; write rows that depend on one another
    in similar sizes.

44. **SQP quasi-Newton: the curvature limits of an update follow the first gradient.** They are
    `1e8` times the start value of the matrix, and a problem whose curvature is above `1e8` times
    the start value still has its updates refused: for example with an infinite trust radius, or a
    first gradient no larger than the first radius (a start near a minimizer), where the start value
    is 1. *Today:* scale such a problem.
45. **Some results do not say that their multipliers are restoration's.** On an SQP limit exit
    (iterations, work or time) reached inside feasibility restoration, `lambda` and `z` can be the
    restoration problem's while `g` and the residuals are filled as usual.
    `history.back().tier == IterationTier::kRestoration` says that restoration ran last or just
    before, not whose multipliers came back. After an exception, the interior-point `last_result()`
    has an empty `g` and NaN residuals wherever the solve was
    ([statuses.md](statuses.md#exits-with-restorations-multipliers)). *Today:* after such an exit,
    do not take the multipliers or the warm start as your problem's without checking them.
47. **A failed SQP restoration can return a worse point than the best one it saw.** While it
    looks for a feasible point, restoration keeps one point only: the one with the least violation
    of the constraints. It does not evaluate your objective there. If the objective or its gradient
    turns out not to be finite at that point, the solve returns the point restoration began at,
    even if another point with finite values violated the constraints less. No `optimal` and no
    `infeasible` status comes from this. *Today:* give an objective that is defined on the whole
    box of the bounds, or bounds inside which it is defined; or solve from another start point.
49. **An interior-point `optimal` can report a large `complementarity`.** The engine gives every
    inequality row a slack of its own. Its end test compares multiplier times slack with the
    complementarity tolerance (`termination.complementarity_tol`, by default
    `common.optimality_tol`), and separately holds row and slack together to
    `common.feasibility_tol`; a variable bound is measured at the value you declared, not where
    `bound_relax_factor` moved it, and with the experimental `ipm.relax_inequality_rows` on, so
    is an inequality row. `SolveResult::complementarity` multiplies by the row's own value and by
    the distance to the bound as you declared it. Where the gradients of the active constraints
    are nearly dependent, multipliers can become very large, and a difference far below
    `common.feasibility_tol` then makes this product large, although the end test is met. The
    objective can then be off by up to the order of the sum of these products.

    *Today:* `IpmResult::convergence` holds the values the test compared. Look at the size of
    `lambda` and `z`: very large values often mean that some constraints nearly repeat each other.
    A solve with the SQP engine gives a second objective value to compare.

## The QP engine

*Planned theme: the active-set walk's degeneracy handling (work in progress, partly behind
experimental options).*

25. **Working-set independence is a numerical test.** When the walk adds a row to its working set,
    it decides whether the row is independent of the rows already there from a solve with its
    regularized KKT factor, against a fixed threshold. A test whose refinement stalls can admit
    the row as independent; these admissions are counted in `diagnostics.dep_stall_admits`
    (`include/hven/detail/qp/walk/ws_independence.h`).
26. **The walk's cycle handling guarantees that it stops, not that it reaches an optimum.**
    With `qp.independent_working_set` on (the default), the walk keeps a memory of the working sets
    it has left and counts the "cycle events" when it returns to one without progress.
    - A termination argument for this memory is written out in
      `include/hven/detail/qp/walk/walk_engine.h` ("THE CYCLE-PROOF MEMORY"). It is not mechanized.
    - A run of cycle events without progress ends the walk `kIterationLimit` at its best iterate.
      That exit certifies nothing.
    - On the border algebra (`qp.working_set_algebra` `kSchurBorder`, the default) the walk can stand
      on a working set whose full steps, of about 1e-8, do not bring the iterate onto its rows. Such
      a standstill is read after ten passes without progress, and at most four times in a solve it
      may release a member; the next one ends the walk `kIterationLimit`. The walk starts again on a
      fresh factorization of each working set only where the factor's inertia also reads wrong, and
      in a standstill the last digits decide that. *Seen:* one subproblem of an optimal power flow
      problem with 118 buses, among hven's tests
      (`QpE2Fix9StandstillRetreat.Acopr118Qp4Border`), ends this way since hven is built without
      fast-math (0.2.3, Linux, Release), with its rows missed by 9e-5; Debug, and the build with
      fast-math, solve it. On macOS arm64 with Apple Accelerate it ends the same way in Release and
      in Debug, its rows missed by 7e-4. *Today:* `kRefactorize` solves it. In an SQP solve such a
      subproblem is a failure that the solve tries to get past, with a smaller region, a cold start
      or the other algebra.

27. **The QP second-order label is evidence, not a certificate.** Every QP answer carries
    `QpSecondOrder` ([qp-subproblems.md](qp-subproblems.md#second-order-evidence)). No QP engine
    returns `certified`. `convex` rests on a structural test of `H` alone (finite, zero off
    the diagonal, nonnegative on it); a positive semidefinite `H` with off-diagonal entries reads
    `indicated` or `unverified`, and a caller's `qp.hessian_known_convex` is never credited.
    `indicated` carries no mathematical guarantee: it is one factorization's inertia, read on a
    regularized matrix in floating point. *Today:* read `qp_second_order` together with
    `qp_status`; the label is reporting only and changes no solver decision.
28. **The walk releases weak members one at a time.** At a would-be `kOptimal` exit the walk
    probes the working members whose multiplier is (near) zero by releasing each alone. A release
    that exposes negative curvature is kept and the walk goes on; that member is not probed again
    in the same solve. This leaves three gaps.

    A single weak member can be missed. After a kept release the walk may have to restart, and the
    restart can put the released bound back at the same point. The bound is then not probed again,
    and the walk can return `kOptimal` at the point where the probe had just found negative
    curvature. Observed on macOS arm64 with Apple Accelerate and on Linux x86-64 with MKL; not
    checked on Windows.

    A weak member can go unnoticed. The walk probes a member only where its computed multiplier is
    at most `qp.optimality_tol` in size. `weak_working_members` counts it up to a larger limit: 10
    times `qp.optimality_tol`, multiplied by the largest entry of `g` and `Hx` where that is above
    1 in size. Rounding can put a multiplier that is exactly zero above these limits, for example
    that of a row with small coefficients: the rounding error in a row's multiplier grows as its
    coefficients shrink. A member above the first limit is not probed, and one above both is not
    counted either. The walk can then return `kOptimal`, labelled `indicated` and with a count of
    0, at a point where the objective still falls once that member is released. Observed on macOS
    arm64 with Apple Accelerate. The same made problems did not show it on Linux x86-64 with MKL;
    not checked on Windows.

    Two weak members can hide a direction together. Releasing one member at a time cannot
    see a direction of negative curvature that needs two members released together. Lean proves
    (statement reviewed) that at these two points the KKT conditions hold with both multipliers
    zero, that releasing either bound alone exposes no negative curvature (in the second example
    each single release shows strictly positive curvature), and that neither point is a local
    minimizer. The two points are examples L1 and L2 of
    [qp-subproblems.md](qp-subproblems.md#what-indicated-does-not-mean) (proofs/lean,
    QpKernelProofs). What the shipped walk does on them, as observed:
    - *Linux x86-64, MKL, clang, Release, reference route, both working-set algebras, started at
      the origin with both lower bounds in the working set:* the walk returns `kOptimal` at the
      origin with both bounds weakly active (two weak working members), its inertia read
      agreeing, labelled `indicated` (never `certified`, never `convex`). Debug on the reference
      route and Release off the reference route
      (`-DHVEN_TEST_ROUTE_REFERENCE_DISPATCH=OFF`) observed the same. From a cold start the walk
      also returns `kOptimal` at the origin, with one bound in the working set and one weak
      member, labelled `indicated`. Pinned by `tests/qp/test_qp_second_order_limits.cpp`.
    - *macOS arm64, Apple Accelerate, Apple clang, Release and Debug:* observed the same on both
      fixtures and both algebras, declared and undeclared convexity, cold and seeded: `kOptimal`
      at the origin, labelled `indicated` (the declaration carried as a diagnostic, not credited).
    - *Windows:* not yet observed.

    *Today:* a `kOptimal` answer labelled `indicated` or `unverified` is not known to be a local
    minimizer of the QP, whichever QP engine gave it. On a walk answer `weak_working_members > 0`
    (one is enough) is a known reason for doubt; a count of 0 is no assurance. The
    semismooth-Newton and interior-point QP engines give no count of their own; an answer of theirs
    that the walk's face refinement has replaced carries the refinement's. No engine labels an
    answer `certified`. Where it matters, solve again from another starting point and compare the
    objectives: a lower one shows that the first answer was not a global minimizer; finding none
    proves nothing.
29. **The walk's near-tie band has no floating-point resolution floor.** Once the cycle-proof
    memory has armed the degeneracy perturbation, each ratio test collects the near-tied blockers:
    every candidate whose remaining slack after the step, `rho = max(0, slack - alpha_min * rate)`,
    is at most a band width `delta`. `delta` is a fixed multiple of the QP's `feasibility_tol`
    times a scale (the bound or row bound, the iterate and, for a bound, a column cap); it has no
    floor tied to the rounding of `slack`. Where `delta` is narrower than one unit in the last place
    of `slack`, membership of a near-tie can be decided by rounding at the last bit, and so can
    whether the perturbation activates: whether the compiler fuses `alpha_min * rate` into the
    subtraction is enough to change it (`CHANGELOG.md`, the removal of the degeneracy arms).
48. **On macOS the walk can need very much memory.** When its matrix is nearly singular and the
    working set is large, the memory of the process can grow by gigabytes during a solve, until the
    machine swaps heavily and macOS ends the process, without a status or an exception. This was
    seen with a low `qp.max_iterations`; leave that option unset with the walk, or use the default
    active-set kernel or the interior-point solver.

### The active-set kernel (the SQP default)

42. **The kernel has different work counts and diagnostics from the walk.** It is the SQP
    default for exact and quasi-Newton Hessians. To get the walk, set the key to false:
    `options.experimental.set("sqp.active_set_kernel", "false")`, with `qp_mode = kWalk`. With the
    key unset, a solve that sets another `qp_mode` gets that engine, and one that sets an option
    only the walk has gets the walk, both as in 0.2.2. The
    [options reference](options-reference.md#sqp-engine-experimental-options-experimental) lists
    these options at the key. The kernel does not read two others, and setting them does not select
    the walk: `linear.dense_policy`, and `advanced.elastic_last_optimal_rung`, which it follows as if
    it were true. `advanced.elastic_witness_start` acts on its first elastic rung alone.

    Factorization and minor-iteration budgets count the engine's own work.
    `advanced.restoration_stall_factorizations` counts minor iterations on the kernel.
    The solver treats a hot start as warm and skips reuse of its factorization. An attached ledger
    gets the solve record but no kernel QP records. The trace emits no `qp.mode` lines for those QPs.
    Only the console says that the kernel ran: its header reads `QP active-set kernel`, and the
    kernel's steps are marked `K`. The iteration record's `mode` is `kWalk`, and the JSON trace
    gives `walk` as the QP mode and the tier. QP dumps omit subproblems with a low-rank
    quasi-Newton part.

    Above `advanced.max_lbfgs_full_memory_dimension` the kernel solves quasi-Newton subproblems
    with a sparse and a low-rank Hessian part. It can be slower than the walk when many variables
    lie strictly between their bounds at the solution. The end check for a way down requires
    exact second derivatives.
    On a nonconvex problem with exact second derivatives the kernel can end at a worse local
    solution than the walk. Measured with exact second derivatives at 80 start points with a
    feasible point, on 16 problems of medium size, where "solved" means `optimal` with all
    residuals recomputed outside the solver: the kernel solved 56 of them and the walk 52; a solve
    reached the lowest objective value known for its problem 32 times with the kernel and 48 times
    with the walk.
43. **The kernel lets at most 3000 variables and rows that are strictly between their sides move
    together.** Where the Hessian couples the variables and more than 3000 have to move, a
    subproblem can end without an answer. The limit bounds memory: the matrices of the reduced
    Hessian take at most 144 MB in one subproblem (2 k^2 doubles for k = 3000), 180 MB with
    `experimental.sqp.certify_second_order`; every other kernel that the solve keeps (elastic
    subproblems, restoration) can hold 36 MB more. Vectors, the factors of the basis and the copies
    of your Hessian are not counted. The solve treats a subproblem without an answer as a failed
    one, so it can fail or take more iterations than with the walk. *Seen:* `min x'Hx/2 - sum x` in
    a box of half-width 10 with a tridiagonal `H` (2 on the diagonal, -0.5 beside it) from 0: with
    3500 variables the walk takes 1 iteration and the kernel 3, none of whose subproblems gets an
    answer (the steps are its last points). With a diagonal `H` the same size is solved in 1.
    With more directions left the solve can fail: on a problem with 10,000 variables, 6,000
    equality constraints and 2,000 inequalities, where no bound and no inequality holds at the
    solution and so 4,000 directions are left, the walk takes 1 iteration. With the kernel no
    subproblem gets an answer, every iteration takes a step to the last point of one, and the solve
    ends with `kIterationLimit` after the 60 iterations it was allowed. The message does not name
    the size limit; the sign is `counters.diagnostics.qp_numerical_exits`, which counts every such
    subproblem, here 60.
    Such a solve can also take very long. Where the Hessian couples the variables, the kernel
    becomes slow well before 3000 variables stay free of their bounds and constraints, and past
    the limit a solve can run for a very long time before it ends, not only fail. No time limit
    is set by default, and the solver uses the same default engine choice at any problem size.
    For a problem with thousands of such variables, choose the walk with
    `options.experimental.set("sqp.active_set_kernel", "false")`, use the interior-point solver,
    or set `common.time_limit_seconds` to bound the run.
46. **With exact second derivatives an `optimal` point can still be left by a combined move.** The
    check at the end looks for a way down by negative curvature. It asks each bound and each row
    that holds with a multiplier of zero alone. It does not look for a step that needs two or more
    of them to move together, so the solve can stop at a first-order point that such a step would
    improve. Problems where many variables can end at the same bound are the likely ones. The
    message then says `second order not verified` ([statuses.md](statuses.md)). *Example:* minimize
    -x y with x and y in [0, 1], started at (0, 0). The solve ends there: the objective does not
    change if x or y moves alone, and falls if both do. *Today:* solve from another start point.
    Quasi-Newton second derivatives (`hessian_mode` `kLbfgsDamped`) can take a path that avoids
    such points, but a solve that starts at one ends there too, and its message has no remark.

## Options and interface

*Planned theme: the next API window (a breaking release; [stability.md](stability.md)).*

30. **`advanced.optimize_line_search_mode` (interior-point)** names a merit function that the
    default acceptance path (`acceptance_mode` `kFilter`) does not read. Only whether it is `kNone`
    matters there; its other values matter under `kClassicMerit`.
31. **Experimental and work-in-progress options.**
    - The options reference labels 56 option rows EXPERIMENTAL or WORK IN PROGRESS, five of them
      WORK IN PROGRESS.
    - The experimental registry holds 26 keys: eight SQP-scope keys with a stored default of off
      (an unset `sqp.active_set_kernel` still selects the kernel: entry 42), and 18
      interior-point keys, eleven of which are on by default since 0.2.1 (the ten boolean keys of
      the default search and `ipm.slack_reset_rule = 2`; CHANGELOG.md).
    - Under `experimental.ipm.gradient_scaling` (off by default) the interior-point engine still
      orders its best iterate (`common.return_best`, `best_iterate`) by the row residuals in its
      own, scaled units. So the point kept can violate your constraints by more than
      `common.feasibility_tol` although a point within it had been seen. *Today:* leave the key
      off, or evaluate your constraints at the returned `x`.
    - `advanced.max_extended_backtracks` (interior-point, default 0) is labeled a retire candidate,
      to be decided together with item 1.
    - What may change, and when, is in [stability.md](stability.md).
32. **Removed enumerator values are refused holes.** `IpmSolvePhaseMode` 1 and
    `SqpRestorationCurvature` 1 are refused by name. The enums keep their integers
    ([stability.md](stability.md)).
33. **A far real bound costs the interior-point default search a few iterations.** The default
    starts every variable-bound and inequality-slack multiplier at 1
    (`experimental.ipm.unit_multiplier_start`, on wherever the monotone barrier schedule runs), so a
    real bound's complementarity product starts at its distance, and the monotone schedule waits
    for it to come down. On the test problem of `HugeRealBound.*`
    (`tests/solver/test_infinite_bound.cpp`) one inactive bound at 1e2 costs 1 more iteration, at
    1e4 2, at 1e6 3, and from 1e8 up to the largest double 4: the multiplier clamps cap the cost.
    *Today:* give a bound meant as "none" as an infinity, or at or beyond `common.infinite_bound`
    (1e20), where it is absent; setting the key false restores the v0.2.0 start, under which a far
    bound costs nothing.

## Tooling and interfaces

34. **The QP replay programs run dense-off.** The test-side replay programs build the QP engine with
    `DensePolicy::kNever`, while the SQP's default `linear.dense_policy` is `kAuto`. A replayed QP
    can therefore take a different linear-algebra path from the production solve. *Today:* set
    `linear.dense_policy = kNever` on the solve you want to compare.
35. **No modelling-language interfaces.** There is no AMPL `.nl` driver, JuMP or Pyomo interface,
    and no Python bindings (`bindings/` is empty). Without second derivatives, the only mode is
    the SQP's `SqpHessianMode::kLbfgsDamped`, which switches to full-memory damped BFGS at or below
    `advanced.max_lbfgs_full_memory_dimension` (default 400).
36. **Results can differ from run to run with more than one linear-algebra thread.** With several
    threads the backend need not add up its sums in the same order in every run, so the last digits
    of a result can differ. On an ill-conditioned or degenerate problem that can change the path of
    the solve, the iteration counts and occasionally the final status.
    - *macOS arm64, Apple Accelerate:* observed with the active-set walk.
      Repeated runs of one program on one QP did not all end with the same status; with one thread
      they did.
    - *Linux and Windows, Intel MKL:* the same is possible in principle; not measured for this entry.
    - With MKL, the active-set kernel (the SQP default) factors the reduced Hessian, exact or
      quasi-Newton, with the library's dense Cholesky at `common.threads`, so its results can depend
      on that count as well.

    *Today:* use one thread where runs must agree.
    - With MKL, set `common.threads = 1`. Both engines default it to 0: the interior-point engine
      then chooses the smaller of `HVEN_DEFAULT_IPM_THREADS` (8) and the physical cores the process
      may use, while the SQP engine leaves the choice to `MKL_NUM_THREADS`. The interior-point
      engine also has `linear.conditional_reproducibility`, MKL's own mode for reproducible
      factorizations at a fixed `common.threads`; it needs `linear.dense_policy = kNever` and
      `linear.ordering = kNestedDissection` (the default). Do not expect the same digits after a
      change of `common.threads`, and results repeat across machines only with a count that is
      set: hven hands the count the factorization runs on, which is at most 6, to MKL as the count
      to reproduce. You can set any count; that MKL's sparse factorization uses at most 6 threads of
      it is explained in [concurrency.md](concurrency.md#how-many-threads-a-factorization-uses).
    - On macOS, set the environment variable `VECLIB_MAXIMUM_THREADS=1` before the program starts,
      and `common.threads = 1` as well. The sparse factorization takes its count from the variable;
      before macOS 15 the interior-point engine overwrites the variable with `common.threads`
      (as the code reads; not observed).

    One thread removes this cause, not every difference: the last digits, and in rare cases a
    counter, can still differ between two runs ([concurrency.md](concurrency.md),
    [testing.md](testing.md)).
37. **No support for `-ffinite-math-only` in a program that links hven.**
    The flag (contained in `-ffast-math` and `/fp:fast`) is not supported in any translation unit
    linked into the same program, also not in one that does not include hven. Infinity is a value of
    hven's interface (unbounded sides, absent counters, unset radii). Compiling with
    `-ffast-math -fno-finite-math-only` is supported. This is about compiling only: `-ffast-math` at
    the link is a separate matter, because it can switch on the flushing of subnormal numbers for the
    whole process.
    Under the flag a compiler may assume that no value is infinite or NaN. clang then leaves a member
    unwritten whose default is a call of `std::numeric_limits<double>::infinity()` or `quiet_NaN()`:
    it holds whatever was in memory before. A test for infinity or NaN may be answered wrongly.
    - *Written so that the compilers we tried keep them, a defence and not a promise:* the infinite
      defaults of `QpOptions::trust_region_radius`, `VariableBound::lower` and `VariableBound::upper`.
    - *Not changed:* 34 members of result and record types whose default is NaN or infinity, among
      them `f`, `stationarity`, `feasibility` and `complementarity` of a result, the members of
      `IpmConvergence`, `SqpConvergence` and `IterationSnapshot`, and `ipqp_alpha_p_min` and
      `ipqp_alpha_d_min` of the counters. hven fills them in a solve; one that your program builds
      itself is undefined until a solve is assigned to it.
    - *Not changed:* hven tests vectors for NaN and infinity with inline functions of Eigen. A program
      file that uses Eigen and is compiled with the flag can supply the copy that the linker keeps for
      hven's calls too; we saw this with clang at `-O0`. That copy calls a vector with NaN finite. We
      have not seen a wrong answer of hven from it.
    - *Not changed in your program's own calls:* two inline functions that test for infinity.
      `materialized_bound_digest` can give declarations with different unbounded sides the same
      digest, and `counter_absent_at_pos_inf` can take a value for an absent one or the reverse. hven
      itself no longer calls them: a linker may use your program's copy of an inline function for the
      library's calls too, and `IpmSolver` could then accept a warm start taken on a problem with
      other unbounded sides, or refuse one that fits.

    *Today:* compile every file of the program without the flag, or add `-fno-finite-math-only`
    behind `-ffast-math`.

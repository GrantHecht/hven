# Migrating to the 0.2 interface groups (M8)

The approved interface design (`docs/notes/2026-11-m8-ap5-interface-design.md`)
lands in groups G1-G7. It names no migration-guide location, so its migration
lines collect here, one section per group, each line in the M6 guide's form:
before, after, rewrite. Groups not yet landed have no section.

## G1 -- the stop token and one `StopReason`

New, no rewrite needed:

- `hven::StopSource` / `hven::StopToken` (`<hven/core/stop.h>`, also in the
  umbrella `<hven/hven.h>`): a cooperative stop request.
  `StopSource::request_stop()` may be called from any thread, lock-free.
- `SolveBudget::stop` (a `StopToken`, default empty): hand one to a solve to be
  able to stop it. The solve ends at its next iteration boundary with
  `SolveStatus::kInterrupted` and `StopReason::kStopRequested`, returning the
  current iterate. A token is per solve: an already-requested source stops the
  next solve at its first boundary.
- `SolveResult::stop_reason` (`StopReason`), on both engines' results.
- `StopReason::kStopRequested`.

Breaks:

| before | after | rewrite |
|---|---|---|
| `hven::IpmStopReason`, `hven::SqpStopReason` | `hven::StopReason` (their union, one vocabulary for both engines) | rename the type; values below |
| `ipm_solver.last_stop_reason()`, `sqp_solver.last_stop_reason()` | removed | `result.stop_reason`; after a solve an exception escaped, `solver.last_result().stop_reason` (`StopReason::kException`) |
| `IpmStopReason::kInterrupted`, `SqpStopReason::kInterrupted` | `StopReason::kCallbackStop` | rename; a token stop is the separate `StopReason::kStopRequested` |
| `IpmStopReason::kIterationLimit`, `kWorkLimit`, `kTimeLimit` | `StopReason::kNone` | read `result.status` (`kIterationLimit`, `kWorkLimit`, `kTimeLimit`): the kNone rule is "the status names the cause" on both engines now |
| every other `IpmStopReason::kX` / `SqpStopReason::kX` | `StopReason::kX` | rename the qualifier |
| `IpmPhaseReport::stop_reason` of type `IpmStopReason` | `IpmPhaseReport::stop_reason` of type `StopReason`, same kNone rule | as the three rows above |
| `to_string(IpmStopReason)`, `to_string(SqpStopReason)` | `to_string(StopReason)` | rename; spellings below |
| trace `ipm.phase.exit` key `stop_reason`: `iteration_cap`, `work_limit`, `time_limit`, `interrupted` | `none`, `none`, `none`, `callback_stop`; new `stop_requested` | a trace reader that branched on the old strings reads `status` for the three limits and `callback_stop` for the callback's stop |
| interior corpus CSV (`hven_sqp_corpus --engine interior`) column `stop_reason` | the same map as the trace key | baselines re-derived through the declared column map (`bench/baselines/2026-11-m8-ap5-g1-ipm-leg/`) |
| SQP: a callback `kStop` on row `k` was honoured at row `k+1`'s exit (one more step taken) | honoured right after row `k` when `k` records an accepted step: the step is not committed, the history ends on row `k` (`qp_solved == true`, `history.size() == counters.major_iters`), the result is row `k`'s point. On any other row, unchanged (the next exit test, at the same point) | a consumer that indexed `history[counters.major_iters]` after a callback stop reads `history.back()` (SqpCounters' note already says so) |
| `SolveBudget` was trivially copyable | it carries a `StopToken` (a `shared_ptr`), so it is no longer trivially copyable and no longer a literal type: it cannot be a `constexpr` object, and `memcpy`-style copies are invalid | still an aggregate, and `SolveBudget{cap, minors}` still compiles at run time; build a `constexpr` budget's members separately, or make the object `const`/non-constexpr |
| `ipm_solver.last_stop_reason()` read from inside the iteration callback (mid-solve) | removed with no G1 replacement: `result.stop_reason` exists only once the solve returns, and `IterationEvent` carries no stop reason | none in G1; a callback that needs to know why an earlier phase ended reads `status` on the returned result |
| `StopReason` integer values | renumbered against BOTH old enums (table below) | never persist or compare the integers across the change; compare enumerators, or `to_string` |
| IPM: `kStageStalled` / `kRestorationLocallyInfeasible` recorded beside a converged status (a stall at an acceptable iterate resolves `kAcceptable`) | `result.stop_reason` and the phase's `stop_reason` read `kNone` whenever the status is `kOptimal` or `kAcceptable` | read `status` first |

The integer values, old to new (`IpmStopReason` / `SqpStopReason` to `StopReason`):

| enumerator | `IpmStopReason` | `SqpStopReason` | `StopReason` |
|---|---|---|---|
| `kNone` | 0 | 0 | 0 |
| `kCallbackStop` (was `kInterrupted`) | 4 | 1 | 1 |
| `kStopRequested` | -- | -- | 2 |
| `kException` | 10 | 2 | 3 |
| `kNonFiniteStart` | 7 | 3 | 4 |
| `kNonFiniteIterate` | 8 | 4 | 5 |
| `kEvaluationFailure` | 9 | -- | 6 |
| `kStageStalled` | 3 | -- | 7 |
| `kRestorationLocallyInfeasible` | 2 | -- | 8 |
| `kSubproblemFailure` | -- | 5 | 9 |
| `kInconsistentEqualities` | -- | 6 | removed (no engine produced it) |
| `kRestorationRefused` | -- | 7 | 10 |
| `kRestorationNonFinite` | -- | 8 | 11 |
| `kRestorationNoClaim` | -- | 9 | 12 |
| `kRestorationFailed` | -- | 10 | 13 |
| `kIterationLimit`, `kWorkLimit`, `kTimeLimit` (1, 5, 6; IPM) | 1, 5, 6 | -- | folded into `kNone` |

A token stop is told from a callback stop by the message's `s` (`token` / `callback`) on the
two stop kinds, `stop_at_iteration` and `stop_skipping_phases` (console: "stop requested;
remaining phases skipped" against "callback stop honoured; remaining phases skipped").

## G2 -- recovery-aware stop

Mechanics behind `SolveBudget::stop` and the callback's `kStop` inside feasibility
restoration. Interior-point: the token is polled at the top of every iteration,
restoration iterations included; the point restoration was entered from is stashed
at entry (only when a token that can fire is installed), and a callback `kStop` on a
`recovering` event instead returns the point that event showed. SQP: the token is
forwarded into the restoration sub-solve, which polls at its own boundaries; a
callback `kStop` on a depth-1 row is forwarded the same way (under
`CallbackScope::kIncludeRestoration`); the entry point is stashed only when one of
the two can reach the sub-solve. Open for the API revisit: the two engines differ on a
callback `kStop` on a recovering event (interior-point returns the shown point, SQP
the entry point).

New, no rewrite needed:

- `IterationEvent::recovering` (`bool`, declared right after `iteration`): the
  event's point is inside feasibility restoration. Interior-point: restoration
  is in place, so its rows are part of `iterations` and are delivered (under
  either `CallbackScope`) with the flag set; `f` and the three diagnostics are
  NaN there. SQP: `depth >= 1` (those rows exist only under
  `kIncludeRestoration`). A consumer that plots caller-space quantities filters
  on it. Interior-point: the point a token stop returns from inside restoration is
  the last non-recovering event's, also at the stall door (that iteration is
  popped before dispatch).
- `SolveResult::returned_pre_restoration_point` (`bool`, beside
  `returned_best_iterate`): true when the returned point is the one feasibility
  restoration was entered from, because a stop cut restoration short (token, or a
  callback `kStop` on an SQP restoration row). Only with `kInterrupted`. The
  `message` suffix stays; read the field, not the text.

Behaviour changes (stop path only; a solve nobody stops is bitwise unchanged):

| before | after | rewrite |
|---|---|---|
| IPM: a `SolveBudget::stop` request landing while restoration (proximal or nested l1) was active returned the restoration iterate | returns the point restoration was entered from (taken before the entry's multiplier initialisation: its `x`, `lambda`, `z`, `f`, diagnostics and `g`), and `message` ends "; returned the point before feasibility restoration". A callback `kStop` on a `recovering` event is unchanged: the point that event showed | a consumer that read `result.x` after a token stop as "the iterate restoration was working on" reads it as the last non-restoration point; filter on `IterationEvent::recovering` to tell which kind of point a callback is being shown |
| IPM: the `warm_start` of such a stop | the entry point's, with no polish extension (the same conservative capture every restoration-flagged exit takes) | none |
| SQP: a stop (callback `kStop` on a depth-1 event, or a requested token) inside the restoration sub-solve returned the restored point `x_r` (or resumed first and stopped at the next major) | the token is forwarded into the sub-solve; a stop that cuts the sub-solve short ends the solve `kInterrupted` at the point restoration was entered from (the requesting major's iterate and multipliers), never resumes, earns no certificate, and sets `returned_pre_restoration_point` | a consumer that read `result.x` after such a stop as the restored point reads the requesting iterate; the sub-solve's own point is no longer returned |
| SQP: a callback `kStop` on the restoration sub-solve's converged terminal row exited `kInterrupted` around the certificate it had earned | converged beats stop inside the sub-solve, so the stop is a no-op for it: the exit is the unstopped run's (`kInfeasible` at `x_r`, `infeasibility_certified`, `(x, lambda, z)` the certificate), as the token already behaved on that row. When that phase instead resumes (a feasible restored point), the latched stop ends the solve at the restored point at its next boundary, `returned_pre_restoration_point` false | a consumer that treated `kInterrupted` + `infeasibility_certified` as the pair for this row reads `kInfeasible`. Since 0.2.3 this holds only where the phase claims no infeasibility: where it would, the second-order check is due, and the stop in force ends the solve `kInterrupted`, not certified |
| SQP: a token stop during restoration took effect only when the sub-solve returned (G1's interim note) | takes effect at the sub-solve's own next boundary | none; the interim caveat is gone |
| the interior-point `set_iteration_callback` documentation called nested l1 restoration "silent" | corrected: restoration is in place and its rows are delivered with `recovering` set | none |
| `IterationEvent` positional aggregate initialisation | `recovering` is the second member, so a positional `IterationEvent{iteration, phase, ...}` shifts by one | use designated initialisers, or insert `false` after `iteration` |

## G3 -- best-so-far, `kStopReturnBest`, `snapshot()`

Observational: nothing here moves a trajectory, a counter or a status. Everything is
new, so there is no rewrite.

- `IterationSnapshot` (`<hven/solver/solve_result.h>`): an owning copy of an
  `IterationEvent`, with the event's field names (`iteration`, `recovering`, `phase`,
  `depth`, `f`, the three diagnostics, `step_norm`, `radius`, `mu`, `x`, `lambda`, `z`,
  `elapsed_seconds`) plus `g`, the row values in `lambda`'s row space. `snapshot(event)`
  is a deep copy of what the event's payload mask delivered (`g` is left empty: an event
  carries no row values). It never aliases engine storage, so another thread may read it
  and it survives the solve. The vectors are empty and the diagnostics NaN where the
  event delivered none.
- `SolveResult::best_iterate` (`std::optional<IterationSnapshot>`): the best iterate
  the solve visited, with `x`, `lambda`, `z`, `g`, `f` and the three diagnostics
  filled. Present when the tracker was armed and the solve did not end `kOptimal` or
  `kAcceptable` (or the best was substituted for the primary point, whatever the
  status); otherwise `nullopt`. **Armed** when a return-best option is on
  (`IpmOptions::return_best`, `SqpOptions::return_best_on_max_iterations`), an
  iteration callback is installed, or `SolveBudget::stop` can fire. Best by the
  one shared ordering (see G-RB): interior-point over the last phase that ran, never a
  restoration iterate; SQP over the caller's own solve, never a restoration sub-solve's row. Tracking
  copies and never steers: an armed solve is the unarmed solve, counter for counter.
  The cost is O(n+m) per improving iterate, none when unarmed.
- `CallbackAction::kStopReturnBest`: stops as `kStop` does, and the returned primary
  point is `best_iterate` (`returned_best_iterate == true`, `message` ends "; returned
  the best iterate"). With no best recorded the result is `kStop`'s and
  `returned_best_iterate` is false. A token stop returns the current iterate as before
  and reports the best in `best_iterate` only. Interior-point: on a stop the current
  point is scored into the tracker first (the ordinary tracking runs after an
  iteration's step, which a stop never reaches), so a stop at an improving point
  returns it. On a `recovering` event it returns the best, not the restoration point
  the callback was shown. SQP: on a depth-1 event it returns the parent's best, not the
  restoration-entry point a `kStop` gets (`returned_pre_restoration_point` false).
  Converged beats stop, as for `kStop`.

Per-field notes on `best_iterate`: `iteration` is the iterate's own row/iteration
index (SQP: its `history` index; interior-point: the per-phase index); `step_norm`
and `phase`/`depth`/`radius`/`mu` are those of its own event; `elapsed_seconds` is the
time the iterate was reached. THE DIAGNOSTICS CONTRACT (every carrier): the event's,
the best iterate's and the primary's `stationarity`, `feasibility` and `complementarity`
are measured in the CALLER's variables and units under every scaling (none, row, column,
both; interior-point: its objective scale), at the multipliers that carrier exports -- the
best iterate's at its sign-repaired `lambda`, an event's at the prices the engine held. Where
`best_iterate` describes exactly the primary point (`x`, `lambda`, `z` and `g` equal, as on
every unscaled `returned_best_iterate` solve), its three diagnostics ARE the primary's
stored values; a best iterate and the event it came from, at the same prices, carry one
stored value likewise. Otherwise they are measurements of a different point or different
multipliers: on a scaled SQP solve the primary is re-measured on the caller's model (its `z`
can then differ from `best_iterate`'s in the last digits, and so can the diagnostics). The
primary `f` and `best_iterate.f` also differ in an interior-point phase that is not
objective-bearing: `best_iterate.f` is NaN (nothing measured the objective there) while the
primary `f` is the objective evaluated at the returned point. (Before the 0.2.0 fix a
column-scaled SQP solve's events and best iterate measured them in the engine's scaled
variables, and an SQP best iterate at the prices before the sign repair.)
Pinned by: `BestIterate.SqpScaledBestIterateEqualsItsEventsSnapshot`,
`BestIterate.SqpBestIterateInequalityMultipliersAreSignCorrect`,
`BestIterate.TheReturnedPointsDiagnosticsAreOneStoredValue`,
`Limits.AWorkLimitExitFollowsTheSharedReturnBestRule`,
`ExitDoorWalk.EveryExitDoorOfBothEnginesKeepsTheCountIdentity`,
`CallerUnitDiagnostics.SqpEventsRecordsAndResultUnderEveryScaling`,
`CallerUnitDiagnostics.SqpBestIterateAndReturnedPrimaryUnderEveryScaling`,
`CallerUnitDiagnostics.SqpBestIterateIsMeasuredAtItsSweptPrices`,
`CallerUnitDiagnostics.IpmCarriersUnderObjectiveScale`.
`returned_best_iterate` implies `best_iterate` is set, on both engines, `kAcceptable`
exits included; the SQP engine's `best_iterate` inequality multipliers carry the same
sign repair as the primary's.

Not in this group (arrive with the payload group): `g`, `violation`, `z_lower` and
`z_upper` on `IterationEvent`, the `IpmIterationInfo`/`SqpIterationInfo` blocks, and the
matching `IterationSnapshot` fields. `IterationSnapshot` mirrors the event as it is
today.

## G4 -- stops inside an iteration

A requested `SolveBudget::stop` is now also seen inside an iteration, at the two
places where abandoning the work loses nothing: interior-point, between
inertia-correction attempts; SQP, once the major's subproblem is built and in the
minor loop of that subproblem (walk, SSN or IPQP, the SSN warm grade the IPQP chain
routes to, and the L-BFGS lift that wraps any of them) and of its elastic re-solves,
before any trial point is evaluated. These are not stop points: the line search, the
second-order correction's re-solve, the watchdog, the SQP cap retry
(`qp_iteration_limit_retry`, never armed) and the interior-point dense guard's re-run of
the inertia ladder; a request made during them is honoured at the next boundary. A
solve without a token is unchanged, and so is one whose token is never requested.

After an SQP stop inside a subproblem, the warm-start export can differ from a stop at
the top of the same major. Its hot handle is the state the abandoned solve left the
walk engine in, so a later solve may forfeit the hot start and start warm. Two
counters/stamps follow the abandoned subproblem rather than the previous major:
`counters.start_level_used` (major 0 only: what the abandoned first subproblem
observed) and the export's dual-regularization stamp (the walk configuration the
abandoned subproblem was dispatched at). Neither moves the returned point, its
multipliers or its history row. A stop that arrives after the subproblem is built but
before a kernel starts leaves both as a top-of-iteration stop does.

With G3's best tracker. An intra-iteration stop is a token stop, so it never substitutes
the best iterate; `best_iterate` is published as at any stop (the tracker is armed
whenever a token can fire). Interior-point: a stop between ladder attempts scores the
iteration's start point into the tracker once, in the same exit as the iteration-top
stop, so both publish the same `best_iterate`. No `kStopReturnBest` can be pending
there: the callback ran before the iteration-top poll, which would have taken it. SQP:
the abandon is labelled the token's before the abandoned row's event fires, so a
`kStopReturnBest` answered on that row is what it is on the exit test's token-stopped
row, a no-op (`x_k` is returned, `returned_best_iterate` false). Inside the restoration
sub-solve, the same answer on the sub-solve's abandoned row (a depth-1 event) takes
G3's depth-1 rule, as on its exit test's row: the parent's best is returned with
`kCallbackStop`.

Behaviour changes (stop path only):

| before | after | rewrite |
|---|---|---|
| IPM: a token requested while the inertia ladder ran was seen at the next iteration's top, after the iteration's step | the iteration is abandoned between ladder attempts and the solve returns the point it started from, the same result (point, multipliers, diagnostics, `g`, warm start, message) as a stop at that iteration's top; the ladder's factorizations already spent are counted in `work.factorizations`. Inside restoration the G2 rule holds: the point restoration was entered from | none |
| SQP: a token requested while a subproblem was being solved was seen after the major's trial, at the next exit test or the post-push poll | the subproblem is abandoned and the major records the row for its own iterate `x_k` (`qp_solved == false`, the exit test's row shape), whose event fires; the solve returns `x_k` with `history.size() == counters.major_iters + 1` (the abandoned major is not counted; its work is: factorizations in `counters.factorizations`, minors where a handed-off subproblem's go -- `qp_minor_iters` for the walk, `ssn.ssn_iters` and `ipqp.ipqp_iters` for the tiers). The abandoned kernel leaves through its iteration-budget exit, so a stopped SSN or IPQP subproblem is counted (and, under a trace, reported) as a budget escape; it is not counted as a routing destination (`ipqp_to_ssn`, `ipqp_to_refine`), so the IPQP routing partition (`IpqpCounters::ipqp_to_walk`'s note) holds over the subproblems that were not abandoned. Inside the restoration sub-solve the G2 rule holds: the point restoration was entered from (the parent's best instead under a depth-1 `kStopReturnBest`, as above) | a consumer that expected the last row of a token-stopped solve to carry a solved subproblem reads `qp_solved` |

## Zero-step short-circuit (driver numerics, not an interface change)

The SQP driver's zero-step short-circuit (KLV Algorithm 2's `||d|| = 0`: accept an
unjudged step the subproblem answered with p = 0) now reads the QP kernels' own no-motion
tolerance, `qp_no_motion_tol(qp.feasibility_tol, ||p||inf)` (default 1e-9), instead of the
fixed `1e-12 * max(1, ||x||inf)` it used before. `kZeroStepScale` (1e-12) remains the
L-BFGS pair-skip scale only.

Why the short-circuit exists: the convergence test measures stationarity with the iterate's
current multipliers, refreshed only on an accepted step. At a point where the subproblem's
answer is p = 0 the QP has just priced the exact multipliers, yet the funnel rejects the
zero step on rounding alone (pred_df and actual decrease are both noise), the multipliers
are thrown away and the radius halves forever. Measured on the restoration phase's own
feasibility problem entered at an infeasible stationary point: 64 consecutive rejections.

Why 1e-12 was wrong: the walk counts a step within `feasibility_tol * max(1, |x|)` as no
motion and snaps onto it, so its answer at such a point is only determined to that scale.
A platform whose rounding leaves 1e-10 where another leaves exactly 0 (macOS/Accelerate
returned 1.07e-10 inside the restoration sub-solve on the T7F1 and T3 fixtures; MKL
returned 0) put the noise step between the two thresholds: the driver judged it, the
funnel rejected it 34 times, the multipliers were discarded, the trust region collapsed
and the solve ended kNumericalError uncertified. The driver now agrees with the kernel.

The old argument ("four to six decades tighter than kkt_tol, so a zero step cannot move any
residual the driver measures") is restated for 1e-9: it is three decades below the default
kkt_tol (1e-6). An accepted zero step moves x by at most that, so any residual it moves is
moved by at most ||A|| * 1e-9, below the 1e-6 tolerance the driver tests against. The walk
is the only kernel with a no-motion test; SSN and IPQP answers are accurate to the same
`qp.feasibility_tol`, so one definition serves all three modes. The scale is the step's own
size, as in the walk (whose iterate is the step): for a step under the tolerance the
tolerance is absolute, `qp.feasibility_tol`.

## Walk kOptimal's row contract (M8)

The QP walk's `kOptimal` promises that every equality row and every working inequality row is within 1x of
`row_tolerance(row_scale, lambda)` (the tolerance still includes the `dual_mu * |lambda|` footprint). The 10x margin
(`kInfeasibilityMarginFactor`) stays only as the evidence margin of the `kInfeasible` classifier.

Why: the KKT-point test reused the classifier's 10x predicate, so a point with a row 1x to 10x off was certified where
it stood, and nothing downstream repaired it (a gray-zone row carries complementarity near 1e-9 and stationarity at
rounding, so the terminal polish's entry test stayed closed). YORKNET qp5 on an Intel AVX-512 runner read row 246 at
6.88x. A flat-normal synthetic (n = 2, H a projector onto null(a), seed k floor units off the row) reproduces it
for k = 1.5, 3, 6.9, 9.5.

What changed (`src/qp/walk/walk_engine.cpp`):

- `polish_footprint_open` gained a third disjunct, any equality or working row past `row_tolerance`
  (`worst_row_ratio > 1`). A row-triggered entry floors the acceptance test's stationarity comparison at
  `kTerminalPolishStatFactor * opt_tol`, so an incumbent whose stationarity is at rounding cannot veto the candidate
  that fixes its rows.
- A KKT point with nothing to drop and a row past 1x takes the pass's ordinary step instead of certifying (at most one
  consecutive hold; the polish repairs what a step cannot). The hold sits at the terminal site only. Moving the 1x
  requirement into the per-pass stationarity test itself changed mid-walk drop decisions and sent ACOPP118 qp1 (border)
  to the iteration cap at 4710 minors; see `docs/notes/data/2026-11-m8-kopt-1x/`.
- `worst_structural_violation` and `violation_is_structural` keep the 10x: they are the infeasibility classifier
  (terminal classification and its refinement re-reads, the equality-drift check, the certificate's bound half).
- New counter `optimal_row_gray_exits` (`QpCounters`, `SqpCounters`, trace key after `dense_factorizations`):
  kOptimal exits whose worst row is still past 1x. 0 is the contract; a later census decides whether a nonzero count
  becomes a hard `kNumericalError` refusal.

Round 2 (M8; `docs/notes/data/2026-11-m8-kopt-1x-r2/`). On an Intel AVX-512 runner YORKNET qp5 still certified
row 246 at 6.88x, so the repair paths changed (no hard `kNumericalError` gate; that waits for a census that finds the
gray zone empty):

- The polish's acceptance also reads each side's `worst_row_ratio` with its OWN multipliers and requires the
  candidate's to be within `max(1, incumbent's)`; a row-triggered entry prefers a stage-1 candidate within 1x and
  falls back to stage 1 as it was if stage 2 adopts nothing. (A re-priced multiplier set shrinks the `dual_mu*|lambda|`
  footprint and used to expose a row the incumbent's covered.)
- The gray hold is spent only by an ordinary step that runs; a rank-repair or border-retreat `continue` leaves it.
- After polish adoption, refusal or revert, the 1x ratio is re-read with the final multipliers; past 1x the walk
  goes back for one ordinary step (the next KKT point holds), at most `kGrayReturnBudget` (16) times per solve, then
  certifies and counts `optimal_row_gray_exits`.
- The verdict-site face refinement keeps the classifier's 10x target and trigger. A 1x target was built and measured
  and not enabled: run at a gray row it changed whole SQP trajectories (ACOPP30 615 -> 2494 minors), and asked for at a
  structural dead end it moved the classifier's refined point (a T7 pin: 9 -> 10 steps, residual 2.943e-4 -> 2.981e-4).
  A refined point that certifies past 1x is covered by the return above.
- The row contract reads a working INEQUALITY row one-sided (violation only): the first fix's read counted the slack of
  a zero-multiplier working row as a violation (ratio 1e8 on CRESC4 at a point 415 inside its row), so its hold and its
  gray-exit counter fired on points that were primal feasible.

Consumers: `QpCounters`/`SqpCounters` gain one trailing field (aggregate initialization by position, trace keys by
name); a walk subproblem's route can differ by a step where a row sat between 1x and 10x.

## G5 -- the widened payload

Every addition is delivered only to a callback that asks for it, so nothing here moves a
trajectory, a counter or a status. The four engine-specific top-level optionals of
`IterationEvent` move into one block per engine.

New, no rewrite needed:

- `IterationPayload::kConstraints`: `IterationEvent::g` (the row values at `x`, the
  definition of `SolveResult::g`: a free Nlp row reads NaN) and `IterationEvent::violation`
  (the row violation, `>= 0`, 0 on a free row: `|c_E|` on an equality row, the positive
  part of the violated side on an inequality or range row), both in `lambda`'s row space.
- `IterationPayload::kBoundMultipliers`: `IterationEvent::z_lower`, `z_upper`, declared
  width, both `>= 0`, with `z_lower - z_upper == z`. Interior-point: the engine's own
  per-side multipliers, divided by the objective scale and scattered as `z` is (equal to
  `z` to rounding; an eliminated or fixing-row coordinate takes the sign split of its
  `z`). SQP: the sign split of `z` (exact).
- `IpmIterationInfo` (`IterationEvent::ipm`): `phase`, `mu` (both moved, below), and the
  facts of the step that REACHED the iterate: `alpha_primal`, `alpha_dual`,
  `regularization_primal` (the inertia-correction delta of that step's factorization,
  `IpmIterate::h_pert`), `regularization_dual` (the constraint-row shift: the proximal
  mode's `delta_c`, or the classic ladder's when it engaged one; 0 if none),
  `inertia_corrections` (`h_facs`, -1 when the direction came back non-finite),
  `line_search_trials`. At a phase's first iterate the alphas are NaN and the rest 0 (as
  `step_norm` is 0). The two regularizations are the engine's KKT values, at its
  objective scale.
- `SqpIterationInfo` (`IterationEvent::sqp`): `depth`, `trust_radius` (both moved, below),
  `violation_l1` (h(x), the funnel's measure), `regularization_dual` (`SqpIterate::mu`; the
  same name and quantity as the interior-point block's, both at the engine's objective
  scale while `IpmIterationInfo::mu` is at the caller's),
  `qp_solved`, `qp_status`, `qp_minor_iterations`, `active_set_size` (active rows plus
  active lower and upper bound sides), `verdict`, `elastic` -- the subproblem solved AT the
  major's point, the row's own columns (caller units on a scaled solve).
- Exactly one of `ipm`/`sqp` is engaged. Both are delivered under every mask (copies only).
- `IterationSnapshot` mirrors the event: `row_violation`, `z_lower`, `z_upper`, `ipm`, `sqp`
  added; `snapshot(event)` copies every view the mask delivered, `g` included (it is no
  longer left empty). `SolveResult::best_iterate` fills every vector (`x`, `lambda`, `z`,
  `g`, `row_violation`, `z_lower`, `z_upper`) and its own event's engine block.

Two notes on the event rows. The SQP engine composes `g`/`row_violation` whenever the mask
asks for them and the point was measured, so a problem whose rows are all free (an Nlp with
`m > 0` and no bounded row) still gets `m` NaN values and zero violations, as IPM events,
`SolveResult::g` and `best_iterate` do. `SqpResult::best_iterate.lambda` carries the export
boundary's sign repair of the inequality prices and may differ from the lambda of its own
event.

Where the new views are empty: outside their mask bit; on an interior-point `recovering`
event (no caller-space evaluation of a restoration iterate exists; `x`, `lambda`, `z` are
still delivered); on an SQP row with no finite measurement (`g`, `row_violation`). On an SQP
depth-1 event they are the restoration sub-problem's own (its rows, its variables, elastic
ones included), as `x` and `lambda` already were; on a column-scaled solve the first n
entries of `z_lower`/`z_upper` are in caller units, as `x` and `z` are.

`step_norm` and the engine blocks keep each engine's timing (design section 3.1, C5):
interior-point, the step that reached the point (the event fires before the iterate
factorizes); SQP, the step taken from it and the subproblem solved at it (the event fires
once that subproblem is solved, so the event, the `history` row and the `sqp.major` line
stay one row). An `IterationSnapshot` and `best_iterate` carry the same quantity as the
event on the same engine.

Breaks:

| before | after | rewrite |
|---|---|---|
| `IterationPayload::kAll` == `kVectors \| kDiagnostics` | `kAll` adds `kConstraints \| kBoundMultipliers` | a consumer that wants exactly the old payload passes `kVectors \| kDiagnostics` |
| `set_iteration_callback(cb)` (default mask `kAll`) | default mask `kVectors \| kDiagnostics` (public as `hven::kDefaultIterationPayload`), the old `kAll` payload; `iteration_payload()` reads the same when no callback is installed or after a clear / an empty callable | none for the delivered payload; a test that compared `iteration_payload()` with `kAll` after a default attach or a clear compares with `kVectors \| kDiagnostics` |
| `IterationEvent::phase` | `IterationEvent::ipm->phase` | `e.phase.value_or(d)` -> `e.ipm ? e.ipm->phase : d` |
| `IterationEvent::mu` | `IterationEvent::ipm->mu` | as `phase` |
| `IterationEvent::depth` | `IterationEvent::sqp->depth` | `e.depth.value_or(0)` -> `e.sqp ? e.sqp->depth : 0` (or read `e.recovering`, which is `depth >= 1` on the SQP) |
| `IterationEvent::radius` | `IterationEvent::sqp->trust_radius` | as `depth` |
| (G5 development name) `SqpIterationInfo::dual_regularization` | `SqpIterationInfo::regularization_dual`, the interior-point block's name for the same quantity | rename; never in a tagged release, listed for consumers that tracked `m8` |
| `IterationSnapshot::{phase, mu, depth, radius}` | `IterationSnapshot::ipm`/`sqp`, as on the event | as on the event |
| `IterationEvent` member order: `iteration, recovering, phase, depth, f, stationarity, feasibility, complementarity, step_norm, radius, mu, x, lambda, z, elapsed_seconds` | `iteration, recovering, f, stationarity, feasibility, complementarity, step_norm, elapsed_seconds, x, lambda, z, g, row_violation, z_lower, z_upper, ipm, sqp` | designated initialisers in the new order; the seven `Eigen::Ref` views have no default and must all be bound |
| `IterationSnapshot` member order | `iteration, recovering, f, stationarity, feasibility, complementarity, step_norm, elapsed_seconds, x, lambda, z, g, row_violation, z_lower, z_upper, ipm, sqp` | designated initialisers |
| `best_iterate->lambda`/`g` mapped into the row space by `Problem` from private engine blocks | composed by the engine with the event's own row map, as an event's are | none; an internal (detail) route with no `Problem` now gets the engines' `[lambda_e; lambda_i]` / `[c_E; c_I]` concatenation, as its events do, where it got empty vectors |

Amendment (AP-4 G7): this group introduced the row violation under the name `violation`; the
name is `row_violation` from AP-4 G7 on, and the text above uses the new one. Before and after:

| before (G5) | after (AP-4 G7) |
|---|---|
| `IterationEvent::violation` | `IterationEvent::row_violation` |
| `IterationSnapshot::violation` (and `SolveResult::best_iterate->violation`) | `IterationSnapshot::row_violation` (and `best_iterate->row_violation`) |
| `IterationEvent` / `IterationSnapshot` member order `..., g, violation, z_lower, ...` | `..., g, row_violation, z_lower, ...`; designated initialisers by the new name |

## G6 -- `IpmCounters` and the regrouped `IpmResult`

Names move; no value changes. The interior-point counters that lived flat on `IpmResult`
are one group now, `IpmResult::counters` (`IpmCounters`, `hven/core/solver_counters.h`,
with its `HVEN_IPM_COUNTERS_FIELDS` table beside the SQP one), and the nine `last_*`
fields move onto the phase they describe. A name shared with `SqpCounters` has the same
meaning there.

| before | after | rewrite |
|---|---|---|
| `r.nonfinite_step_rollbacks` | `r.counters.nonfinite_step_rollbacks` | prefix |
| `r.polish_ignored` | `r.counters.polish_ignored` | prefix |
| `r.payload_ignored` | `r.counters.payload_ignored` | prefix |
| `r.watchdog_activations` | `r.counters.watchdog_activations` | prefix (not `SqpCounters::watchdog_restores`: arms, not restores) |
| `r.recovery_depth_histogram` | `r.counters.recovery_depth_histogram` | prefix |
| `r.second_order_corrections` | `r.counters.soc_steps` | rename, the SQP counter's name |
| `r.kkt_analyses_this_call` | `r.counters.symbolic_analyses` | rename (`kkt_analyses_total`, a solver-lifetime figure, stays on `IpmResult`) |
| `r.dense_residual_ratio_triggers` | `r.counters.dense_solve_residual_refusals` | rename, the SQP counter's name (one threshold, `kDenseResidualRatioSingular`) |
| `r.dense_factorizations` | `r.counters.dense_factorizations` | prefix |
| (`r.work.factorizations`) | `r.counters.factorizations` also | new; equal to `work.factorizations` |
| `r.last_feasibility_restoration_entries` (`optional`, last phase) | `r.counters.restoration_entries` (`Index`, whole solve) | the sum of the per-phase values; 0 when no restoration strategy is constructed (was `nullopt`) |
| `r.last_feasibility_restoration_iterations` (`optional`, last phase) | `r.counters.restoration_iters` (`Index`, whole solve) | as above |
| `r.last_funnel_width` | `last_ran_phase(r)->funnel_width` | `optional<double>`, nullopt rules unchanged |
| `r.last_filter_size` | `last_ran_phase(r)->filter_size` | `optional<Index>` |
| `r.last_filter_resets` | `last_ran_phase(r)->filter_resets` | `optional<Index>` |
| `r.last_monotone_switches` | `last_ran_phase(r)->monotone_switches` | `optional<Index>` |
| `r.last_monotone_iterations` | `last_ran_phase(r)->monotone_iterations` | `optional<Index>` |
| `r.last_feasibility_restoration_entries` | `r.phases[i].restoration_entries` | the per-phase value, `optional<Index>` (the counter above is its sum) |
| `r.last_feasibility_restoration_iterations` | `r.phases[i].restoration_iters` | the per-phase value, `optional<Index>` |
| `r.last_proximal_regularization_primal` | `last_ran_phase(r)->proximal_regularization_primal` | `optional<double>` |
| `r.last_proximal_regularization_dual` | `last_ran_phase(r)->proximal_regularization_dual` | `optional<double>` |
| `r.last_kkt_info` (`Eigen::ComputationInfo`) | `last_ran_phase(r)->kkt_factor_status` (`IpmKktFactorStatus`) | the Eigen enum no longer leaks; names `kSuccess`, `kNumericalIssue`, `kNoConvergence`, `kInvalidInput`; a plain enum, default `kSuccess` (it was never absent) |
| `ipm.phase.exit` key `last_kkt_info` | `kkt_factor_status` | trace key; the event field `IpmPhaseExitTraceEvent::last_kkt_info` is renamed the same way |
| `IpmSolveRecord` (no counters) | `IpmSolveRecord::counters` (`IpmCounters`) | new; its `analyses`, `soc_steps_taken`, `watchdog_activations` keep their names and values and are read from it |

New free function `const IpmPhaseReport *last_ran_phase(const IpmResult &)`: the last
entry of `phases` whose `ran` is true, or `nullptr` when none ran. The retired `last_*`
fields read "the last phase wins", which is this phase; a skipped conditional phase is
passed over exactly as before.

What did not move, stated so nobody looks for it:

- The `ipm.solve.end` line has no counter key and gains none. The only trace key of this
  group that renames is `ipm.phase.exit`'s `kkt_factor_status` (above); every other line
  is byte-identical.
- `IpmCounters::{start_level_used, inertia_corrections}` (design 2.1) are NOT in this
  commit: both are new values, not renames, and design section 5 puts `start_level_used`
  with G7. Neither exists on the result yet.
- `IpmPhaseExitTraceEvent` carries no key for the ten new phase diagnostics (they are
  filled after the exit line is written).

Meaning changes on a multi-phase solve only: `restoration_entries` and `restoration_iters`
are the whole-solve sums, where `last_feasibility_restoration_*` read the last phase. On a
single-phase solve (the default) the two readings coincide, so no corpus value moves; the
declaration counted the corpus cells that are multi-phase and enter restoration before the
first leg.

Consumer catch-up: `docs/notes/data/2026-11-m8-ap5-g6/CATCH-UP.txt`.

## G7 -- the remaining symmetry, and one stop rule in restoration

Renames and moves, two new counters per engine-side gap, one throw-path field, and
two stop-path behaviour changes. A solve nobody stops and nobody throws out of is
bitwise unchanged.

| before | after | rewrite |
|---|---|---|
| `IpmResult::convergence.kkt` | `convergence.stationarity` | rename (Q7): `SqpConvergence`'s word |
| `IpmResult::convergence.barrier` | `convergence.complementarity` | rename (Q7) |
| (none) | `IpmResult::convergence.feasibility` | new: `max(equality, inequality)`, NaN if either is |
| `IpmOptions::termination.acceptable_kkt_tol` | `termination.acceptable_stationarity_tol` | rename (Q7); validation messages and `dump_options` lines follow |
| `IpmOptions::termination.acceptable_barrier_tol` | `termination.acceptable_complementarity_tol` | rename (Q7) |
| `IpmOptions::termination.divergence_kkt_tol` | `termination.divergence_stationarity_tol` | rename (Q7) |
| `IpmOptions::termination.divergence_barrier_tol` | `termination.divergence_complementarity_tol` | rename (Q7) |
| `SqpResult::engine_seconds` | `SqpResult::timing.engine_seconds` (`SqpTiming`) | prefix; both results read `result.timing.*` |
| `ipm_worker_options(o)` | `worker_options(o)` | rename; a `worker_options(SqpOptions)` overload is new (threads 1, silent) |
| `SqpSolver::ssn_tier_threads()`, `ipqp_tier_threads()` | `detail::SqpSolverAccess::ssn_tier_threads(solver)`, `ipqp_tier_threads(solver)` | moved off the public handle; test introspection |
| (none) | `SqpCounters::payload_ignored` | new: 1 when a non-empty warm start (payload or native) was ignored because `common.start_level` is kCold; appended last, so `sqp.solve.end`'s counters object gains one trailing key |
| (none) | `IpmCounters::start_level_used` | new: the level the payload was applied at -- kWarm (its point), kSeeded (multipliers only, set when the phase they seed is reached), else kCold |
| (none) | `IpmCounters::inertia_corrections` | new (design 2.1): inertia-correction factorizations the iteration ladders took, whole solve |
| SQP `last_result().z` empty | the bound multipliers at the returned point | read off the iterate's last evaluation (no model call); empty when the solve holds none for that point |

Notes, so nobody looks for what is not there:

- `IpmConvergence::feasibility` is NOT `SqpConvergence::feasibility`'s norm. The
  interior-point `inequality` is the slack-form residual (each inequality row with
  its slack), and the interior iterate never violates a variable bound; the SQP
  measure is `max(|cE|, max(cI)+, bound violation)` in infinity norm. The two
  definitions coincide only on a problem with equality rows and no bounds. For a
  measure that is the same on both engines read the shared `SolveResult::feasibility`.
- The trace keeps its column names (`kkt_inf`, `barr_inf`, `acc_kkt_tol`, ...);
  renaming trace keys is the trace upgrade's.
- `IpmCounters::start_level_used` never reads kHot (the engine has no hot handle).
  It reads kCold on a seed whose phase never ran (a stop ended the sequence first,
  or the sequence has no optimize phase).
- `inertia_corrections` sums the ladder count each iteration's KKT factorization
  returned (plus the dense guard's re-run), counted where it is returned, so an
  iteration a restoration door then abandons still counts, and the `IpmIterate::h_facs`
  sentinel -1 (non-finite direction) does not subtract. A ladder a stop token cut
  short counts nothing (its factorizations are in `work.factorizations`).

Behaviour changes (stop path only; a solve nobody stops is bitwise unchanged). One
rule now holds on both engines and at every depth: **a stop that lands inside
feasibility restoration returns the point restoration was entered from**, whether a
token or a callback asked for it; and **a stop the token already decided is not
relabelled by a callback's answer**.

| before | after | rewrite |
|---|---|---|
| IPM: a callback `kStop` on a `recovering` event returned the restoration iterate it showed | returns the point restoration was entered from, as the token stop and the SQP already did: `returned_pre_restoration_point` true, the message suffix, the entry point's `warm_start` (no polish extension). `kStopReturnBest` with a recorded best still returns the best; with none, the entry point. The entry stash is now also taken when only a callback is installed | a consumer that wanted the restoration iterate takes `snapshot(event)` before returning `kStop` |
| SQP: `kStop`/`kStopReturnBest` answered on a restoration sub-solve's terminal row that the token had already stopped labelled the parent's exit `kCallbackStop` and, under `kStopReturnBest`, returned the parent's best (G4's depth-1 rule) | the sub-solve's own label decides: `kStopRequested`, the restoration-entry point, `returned_best_iterate` false -- what the same answer does on the parent's own token-stopped row | none |

G2's "open for the API revisit" line and G4's depth-1 `kStopReturnBest` sentence
describe the behaviour before this group.

Consumer catch-up: `docs/notes/data/2026-11-m8-ap5-g7/CATCH-UP.txt`.

## AP-4 -- API friction fixes (before the API lock)

Four small interface changes and their before and after. Each subsection stands alone.

### AP-4 G4 -- `solve(problem, x0, budget)`

Addition; nothing moves. Both `IpmSolver` and `SqpSolver` gain a cold-start overload that takes
a `SolveBudget` as the third argument:

| before | after |
|---|---|
| `solver.solve(problem, x0, {}, budget)` | `solver.solve(problem, x0, budget)` (the old spelling still compiles) |
| `solver.solve(problem, x0, {}, SolveBudget{.stop = token})` | `solver.solve(problem, x0, SolveBudget{.stop = token})` |

The overload is constrained to `SolveBudget` itself, so a bare `{}` as the third argument still
selects the `WarmStart` overload, and `{.stop = token}` without the type name is not a
`SolveBudget` initializer there (spell `SolveBudget{.stop = token}`). A `SolveBudget` lvalue or
prvalue selects the new overload, which forwards to `solve(problem, x0, WarmStart{}, budget)`.

### AP-4 G5 -- dense structure helpers

Addition; nothing moves. `<hven/model/nlp.h>` gains four free functions for the common case of
a dense Jacobian or a dense Hessian triangle:

| before | after |
|---|---|
| `{.jacobian_nonzeros = 8, ...}` and `r << 0,0,0,0,1,1,1,1; c << 0,1,2,3,0,1,2,3;` | `.jacobian_nonzeros = dense_jacobian_nonzeros(2, 4)` and `dense_jacobian_structure(2, 4, r, c);` |
| `{.hessian_nonzeros = 10, ...}` and `r << 0,1,1,2,2,2,3,3,3,3; c << 0,0,1,0,1,2,0,1,2,3;` | `.hessian_nonzeros = dense_lower_hessian_nonzeros(4)` and `dense_lower_hessian_structure(4, r, c);` |

The Jacobian order is row-major, `(0,0), (0,1), ..., (0,n-1), (1,0), ...`; the Hessian is the lower
triangle row by row, `(0,0), (1,0), (1,1), (2,0), ...`. `eval_jacobian` / `eval_hessian` write their
values in the same order. A size that cannot be a dense pattern (`m < 0`, `n < 1`, an overflowing
count) and an output whose length is not the pattern's throw `std::invalid_argument`. Examples
01, 06, 08 and 10 use them.

### AP-4 G6 -- `IterationEvent::event_index`

Addition. `IterationEvent` and `IterationSnapshot` gain `Index event_index`, declared right after
`iteration`. It is the 0-based count of events delivered earlier in the same solve, so the first
event is 0 and the sequence has no gap or repeat; on a solve that delivered every event the last
`event_index + 1` is the number of events (`snapshot()` copies it).

`iteration` keeps its meaning: the interior-point engine's per-phase iterate index (it restarts
at each phase) and the SQP's major index (depth-1 restoration rows repeat it). `event_index` is
the one key that is monotone across interior-point phases, restoration and SQP depth-1 rows;
`(ipm->phase, iteration)` identifies a row within its phase.

| before | after |
|---|---|
| a caller counted events itself to order a two-phase or depth-1 stream | `event.event_index` |
| designated initialisers of `IterationEvent` / `IterationSnapshot` | unchanged by name; a positional initialiser shifts by one after `iteration` (it already could not be positional, see G1) |

### AP-4 G7 -- `violation` becomes `row_violation`

Rename (the AP-4 source break; the last group of the series). The per-row violation view of
`IterationEvent` and of `IterationSnapshot`, delivered under `IterationPayload::kConstraints`,
is renamed so it cannot be read as a scalar violation next to `feasibility` and
`violation_l1`: it is one entry per row.

| before | after |
|---|---|
| `event.violation` | `event.row_violation` |
| `snapshot.violation`, `result.best_iterate->violation` | `snapshot.row_violation`, `result.best_iterate->row_violation` |
| `IterationEvent{.g = ..., .violation = ..., ...}` | `IterationEvent{.g = ..., .row_violation = ..., ...}` |

Meaning, order and the `kConstraints` mask bit are unchanged. The G5 section above is amended to
the new name with its own before and after. `violation_l1` (`SqpIterationInfo`) and the
`SqpResult` violation measures keep their names.

## G-RB -- one `return_best`, one "best", both engines

The two engines' return-best options become one `CommonOptions::return_best`, and "best" gets one
meaning. A solve with the option off (the default) is bitwise unchanged.

| before | after | rewrite |
|---|---|---|
| `IpmOptions::return_best = true` | `ipm.common.return_best = ReturnBest::kOnAnyNonOptimal` | break (Q5); `false` is `ReturnBest::kNever` |
| `SqpOptions::return_best_on_max_iterations = true` | `sqp.common.return_best = ReturnBest::kOnLimit` | break (Q5); `false` is `ReturnBest::kNever` |
| (none) | `hven::ReturnBest {kNever, kOnLimit, kOnAnyNonOptimal}`, `CommonOptions::return_best` | new; the dump prints `common.return_best` where `return_best` / `return_best_on_max_iterations` printed (line counts unchanged) |
| `IpmOptions::best_iterate_criterion` (`IpmBestIterateCriterion` `kEquality` default, `kInequality`, `kKkt`, `kObjective`) | **removed**, with the enum (decided 2026-11-17); the shared ordering below is always used, on both engines | break; delete the assignment. There is no single-measure override: the old default's pick (equality residual alone, `<=` ties) is not reproducible. The dump loses the `best_iterate_criterion` line (IPM dump 67 -> 66 lines); only a solve that tracks a best (return-best, a callback or a token) is affected |

What each value does, on both engines:

- `kOnLimit` substitutes the best iterate on kIterationLimit, kWorkLimit and kTimeLimit exits. The
  SQP's old option read only the iteration cap; it now reads the work and time limits too. A
  `SolveBudget::max_minor_iterations` probe-budget stop is not one of them and keeps its ordinary
  exit.
- `kOnAnyNonOptimal` adds every other non-optimal exit (kStalled, kDiverging, kNumericalError,
  kAcceptable). The SQP gains it here: its non-finite iterate and subproblem-failure exits and its
  restoration exits now return the best iterate in full when one was recorded, as the interior-point
  engine does (from 0.2.3 a `kNonFiniteIterate` exit that comes only from a failed final measurement
  of a scaled solve keeps its last accepted iterate). The IPM gains `kOnLimit` (it had only the all-or-nothing bool).
- **A kInfeasible exit never substitutes**, certified or not, and neither does kInterrupted or
  kOptimal. A best point is not evidence about infeasibility.
- The interior-point engine's work and time limit exits under return-best used to claim
  `returned_best_iterate` and read the best iterate's residual row while returning the last
  primal point. They now return the best point in full (fixed with the widening).

"Best" is one ordering on both engines, always (no override): smaller
feasibility measure first (each engine's own convergence measure: the IPM's
`max(equality, inequality)`, since 0.2.3 with the violation of the declared variable bounds, the
SQP's `feasibility`, since 0.2.3 in your units on a scaled solve), every point within
`common.feasibility_tol`
tied, then the smaller objective; a later point replaces the best only if strictly better. Before,
the IPM default compared the equality residual alone with `<=` (on a problem with no equalities it
picked the latest iterate) and the SQP compared (l1 violation, f) with no band.

Consumer catch-up: `docs/notes/data/2026-11-m8-ap5-grb/CATCH-UP.txt`.

## G-S -- the interior-point restoration-locally-infeasible exit is `kInfeasible`

A declared status event, one situation, one label across the engines. The SQP engine already
labelled "restoration ends at a point that is still infeasible" `kInfeasible`; the interior-point
engine reported it as `kStalled`.

| before | after | rewrite |
|---|---|---|
| IPM `status == kStalled`, `stop_reason == kRestorationLocallyInfeasible`, message `stalled: restoration reached a locally infeasible point` | `status == kInfeasible`, the same `stop_reason`, `infeasibility_certified == false`, message `locally infeasible (uncertified: restoration reached a locally infeasible point)` | a consumer that read kStalled here as "no progress" now reads kInfeasible: switch on `stop_reason` (and `infeasibility_certified`) to tell this exit from the SQP's certified one |
| the same exit's phase status (`phases[].status`, the `ipm.phase.exit` event's `status`, the console `exit` line) `stalled` | `infeasible` | text consumers: the status word of those three |

- `kStageStalled` (the stage stopped making progress) is still `kStalled`.
- Uncertified: the engine claims nothing about the model, only that restoration stopped at a point that
  is still infeasible. Like every kInfeasible exit it never substitutes the best iterate under
  `common.return_best` (the exit used to substitute under the old bool; G-RB's rule says no).
- The reporting order is unchanged (`kStalled` < `kInfeasible` < `kDiverging`): a phase sequence continues
  past this exit exactly as it did past the stall.
- Points are unchanged: every corpus column except `status` (and the status word inside `phases`) is
  bit-identical; two interior-corpus rows move, and the interior baseline is re-derived as
  `bench/baselines/2026-11-m8-ap5-gs-ipm-leg/interior_baseline.csv` (the G1 one stays frozen).

Consumer catch-up: `docs/notes/data/2026-11-m8-ap5-gs/CATCH-UP.txt`.

## TR-A -- trace v1 and the human trace

The machine trace is schema v1 (`docs/trace-schema-v1.md`) and the console is re-cut. Both engines write
the same four records.

| 0.1 | 0.2 |
|---|---|
| `TraceSink::on_sqp_major`, `on_ipm_iter` | `on_iter(const IterTraceEvent &)`; the row is `event.record`, an `IterationRecord` (core + `ipm` or `sqp` block) |
| `on_sqp_solve_begin`, `on_ipm_solve_begin` | `on_solve_begin(const SolveBeginTraceEvent &)` |
| `on_sqp_solve_end`, `on_ipm_solve_end` | `on_solve_end(const SolveEndTraceEvent &)`; written by the public handle after the result is finished |
| `JsonLinesTraceSink::reset_nesting()` | removed: the engines call the new non-emitting `TraceSink::on_solve_abort()` on every exceptional exit, so a sink needs no recovery call after a throwing solve; a custom `TraceSink` that tracks per-solve state overrides it (default: nothing) |
| `ipm.phase.exit` keys `kkt_inf`, `barr_inf` | `stationarity`, `complementarity` (engine scale) |
| `on_ipm_message` | `on_message(const MessageTraceEvent &)` |
| `on_ipm_restoration_exit_row` | removed; read `message{kind: restoration_exited, s: locally_infeasible}` in `on_message` |
| `IpmMessageKind::kX` | `MessageKind::kX`; `kRestorationLocallyInfeasible` -> `kRestorationExited` with `s == "locally_infeasible"`; `kInterruptAtIteration`/`kStopRequestedAtIteration` -> `kStopAtIteration` with `s == "callback"`/`"token"` |
| `ConsoleTraceSink::Format{wide, verbosity}` | `Format{verbosity, color, timing}` (the `legend` member was removed earlier; the column reference is docs/trace-schema-v1.md section 8.1); delete the first initializer member |
| `IpmOptions::wide_console` | removed (one console width) |
| `format_iteration_table` and its five pieces | removed; attach a `ConsoleTraceSink` (or set `verbosity`) for live rows |
| `Verbosity` | gains `kDetail` |
| trace key renames | `docs/trace-schema-v1.md` section 7 |

### TR-B -- messages

No API change. The SQP now writes `message` records (restoration entered/exited/refused, subproblem failure,
elastic exhausted, inconsistent equalities, start point clamped, scaled convergence refused, stop at iteration),
and the IPM writes `restoration_entered` and every `restoration_exited` value (`resumed`, `failed`, `non_finite`,
`interrupted` as well as `locally_infeasible`). The IPM's non-finite evaluation abort now writes its `iter` row and
fires its callback event: a reader that counted one fewer row than `iterations` on that exit now sees them
equal. Console output at `kWarnings` and above gains the warning lines; at `kIterations` the notices too.

## TR-D -- one iteration history for both engines

`IpmResult::history` is new and `SqpResult::history` changes its element type: both are
`std::vector<IterationRecord>` (`hven/solver/iteration_record.h`), the rows the trace writes, always built (no
sink needed; one copy per solve plus a handful of scalar stores per iteration). `SqpIterate` is retired (the driver
keeps an internal working row; it is not in the public headers). The SQP row gains `factorizations`. Identity:
`history.size()` == depth-0 `iter` lines == callback events (`docs/trace-schema-v1.md` section 4).

| 0.1 (`SqpIterate h`) | 0.2 (`IterationRecord h`; engine block `h.sqp`, `std::optional`) |
|---|---|
| `h.trial` | `h.iteration` |
| `h.f` | `h.f` (`std::optional<double>`: depth 0; `h.f_recovery` at depth 1) |
| `h.stationarity`, `h.feasibility`, `h.complementarity` | same names, core members |
| `h.kkt_residual` | removed: `std::max(h.stationarity, h.feasibility)` |
| `h.violation_l1` | `h.sqp->violation_l1` |
| `h.tr_radius` | `h.sqp->trust_radius` |
| `h.mu` | `h.sqp->regularization_dual` (`nullopt` when `!qp_solved`; `*` of it elsewhere) |
| (trace JSON, `sqp` block of `iter`) key `dual_regularization` | `regularization_dual`, the `ipm` block's key for the same quantity (a spelling inside the v1 freeze, not a v2) |
| `h.step_norm` | `h.step_norm` (`std::optional<double>`; `nullopt` when no step leaves the row) |
| `h.qp_solved` | `h.sqp->qp_solved` |
| `h.qp_status`, `h.qp_minor_iters`, `h.qp_factorizations` | `h.sqp->qp_status`, `qp_minor_iterations`, `qp_factorizations` (`std::optional`, `nullopt` when `!qp_solved`) |
| `h.verdict` | `h.sqp->verdict` (`std::optional`, `nullopt` when `!qp_solved`) |
| `h.tr_binding` | `h.sqp->trust_region_binding` (step 12 name) |
| `h.soc_applied` | `h.soc` |
| `h.elastic_applied`, `h.elastic_rho0_ceiling_hit` | `h.sqp->elastic`, `h.sqp->elastic_clamped` |
| `h.restoration_seed_used` | `h.sqp->restoration_seed_used` |
| `h.watchdog_restored` | `h.watchdog` |
| `h.rolled_back` | `h.rolled_back` |
| `h.ipqp_least_infeasible_primal`, `h.ipqp_farkas_corroborated` | `h.sqp->ipqp_least_infeasible_primal`, `ipqp_farkas_corroborated` (`nullopt` on a row that is not an escape row) |
| `h.active_set_delta`, `weak_active_rows`, `near_active_rows`, `active_rows`, `active_lower_sides`, `active_upper_sides` | the same names under `h.sqp->` |
| (none) | `h.factorizations`: the (sub-)solve's running factorization count at the row; `h.sqp->mode`, `h.sqp->depth`, `h.tier`, `h.recovering`, `h.accepted` |
| `IpmResult` had no history | `IpmResult::history`, `h.ipm->` block (`mu`, `alpha_primal`, ...; `docs/trace-schema-v1.md` section 3) |

A field the row did not measure is `nullopt`, where 0.1 wrote a default (`mu`, `step_norm`, `qp_status`, the QP
counters and `verdict` on a row with no solved subproblem).

Consumer catch-up: `docs/notes/data/2026-11-m8-tr-d/CATCH-UP.txt`.

## 12b -- SILENT SEMANTICS CHANGE: an iteration record describes the step that REACHED its point (interior point)

**Nothing fails to compile for most readers, and every value you read off an interior-point history row's
step members has moved one row.** An `IterationRecord` (and the callback's `IterationEvent`, the
`best_iterate` snapshot, the trace `iter` line and the console line, which are built from it) is the STATE
at its point x_k plus the STEP that produced x_k, the convention of IPOPT's and SNOPT's iteration logs. A
phase's first record has no step: every step member is absent. The SQP engine follows at 12b-2 (below).

| you read, on interior-point record k | before 12b | from 12b |
|---|---|---|
| `step_norm`, `accepted`, `soc`, `watchdog` | the step LEAVING x_k | the step that REACHED x_k (= old record k-1's); absent on a phase's first record |
| `ipm.alpha_primal`, `alpha_dual`, `line_search_trials`, `regularization_primal`, `inertia_corrections` | the step leaving x_k | the step reaching x_k (old record k-1's values) |
| `ipm.regularization_dual` | proximal mode's shift only (`null` on the classic path) | the reaching step's dual shift on either path (0 when none) |
| `ipm.mu` | engine units, the mu of the step LEAVING x_k | caller units, the mu x_k was evaluated under (`diagnostics.ipm.mu_internal`: engine units) |
| `diagnostics.ipm.merit`, `merit_penalty_*`, `first_rejected_trial`, `theta_first_rejected`, `eval_exceptions`, `alpha_scale`, `regularization_primal_total`, `proximal_primal`, `perturbed_pivots` | the step leaving x_k | the step reaching x_k; optional, absent on a phase's first record |
| `diagnostics.ipm.barrier_objective` | at x_k, under the mu of the step leaving it | renamed `barrier_objective_next_mu`, same value, same row |
| `factorizations` | the count after x_k's own factorization | the count when x_k was reached |
| `rolled_back` | on the row at the restored point | unchanged (state) |
| `IterationEvent::step_norm` (`double`) | 0 at a phase's first iterate | `std::optional<double>`, absent there |
| `IterationEvent::ipm->alpha_*` | the fraction-to-boundary maxima | the lengths taken (`diagnostics.ipm.alpha_*_boundary` holds the maxima, on the record) |

To recover the old reading of a history row, read row k+1's step members (same phase). `step_norm` is the
inf-norm over x of the step taken, `||x_k - x_(k-1)||_inf` up to rounding: you can check it against the
iterates the callback reports (IPOPT's `||d||` is the unscaled direction including slacks).

**What an early stop means now.** The callback at record k holds x_k and the step that produced it, so a
`kStop` returns x_k having seen how it was reached; nothing about the step that would have left x_k exists
yet (it was never computed: the event fires before x_k's factorization). The point returned is unchanged.

Console: the IPM `step`, `alpha_pr`, `alpha_du`, `ls`, `lg(rg)` and `lgmu` columns and the step codes
(`s w k i x m`) move one row later; the first row of a phase prints `-` where IPOPT prints zeros (a
printed 0 would read as a real zero-length step); restoration rows are marked `R` in the `t` column.

`IpmIterate` (the engine's iterate row) gains `factorizations_at_point` and `mu_at_point`, the two
at-point values the record reports as `factorizations` and (divided by the objective scale) `ipm.mu`.
Rebuild: `IpmIterate` changes size.

## 12b-2 -- SILENT SEMANTICS CHANGE, SQP: a record describes the attempt that ENDED at its point

**The SQP engine adopts the same convention.** An SQP record (history row, callback event, `best_iterate`,
trace `iter` line, console line -- one builder) is the STATE at its point x_k plus the ATTEMPT that ended
there: the subproblem solved at the previous record's point and the step test's verdict on it. A rejected
trust-region attempt or a failed QP is an attempt too: its record is the next one, at the same point, with
the rejected verdict and `step_norm` 0. A solve's first record (and a restoration phase's) has every step
member absent.

| you read, on SQP record k | before 12b-2 | from 12b-2 |
|---|---|---|
| `step_norm` | `\|p\|_inf` of the QP step LEAVING x_k (the original step on a SOC row, the discarded step of a failed QP); absent unless that QP was optimal | `\|x_k - x_(k-1)\|_inf` in caller units, measured between the two records' points: 0 after a rejected/failed attempt; absent only on a first record |
| `accepted`, `soc`, `tier`, `sqp.verdict`, `sqp.qp_status`, `sqp.qp_inexact_reason`/`_disposition`, `sqp.qp_minor_iterations`, `sqp.regularization_dual`, `sqp.active_set_size`, `diagnostics.sqp.*` (but `elapsed_seconds`) | the attempt made FROM x_k | the attempt that ENDED at x_k (= old record k-1's) |
| `sqp.qp_solved`, `elastic`, `trust_region_binding`, `step_limit_binding`, `diagnostics.sqp.elastic_clamped`, `restoration_seed_used` | `bool` | `std::optional<bool>`, absent on a first record |
| `sqp.active_set_size`, `diagnostics.sqp.active_*`, `weak_active_rows`, `near_active_rows`, `active_set_delta`, `qp_*_total`, `factorizations_delta` | `Index` | `std::optional<Index>`, absent on a first record |
| `rolled_back` | on the row at the ABANDONED non-finite point | on the record at the RESTORED point (as on the interior point) |
| `factorizations` | the count after x_k's own attempt | the count when x_k was measured |
| record after a restoration phase that resumed | the requesting point's step facts were on its own row; the restored point's row described its own next attempt | the restored point's record is the HAND-BACK record: `tier` kRestoration, the triggering attempt's QP facts and verdict, `accepted` absent, `step_norm` = the phase's displacement |
| `trust_radius`, `violation_l1`, `watchdog`, `f`, residuals, `depth` | state at x_k | unchanged |

**THE BOOL TRAP.** `if (rec.sqp->qp_solved)` still compiles and now means "is engaged" (true on every
record but the first, whatever the attempt did). Write `rec.sqp->qp_solved.value_or(false)` (or
`== true`) for the old test, and likewise for the five other converted bools.

To recover the old reading, read record k+1's step members. The attempt that ENDS a solve (a QP failure
exit, a trust-region floor exit, a restoration phase that ends or is refused) is on a TERMINAL record: one
more record at the same point, like a rejected attempt's, so `history.size()` is one more than before on those
exits only (`counters.major_iters` unchanged). A per-QP reading summed over the history is not a total -- a
stop polled after an attempt was judged discards that attempt, and the restoration phase's own QPs sit in its
own rows -- so read `counters` for totals.

**What an early stop means now.** The callback at record k holds x_k and the attempt that ended there, so a
`kStop` returns x_k having seen how it was reached. (The SQP event fires once the attempt FROM x_k has been
solved and judged, before anything is committed; a stop discards that attempt, whose facts would have been
the next record's, so it is on no record.) The point returned is unchanged.

Console: the SQP `step`, `qp_it`, `qp_fa`, `v` and `t` columns and the codes `s b c d n r` move one row later
(`radius`, `h(l1)` and `w` do not); the first row prints `-` there; the hand-back row and the terminal row of a
phase that ended the solve read `R` in `t`; a terminal row repeats the last point with `step` `0.00e+00`.

## 12b-3 -- the interior point's terminal record

An interior-point step attempt that ENDS a phase now leaves its facts on a record, as the SQP's does since
12b-2. Before, an attempt the engine computed from the last point -- whose facts a record carries only as the
NEXT record's step members -- was on no record when it decided the exit, so the last record of a failed
solve said nothing about what failed. Now one more TERMINAL record follows, at the same point: the state
repeated, and as step members that attempt (its factorization facts; its line-search facts and the zero
length taken when a line search ran). Exits that get one: a factorization the inertia correction could not
fix with no recovery left (`kNumericalError`), a factorization that left no numerics (`kNumericalError`;
no direction, so `step_norm` and the line-search members are absent), a non-finite direction
(`kDiverging`; likewise absent), a line search none of whose trials could be evaluated (`kNumericalError`,
`StopReason::kEvaluationFailure`), and a no-numerics factorization or an un-evaluable line search that stops
the solve at an acceptable iterate (`kAcceptable`). No other exit: convergence, a stalled stage, the
iteration cap, local infeasibility, a stop and a non-finite point are decided by the state or a budget.

| What | Before | Now |
| --- | --- | --- |
| `IpmResult::history.size()` on those exits | `iterations` | `iterations` + 1 per phase that ended on an attempt |
| trace `iter` lines, callback events on those exits | one per counted record | one more, the terminal record |
| `iterations`, every counter, status, stop reason, returned point | -- | unchanged |
| a callback's action on the terminal record's event | (no event) | ignored: the exit was already decided |

Code that assumed `history.size() == iterations` on the interior point holds on converged, capped and stopped
solves only; read `history.back()` for what ended a failed one. Both engines' records now mean the same
thing at the end of a solve.

## TR-E -- `dump_counters` and the v1 reader fixtures

Two additions, no break.

`hven::dump_counters(const IpmResult &, std::ostream &)` and `dump_counters(const SqpResult &, std::ostream &)`
(declared beside the results, `hven/ipm/ipm_solver_types.h`, `sqp_solver_types.h`) write every counter the
result holds as `name = value` lines, the twin of `dump_options`. They are written from the X-macro tables
`solve.end.counters` is written from, so a key the trace carries the dump carries, with the same value. IPM:
the `IpmCounters` fields in declaration order, `kkt_analyses_total`, then the 13 fields of
`kkt_factor_counters` under that prefix. SQP: the direct `SqpCounters` fields, then `ssn.` and `ipqp.` blocks.
An integer prints as itself, a double at its shortest round-trip form, an enum by `to_string`, the IPM
histogram as `[a, b, c, d, e]`, and a counter its table declares absent prints `null`. Counters only: a sum over
a `Ledger` and the residuals are not here.

The v1 reader fixtures are three byte-exact streams under `tests/trace/golden/trace_v1/`
(`ipm_complete.jsonl`, `sqp_complete.jsonl`, `ipm_aborted.jsonl`), written from hand-filled records and held by
`TraceV1Fixtures.*`, for readers outside the tree. Regenerate: `HVEN_REGEN_GOLDENS=1 ./tests/trace/hven_trace_tests
--gtest_filter='TraceV1Fixtures.*'` (a declared event for every reader).

Consumer catch-up: `docs/notes/data/2026-11-m8-tr-e/CATCH-UP.txt`.

## The options registry and the generated options reference (M8)

Additive; nothing is renamed or removed and no consumer has to change. Before the registry, the two
`dump_options` functions were hand-written, one line per field. Each options struct now has one table
(`include/hven/detail/<layer>/..._options_fields.h`), one row per field in declaration order, and the
dump, the new metadata and the generated reference are walks over those tables.

- `dump_options(const IpmOptions &, std::ostream &)` and `dump_options(const SqpOptions &, std::ostream &)`:
  same signatures, byte-identical output for `IpmOptions{}`, every `ipm_preset`, `SqpOptions{}` and an
  all-fields-perturbed value of each (fixtures captured from the old printers, `tests/solver/fixtures/options_dump/`).
- New public header `hven/solver/options_reference.h` (also reached through `hven/hven.h`): `OptionTier`
  (`kUser`, `kAdvanced`), `OptionInfo` (`name`, `type`, `default_value`, `range`, `doc`, `tier`),
  `ipm_option_info()`, `sqp_option_info()` (every field of the engine's options, in declaration order, names as
  dumped, defaults the value-initialized struct's) and `write_options_reference(std::ostream &)`.
- New checked-in `docs/options-reference.md`: the shared `common.` options with each engine's default, each engine's
  user and advanced options, and the enumerator legend. It is `write_options_reference()`'s output; a test fails when
  the two differ, and `cmake --build <dir> --target options-reference` regenerates it.
- Internal, not part of the API: `hven::detail::for_each_option(Options &, F)` walks a (const) `IpmOptions` or
  `SqpOptions` and calls `f(meta, value)` with typed access, for the bindings. There is no string-to-field setter.
- Adding an options field now means adding a row to its table: a field without a row, or a row out of declaration
  order, does not compile, and the field's range and doc are stated where it is declared in the table.
- Since the final API round, a row's doc is the field's complete description: the reference prints it in full, and
  the member comments in the option struct headers are generated from it (`cmake --build <dir> --target
  header-docs`; `HeaderDocs.InSync` fails on a hand edit). Edit the row, never the header comment.

Rebuild: nothing changes size or layout.

## Include paths -- the source and test restructure (M8)

The source tree was reorganised by engine: public headers that lived in the
`drivers/` catch-all now live with the component that owns them, the interior
engine's `interior/` and the `globalization/` directories became `ipm/` and
per-engine `globalization/` subdirectories, and the tests were re-laid to mirror
the components. Paths moved: no symbol, namespace or option moved; the behaviour
movers RS-R1 declared are listed in its RESULT (the proof is the P-SYM and counter-identity gates recorded
under `docs/notes/data/2026-11-m8-rs/gates/`). `docs/notes/data/2026-11-m8-rs/RS-move-map-v2-amended.txt`
is the complete file-by-file map; the commits are listed in `.git-blame-ignore-revs`.

### Public headers (`<hven/...>`): before, after

A consumer that includes `<hven/hven.h>` needs no change. Any other consumer
rewrites the include line:

| before | after |
|---|---|
| `<hven/drivers/common_options.h>` | `<hven/solver/common_options.h>` |
| `<hven/drivers/console_trace_sink.h>` | `<hven/trace/console_trace_sink.h>` |
| `<hven/drivers/ipm_enums.h>` | `<hven/ipm/ipm_enums.h>` |
| `<hven/drivers/ipm_iterate.h>` | `<hven/ipm/ipm_iterate.h>` |
| `<hven/drivers/ipm_options.h>` | `<hven/ipm/ipm_options.h>` |
| `<hven/drivers/ipm_phase_report.h>` | `<hven/ipm/ipm_phase_report.h>` |
| `<hven/drivers/ipm_solver.h>` | `<hven/ipm/ipm_solver.h>` |
| `<hven/drivers/ipm_solver_types.h>` | `<hven/ipm/ipm_solver_types.h>` |
| `<hven/drivers/iteration_record.h>` | `<hven/solver/iteration_record.h>` |
| `<hven/drivers/json_lines_trace_sink.h>` | `<hven/trace/json_lines_trace_sink.h>` |
| `<hven/drivers/solve_result.h>` | `<hven/solver/solve_result.h>` |
| `<hven/drivers/sqp_options.h>` | `<hven/sqp/sqp_options.h>` |
| `<hven/drivers/sqp_solver.h>` | `<hven/sqp/sqp_solver.h>` |
| `<hven/drivers/sqp_solver_types.h>` | `<hven/sqp/sqp_solver_types.h>` |
| `<hven/drivers/step_verdict.h>` | `<hven/solver/step_verdict.h>` |
| `<hven/drivers/trace.h>` | `<hven/trace/trace.h>` |

Rewrite: a `sed` over the consumer's tree is enough, because every row is a
one-to-one file move with an unchanged basename:

```
sed -i -E \
  -e 's#hven/drivers/common_options.h#hven/solver/common_options.h#' \
  -e 's#hven/drivers/console_trace_sink.h#hven/trace/console_trace_sink.h#' \
  -e 's#hven/drivers/ipm_enums.h#hven/ipm/ipm_enums.h#' \
  -e 's#hven/drivers/ipm_iterate.h#hven/ipm/ipm_iterate.h#' \
  -e 's#hven/drivers/ipm_options.h#hven/ipm/ipm_options.h#' \
  -e 's#hven/drivers/ipm_phase_report.h#hven/ipm/ipm_phase_report.h#' \
  -e 's#hven/drivers/ipm_solver.h#hven/ipm/ipm_solver.h#' \
  -e 's#hven/drivers/ipm_solver_types.h#hven/ipm/ipm_solver_types.h#' \
  -e 's#hven/drivers/iteration_record.h#hven/solver/iteration_record.h#' \
  -e 's#hven/drivers/json_lines_trace_sink.h#hven/trace/json_lines_trace_sink.h#' \
  -e 's#hven/drivers/solve_result.h#hven/solver/solve_result.h#' \
  -e 's#hven/drivers/sqp_options.h#hven/sqp/sqp_options.h#' \
  -e 's#hven/drivers/sqp_solver.h#hven/sqp/sqp_solver.h#' \
  -e 's#hven/drivers/sqp_solver_types.h#hven/sqp/sqp_solver_types.h#' \
  -e 's#hven/drivers/step_verdict.h#hven/solver/step_verdict.h#' \
  -e 's#hven/drivers/trace.h#hven/trace/trace.h#' \
  $(git ls-files '*.cpp' '*.h' '*.hpp')
```

The seven `.gitkeep` placeholders under `include/hven/` were deleted, and the directories
`drivers/`, `globalization/` and `interior/` no longer exist (an installed tree has no
`include/hven/drivers/`). The `hvenConfig.cmake` sentinel is now `hven/hven.h`.

### Internal headers (`<hven/detail/...>`): directory-level map

`detail/` is installed but carries no compatibility promise; the full map is
the move map above. By directory (file counts in parentheses):

| before | after |
|---|---|
| `core/detail/` | `detail/core/` (3) |
| `detail/drivers/` | `detail/sqp/` (8) |
| `detail/drivers/` | `detail/solver/` (6) |
| `detail/drivers/` | `detail/core/` (1) |
| `detail/drivers/` | `detail/ipm/` (5) |
| `detail/globalization/` | `detail/ipm/globalization/` (18) |
| `detail/globalization/` | `detail/ipm/` (4) |
| `detail/globalization/` | `detail/kkt/` (1) |
| `detail/globalization/sqp/` | `detail/sqp/globalization/` (5) |
| `detail/globalization/sqp/` | `detail/sqp/quasi_newton/` (4) |
| `detail/interior/` | `detail/ipm/` (3) |
| `detail/interior/` | `detail/barrier/` (2) |
| `detail/interior/` | `detail/model/` (1) |
| `detail/interior/` | `detail/kkt/` (1) |
| `detail/interior/typedefs/` | `detail/core/` (2) |
| `detail/interior/utils/` | `detail/ipm/` (1) |
| `detail/interior/utils/` | `detail/util/` (5) |
| `detail/kkt/` | `detail/qp/walk/` (1) |
| `detail/kkt/` | `detail/kkt/` (1) |
| `detail/qp/` | `detail/qp/walk/` (7) |
| `detail/qp/` | `detail/qp/ipqp/` (4) |
| `detail/qp/` | `detail/qp/ssn/` (1) |
| `detail/warmstart/` | `detail/sqp/` (2) |
| `detail/warmstart/` | `detail/warmstart/` (1) |

### Renamed headers (the basename changed too)

| before | after |
|---|---|
| `detail/globalization/sqp/globalization.h` | `detail/sqp/globalization/funnel.h` |
| `detail/kkt/kkt_calls.h` | `detail/kkt/kkt_factor.h` |
| `detail/qp/qp_anti_cycling_arm.h` | `detail/qp/walk/anti_cycling_arm.h` |
| `detail/qp/qp_certificate_seam.h` | `detail/qp/walk/certificate_seam.h` |
| `detail/qp/qp_degeneracy_arm.h` | `detail/qp/walk/degeneracy_arm.h` |
| `detail/qp/qp_engine.h` | `detail/qp/walk/walk_engine.h` |
| `detail/qp/qp_walk_trace.h` | `detail/qp/walk/walk_trace.h` |
| `detail/warmstart/warm_start.h` | `detail/warmstart/crossover.h` |

`detail/ipm/globalization/` and `detail/sqp/globalization/` both carry a `soc.h`
and a `restoration.h`: always spell the full path.

### Removed headers

Deleted, with no replacement (nothing in the tree included them):
`detail/interior/utils/{flat_map,function_return_type,math_functions,sizing_helpers,std_extensions}.h`,
and the private `src/interior/utils/{fmtlib,color_text}.{h,cpp}` (`enable_color_console`
had no caller). The private include directory `src/interior/utils` is gone with them.

### Tests and sources

`src/{drivers,interior,globalization}/` became `src/{ipm,sqp,solver,trace,kkt,util,warmstart}/`;
`tests/{interior,drivers,common_support}/` became `tests/{ipm,solver,support}/`, and
the fixtures, goldens (`tests/trace/golden/`) and compile-fail probes
(`tests/model/compile_fail/`) moved with their components. Executable and target
names did not change in RS-1/RS-2; they did in RS-6a, which gave every `tests/`
directory its own executable: `hven_{core,linear,model,kkt,qp,warmstart,solver,trace,ipm,sqp,bench}_tests`,
plus the seam executables `hven_{linear,kkt,qp,solver,ipm,sqp}_seam_tests` and
`hven_linear_alloc_tests` (see docs/testing.md, "The test executables since RS-6a").
`hven_tests`, `hven_interior_tests`, `hven_drivers_tests`, `hven_fault_injection_tests`,
`hven_ipqp_seam_tests`, `hven_qp_walk_seam_tests` and `hven_dense_alloc_tests` no
longer exist; a documented command line such as `./hven_drivers_tests --gtest_filter=...`
now names the executable of the component that owns the test
(`./tests/solver/hven_solver_tests --gtest_filter=...`). ctest names (`Suite.Test`) did
not change, so `ctest -R` and `ctest -N` are unaffected.

### Stale path literals deliberately left in place

A string literal that can reach an artifact (a CSV provenance row, bench output,
golden bytes) is never rewritten by a prose pass, because rewriting it would
change what the artifact says it ran. These still carry the pre-RS paths:

| where | literal | what it is |
|---|---|---|
| `bench/bench_corpus.cpp:2333` | `# cells: tests/sqp/support/hs_problems.h hs_numbers()` | provenance row written into every corpus CSV |
| `bench/bench_corpus.cpp:2133` | `tests/sqp/support/hs_problems.h` | a provenance argument (now `tests/model/support/hs_problems.h`) |
| `bench/bench_corpus.cpp:326`, `:392`, `:394` | `tests/sqp/support/hs_problems.h`, `src/drivers/sqp_solver.cpp:4562`, `include/hven/drivers/solve_result.h:228` | `--help`/usage text of the corpus runner |
| `bench/bench_scale.cpp:280` | `tests/sqp/support/{parametric_families,` ... | `--help` text of the scale bench (now `tests/model/support/`) |
| `bench/baselines/**/*.csv` provenance headers | origin and pre-RS paths | frozen evidence; CLAUDE.md section 1 |
| `tests/core/test_core_layering.cpp` (the `EXPECT_TRUE(violations.empty())` message), `tests/solver/test_options_dump.cpp` (two drift-pin messages), `tests/sqp/test_disproved_entry.cpp` (one failure message), `tests/qp/test_ipqp_acceptance.cpp` (`kA2Usage`) | tier names and `src/drivers/...` / `tests/sqp/...` | diagnostic and usage text compiled into test objects: left so a comments-only stage changes no test object |
| `scripts/rs_object_map_selftest.sh` | `src/drivers/...`, `tests/interior/...` | the self-test's fixture map (pre-RS names are its input) |
| `src/CMakeLists.txt` | `drivers/...`, `interior/...` in the measured PCH table | a recorded measurement, "left as it ran" |

### For hven-bench

hven-bench (checked read-only at its HEAD 6d1a8a0) needs the following to build
against an RS head; none is a behaviour change:

- **Must re-point (live code):** `lanes/external/declared_point.h:87`,
  `detail/drivers/declared_diagnostics.h` becomes `detail/solver/declared_diagnostics.h`.
- Archived probe, only if rebuilt: `runs/2026-09-m7-w2-c1-sqp-cost-census/probe/c1_probe.cpp:114-116`
  (`drivers/solve_result.h`, `drivers/sqp_solver.h`, `drivers/sqp_solver_types.h`, per the table above).
- Historical retake chains name hven paths in diffs (`scripts/w2_retake{9,12,13}_prechain.sh`,
  `w2_retake9_compare.py`): they break only if re-run against a new head.
- Prose and provenance strings (`schema/v1.md`, `schema/fixtures/trace_v1/PROVENANCE.txt`, `sets/*.json`,
  `sets/hs/*.cpp`, `cmake/hven_pin.cmake` comments) name stale paths with no behaviour effect;
  `tests/drivers/golden/trace_v1/` is now `tests/trace/golden/trace_v1/`, with the bytes unchanged
  (the recorded sha256 copies still match).
- A hven pin bump is needed to consume the RS head.

## GL-0 -- globalization diagnostics

Additions only; no behaviour change. The SQP reports where globalization spends work without progress, so a reader of a
solve (or of the tuning pilot's rows) can tell *why* a step was refused. All of it is always on: each counter is one
increment at a site that already incremented `rejected_steps` or `steps_accepted`, and the iteration row's new field is
one stored double in a row that is built regardless of a sink.

`SqpCounters` gains eight fields, appended after `payload_ignored` (so `solve.end.counters` and `dump_counters` gain eight
trailing keys, the last an array):

| field | counts |
|---|---|
| `reject_funnel_ceiling` | rejected trials with `h_new` above the funnel width (KLV Eq. (8)) |
| `reject_f_armijo` | rejected f-type trials that failed the Armijo test (Eq. (11)) |
| `reject_h_funnel` | rejected h-type trials inside the funnel that failed the funnel sufficient decrease (Eq. (12)) |
| `reject_qp_failed` | majors whose QP subproblem failed and was routed to a radius shrink (no judged trial, or the failed solve's own step was offered under `qp_failure_step` and refused) |
| `reject_other` | a non-finite trial, or a rejection by a caller's own `make_strategy` strategy that reports no cause |
| `accepted_f_type` | accepted steps with verdict `kAcceptObjectiveStep` (this includes the zero-step accept and any full-step-mode accept, which no Eq. (11) test judged) |
| `accepted_h_type` | accepted steps with verdict `kAcceptFeasibilityStep` |
| `rejection_run_histogram` | `std::array<Index, 5>`: each rejection placed by its position in the run at one iterate; entry `k-1` counts rejections that were the `k`-th consecutive, the last entry is 5 or more |

Identities, on every solve: `rejected_steps == reject_funnel_ceiling + reject_f_armijo + reject_h_funnel +
reject_qp_failed + reject_other`; `steps_accepted == accepted_f_type + accepted_h_type`; `sum(rejection_run_histogram) ==
rejected_steps`. Entry 0 of the histogram is the number of rejection runs and entry `k` the number that lasted past `k`.
The cause is the original trial's: a trial whose second-order correction is also refused is one rejection, counted by the
first judgement's cause. A trial answered `kRestore` is not a rejection and is in none of these. Like `rejected_steps`
and `steps_accepted`, none is folded from a restoration sub-solve. Second-order-correction attempts and rescues are the
existing `soc_steps` and `soc_applied` (`soc_steps == soc_applied + soc_qp_infeasible + soc_rejected`).

The switching ratio is the iteration row's: `SqpIterationRow::switching_ratio` (`std::optional<double>`), the `sqp` block's
trailing key `switching_ratio` in the trace. It is `pred_df / (0.999 * h^2)` at the row's point (KLV Eq. (10)); `>= 1` selects
an f-type trial. `nullopt`/`null` on a row whose subproblem did not solve to `kOptimal`; `+/-inf` or NaN at `h == 0`. The
v1 freeze table admits a new trailing key in a block (`docs/trace-schema-v1.md` section 6), so it is a row field and not a
per-solve summary.

Custom strategies: `detail::GlobalizationStrategy::last_reject_cause()` is a new virtual with a default (`kUnclassified`);
a decorator around `FunnelStrategy` should forward it, or its rejections count as `reject_other`.

Rebuild: the new virtual (appended last in `GlobalizationStrategy`'s vtable) and the enlarged `SqpCounters` and result
aggregates change object layouts. Custom globalization strategies and any code that includes these headers require a full
rebuild against this version; mixed objects built against the old and new headers are not supported.

Consumer catch-up: `docs/notes/data/2026-11-m8-gl0/CATCH-UP.txt`.

## The platform-solve response of the SQP's sparse KKT factors (M8)

Numerics only where a factorization fails; no interface change beyond three counters. The SQP factors its KKT matrices on
the platform session without weighted matching or scaling (`sqp_kkt_options`). MKL Pardiso replaces a pivot it cannot
take by a static perturbation and leans on refinement; two failure classes were measured -- a badly scaled K, and a
saddle-point K whose pivots must pair into 2x2 blocks -- and the walk now answers both.

- The trigger: in `solve_eqp` and `solve_bordered_eqp`, on platform numerics that reported perturbed pivots (on
  Accelerate, which reports no count: every platform factorization), the answer refined against K is measured by its
  normwise backward error in the Ruiz-equilibrated metric. Above `detail::kPlatformSolveFailureTol` = 1e-5 the
  factorization has failed.
- The response, per factorization (never sticky): the same K is retaken as D K D on a plain session, D the
  maximum-product-matching symmetric scaling (`hven/detail/linear/matching_scaling.h`, Duff & Koster 2001, Duff & Pralet
  2005), and the EQP is solved again. If those numerics still perturb pivots and the answer fails again -- on the backward
  error or on the EQP-site residual check, which sees the near-null blow-up the backward error is blind to -- K is
  retaken on a weighted-matching session (Pardiso only). The next factorization is the platform's own again.
- Where it runs (r2): the eliminated path retakes its own factorization of the same K in place and solves again (at most
  three solve rounds); a Schur stack's K0 cannot (its C was formed through K0), so a failed bordered answer requests the
  retake for the NEXT K0 factorization, a request that never outlives the QP solve. A retake that fails or throws leaves the
  platform numerics, check disarmed. Retake sessions are freed at the end of every walk solve except the one live numerics
  use.
- Unaffected: unperturbed factorizations (bit-identical), the dense arm (its own check), the SSN and IPQP tiers' factors.
- New counters `sparse_scaled_retakes`, `sparse_matched_retakes`, `sparse_retake_refusals` (`QpCounters`, `SqpCounters`,
  trace keys after `rejection_run_histogram`). The first two count the retake factorizations run, none of which is in
  `factorizations` (the active-set search's accounting); their analyses are in no counter (`solver_counters.h` says when
  one is paid). `eqp_refine_iters` counts every solve round's residual-check solves.
- IPARM-SURFACE: the SQP now configures `iparm[12] = 1` (without `iparm[10]`) on the on-demand matched session.
  Evidence: `docs/notes/data/2026-11-m8-sparse-equil-v4/`.

Rebuild: `QpCounters` and `SqpCounters` change size; code built against the old headers needs a rebuild.

## `qp/qp_options.h` -- the QP-layer option types (M8)

Additive. `IpqpOptions`, `IpqpBarrierInitialRule`, `QpMode`, `SsnSigmaRule`, `SsnHintRule` and
`SsnInfeasibilityRule` moved verbatim from `hven/sqp/sqp_options.h` to the new public header
`hven/qp/qp_options.h`, and `sqp_options.h` includes it, so every existing consumer compiles
unchanged and `hven.h` still reaches all of them. The QP engines (`detail/qp/ipqp`, `detail/qp/ssn`)
now include `qp_options.h` instead of the SQP types, and `validate(const IpqpOptions &)` is declared
there: it is the code `validate(const SqpOptions &)` runs for `advanced.ipqp`, at the same position,
with the same messages. No name, enumerator value or field changed.

## The analysis tally and the batched Schur border solve (M8)

Additive; no result moves (`docs/notes/data/2026-11-m8-pf4/`).

- `hven::linear::detail::AnalysisTally` (internal since the M8 API round, `hven/detail/linear/analysis_tally.h`; it
  was public in `hven/linear/symmetric_factor.h`): an RAII scope counting, on the calling thread, every
  symbolic analysis the platform (sparse) backend completes on any `SymmetricFactor` while it is open, and the repeats
  among them (an earlier analysis in the same tally carried the same key: pattern hash, order, stored entries, the options
  that reach the symbolic phase). Observation only.
- New counters `SqpCounters::backend_symbolic_analyses` and `backend_symbolic_repeats` (trace keys after
  `sparse_retake_refusals`): the tally over one SQP solve. `symbolic_analyses` keeps its meaning -- the border/rebuild
  path's analyses and the IPQP's -- and reads far lower on a solve that uses the elimination path, whose short-lived EQP
  factors each pay an analysis the new counter sees.
- New counters `SqpCounters::backend_solves_*`, `backend_solve_rhs_*`, `backend_solve_refine_*` (each over `ordinary`, `detector`, `polish`, `border_refine`; M8): the backend solves of one SQP solve split by the component that issued them (`hven::linear::detail::SolveTally`, `SolveContextScope`). Measurement only; twelve trace keys after `backend_symbolic_repeats`.
- `detail::SchurComplement`'s batch (`begin_batch`/`end_batch`, the walk's `sync_borders`) lands its borders with ONE
  multi-right-hand-side K0 solve (`detail::solve_mat`) instead of one solve per border.

Rebuild: `SqpCounters` changes size; code built against the old headers needs a rebuild.

## Symbolic-analysis reuse (M8)

No trajectory moves; one counter is added (`docs/notes/data/2026-11-m8-pf5/`).

- A QP-side KKT factor (`detail::KktFactor`) keeps up to `detail::kRetainedAnalyses` analyzed backend sessions besides
  its current one (eight when it landed, 32 since M8 raised it: see the constant in
  `include/hven/detail/kkt/kkt_factor.h` and `docs/notes/2026-12-qp-linear-algebra-cost.md`) and,
  when its pattern returns to one of them within a QP solve, refactorizes into that session's existing symbolic instead
  of paying a new analysis. A hit is keyed on the pattern hash, order and stored entries and confirmed by an exact
  comparison of the index arrays. The list is freed at every QP solve's exit; a swapped-in session whose
  refactorization fails is discarded. Nothing in `hven::linear` changes.
- New counters `QpCounters::symbolic_analysis_reuses` and `SqpCounters::symbolic_analysis_reuses` (trace key after
  `backend_symbolic_repeats`): the hits, over one QP solve and over one SQP solve (the latter over the same scope as
  `backend_symbolic_analyses`, which no longer counts the platform analyses the sparse-arm hits replaced and, with
  `backend_symbolic_repeats`, falls by exactly that many; a dense-arm hit replaces only the dense session's set-up).
  `symbolic_analyses` keeps its meaning.

Rebuild: `QpCounters` and `SqpCounters` change size; code built against the old headers needs a rebuild.

## The SQP's failure exits are labelled honestly (M8)

A declared status event on the SQP engine; the IPM is unchanged. Points, iterations and counters are
unchanged (reporting only); `docs/notes/2026-11-m8-rf1-design.md` section 1 has the design.

| before | after | rewrite |
|---|---|---|
| SQP `status == kNumericalError` beside `kSubproblemFailure`, `kRestorationRefused`, `kRestorationFailed` or `kRestorationNoClaim`, at a returned point inside the acceptable tier | `status == kAcceptable`, `stop_reason == kNone`, message `converged to an acceptable level: ...: exit <reason>` | a consumer that treated these as failures now sees an acceptable verdict; the tier is `SqpOptions::termination` (new; the IPM's four `acceptable_*_tol` names and defaults) |
| SQP `status == kNumericalError`, `stop_reason == kSubproblemFailure`, last QP stopped at its minor cap | `status == kStalled`, `stop_reason == kSubproblemIterationLimit` (new) | switch on the new stop reason; kStalled substitutes the best iterate under `kOnAnyNonOptimal` exactly as kNumericalError did |

- `SqpOptions::termination` (`SqpTerminationOptions`): `acceptable_stationarity_tol` 1e-2,
  `acceptable_equality_tol` 1e-3, `acceptable_inequality_tol` 1e-3, `acceptable_complementarity_tol` 1e-3;
  each finite, > 0 and >= its convergence tolerance. Same dumped names as the IPM's.
- Restoration sub-solves are never relabelled (`restoration_sub_status` keeps its values).
- A relabelled exit carries `best_iterate` only where that is the returned point
  (`returned_best_iterate`), as every kAcceptable does.

## The walk QP's release re-admission and its certificate (M8)

- A walk that re-admits the row its previous drop released no longer lowers `dual_regularization` (the x1e-2 rung,
  at most twice per solve). From that pass on, every EQP solve of the walk converges its mu-free iterative refinement
  (strict decrease, to the relative floor or ten steps) at the same `dual_regularization`. `QpCounters::
  dual_regularization_decreases` is identically 0 (kept, not removed).
- A would-be kOptimal walk exit is certified only if its exported point, read from the QP's own data, has every row
  and bound within 10 `feasibility_tol` (relative to the row's scale) and the worst |residual| x |multiplier| product
  within 100 `feasibility_tol`; otherwise the subproblem ends kNumericalError (routed by the SQP like any other).
- New counters `QpCounters::converged_refinement_arms`, `QpCounters::certificate_gate_refusals` and their
  `SqpCounters` sums (trace keys after `soc_qp_iteration_limits`).

Rebuild: `QpCounters` and `SqpCounters` change size; code built against the old headers needs a rebuild.

## The degeneracy-arm counters reach `SqpCounters` (M8)

- New counters `QpdCounters` (`core/solver_counters.h`, 14 `Index` fields named as the `QpCounters` degeneracy-arm fields),
  nested as `SqpCounters::qpd` and summed over every QP solve the SQP performs (primary, retry, SOC, elastic rungs,
  restoration) by `detail::accumulate_qpd_counters`. Trace: a trailing `"qpd"` sub-object of `sqp.solve.end`'s
  `counters` (after `ssn` and `ipqp`); `dump_counters` gains `qpd.*` keys. All 0 with the `qp.degeneracy_*` options
  off (the default). `QpCounters` is unchanged.

Rebuild: `SqpCounters` changes size (+112 bytes); code built against the old headers needs a rebuild. Aggregate
initializers of `SqpCounters` take three nested aggregates now, not two.

## The stationarity-witness reading's scaffolding (M8)

- New option `QpOptions::stationarity_witness_reading` (default false; dumped as
  `qp.stationarity_witness_reading`; `docs/options-reference.md` regenerated). It folds into the hot-handle
  options fingerprint only when set, so default options hash as before.
- New counters `StationarityWitnessCounters` (`core/solver_counters.h`, 26 `witness_*` fields),
  nested as `QpCounters::witness` and `SqpCounters::witness`; the SQP sums them at the sites that sum
  `certificate_gate_refusals` (`detail::accumulate_witness_counters`). Trace: a trailing `"witness"` sub-object
  of `sqp.solve.end`'s `counters` (after `ssn`, `ipqp` and `qpd`); `dump_counters` gains `witness.*` keys. All 0 until
  the reading lands and its option is on.
- The walk's kOptimal certification sequence is `QpEngine::terminal_certificate_gate` (a refactor; statuses,
  points and counters unchanged).

Rebuild: `QpCounters`, `SqpCounters` and `QpOptions` change size (`SqpCounters` +208 bytes over the degeneracy-arm
section's, `witness` declared after `qpd`); code built against the old headers needs a
rebuild. Aggregate initializers of `SqpCounters` take four nested aggregates now (`ssn`, `ipqp`, `qpd`,
`witness`), not three.

## qp-cert-contract (a) -- the terminal certificate counters reach `SqpCounters`

- New counters `TerminalCertCounters` (`core/solver_counters.h`, 19 `Index` fields named as the `QpCounters`
  `terminal_cert_*` fields), nested as `SqpCounters::terminal_cert` and summed over every terminal certificate
  reading of an SQP solve's subproblems by `detail::accumulate_terminal_cert_counters`: the walk's (primary,
  retry, SOC, elastic rungs, restoration) and `QpEngine::refine_on_face`'s at its four SQP call sites, which
  previously reached no SQP-visible counter. Trace: a trailing `"terminal_cert"` sub-object of
  `sqp.solve.end`'s `counters` (after `witness`); `dump_counters` gains `terminal_cert.*` keys. `QpCounters`
  is unchanged apart from carrying a refinement's readings in the answer it refined.

Rebuild: `SqpCounters` changes size (+152 bytes, `terminal_cert` declared last); code built against the old
headers needs a rebuild. Aggregate initializers of `SqpCounters` take five nested aggregates now.

## qp-cert-contract (b) -- `QpStatus::kInexact` and the driver's acceptance rule

- New `QpStatus::kInexact` (value 4): the QP solver stopped at its own answer -- finite, in the box,
  stationary on its final face, multipliers kept -- but the terminal certificate still fails after the
  bounded repairs. The reason and readings are on `QpSolution::certificate` (a `detail` type; public
  naming is a later API round). `kOptimal` is never returned on a point that fails the certificate;
  `kNumericalError` keeps "no usable answer" and the structural row / bound / row-accuracy-cap
  refusals. A `switch` over `QpStatus` needs the new case; the trace spells it `inexact`.
- `QpEngine::refine_on_face` (detail) returns the `QpStatus` outcome (`kOptimal`, `kInexact`,
  `kNumericalError`) instead of `bool`.
- `detail::TerminalCertificate` gains `curvature` (x'Hx at the point read).
- New counters: `QpCounters::terminal_cert_inexact` (and `TerminalCertCounters::terminal_cert_inexact`,
  the trace's `terminal_cert` object, now 20 keys), and eleven direct `SqpCounters` fields
  `qp_inexact_accepted_{row_gray,stationarity,complementarity,second_order,main,soc,elastic,face}` and
  `qp_inexact_refused_{sign,reading,curvature}`, appended last among the direct fields (trace keys after
  `stationarity_polish_adoptions`). `terminal_cert_refusals` now counts only `kNumericalError` exits.

Rebuild: `QpCounters` and `SqpCounters` change size (`SqpCounters` 2120 -> 2216 bytes).

## Renames, moves and removals (M8)

Each row is a compile error at the old name, fixed by using the new one; values, defaults and
behaviour are unchanged unless the row says otherwise. The CHANGELOG's "the M8 final API round"
section gives the reason for each.

| before | after |
|---|---|
| `StopReason::kRestorationWorkLimit` (trace `restoration_work_limit`) | `StopReason::kRestorationStalled` (trace `restoration_stalled`); the result message now says the restoration phase stalled |
| `StopReason::kInconsistentEqualities` (trace stop reason `inconsistent_equalities`) | removed (no engine produced it); the stop reasons after it are renumbered, so compare enumerators or `to_string`, never integers. `MessageKind::kInconsistentEqualities` is unchanged |
| `MessageKind::kInterruptSkippingPhases`, `kStopRequestedSkippingPhases` | `MessageKind::kStopSkippingPhases` (trace `stop_skipping_phases`, `s` = `callback` / `token`); the message kinds after it are renumbered |
| `ElasticEntry`, `ElasticLadderRow` | `SqpElasticEntry`, `SqpElasticLadderRow` (trace keys unchanged) |
| `SqpAdvancedOptions::qp_dump_dir`, `ssn_lm_sigma_c`, `ssn_lm_sigma_exponent`, `elastic_rho0_headroom_rungs` | `qp_dump_directory`, `ssn_levenberg_marquardt_scale`, `ssn_levenberg_marquardt_exponent`, `elastic_rho_initial_headroom_rungs` (the options dump uses the new names) |
| `IpmLinearOptions::dense_factorization`, `SqpLinearOptions::dense_factorization`, `linear::SymmetricFactor::Options::dense_factorization` (dump `linear.dense_factorization`) | `dense_policy` on all three (dump `linear.dense_policy`) |
| `IpmLinearOptions::max_dense_dimension`, `SqpLinearOptions::max_dense_dimension` (dump `linear.max_dense_dimension`) | removed; `validate()` refused every engaged value, so no result changes. `linear::SymmetricFactor::Options::max_dense_dimension` is unchanged |
| `QpSolveOverrides` (`<hven/qp/qp_types.h>`) | `hven::detail`, `<hven/detail/qp/qp_solve_overrides.h>`; no public entry point accepts it |
| `linear::SolveContext`, `kSolveContextCount`, `SolveContextScope`, `SolveTally`, `AnalysisTally` (`<hven/linear/symmetric_factor.h>`) | `hven::linear::detail`, `<hven/detail/linear/analysis_tally.h>`; the `SqpCounters` fields they feed are unchanged |
| `options_fingerprint(const QpOptions &, int)` (`<hven/qp/qp_types.h>`) | `hven::detail::options_fingerprint`, which also folds the engine's experimental configuration |
| `QpCounters::certificate_gate_refusals`, `SqpCounters::certificate_gate_refusals` | removed (no code wrote them) |
| `TerminalCertCounters`, its `terminal_cert_*` fields, `SqpCounters::terminal_cert`, `QpCounters`' flat `terminal_cert_*` fields | `TerminalCertificateCounters` with the prefix dropped (`terminal_cert_row_gray` is `row_feasibility`), `SqpCounters::diagnostics.terminal_certificate`, `QpCounters::diagnostics.terminal_certificate`; trace and `dump_counters` `terminal_certificate.<name>` |
| `dep_grey_rereads`, `dep_grey_reread_dependent` | `dep_gray_rereads`, `dep_gray_reread_dependent` |
| `counters.<field>` for every field outside the core lists | `counters.diagnostics.<field>` (trace `counters.diagnostics.<key>`, `dump_counters` `diagnostics.<name>`). Core: the 21 `SqpCounters` fields listed in the CHANGELOG, `QpCounters`' `minor_iters`, `factorizations`, `symbolic_analyses`, `dense_factorizations`, and every `IpmCounters` field. `docs/counters.md` states the two tiers |
| -- | `IpmOptions::experimental`, `SqpOptions::experimental` (`ExperimentalOptions`) and `ExperimentalCounters` at the end of each diagnostics block: unstable keys, set by name or by the typed tags of `<hven/experimental/options.h>` / `counters.h`, which the umbrella header does not include. `docs/stability.md` states their rules |

Rebuild: every options, counters and record struct named above changes size.

## The degeneracy arms are removed (M8)

The five opt-in degeneracy arms of the walk QP are removed. They were never evaluated as defaults,
and the default walk handles degenerate cycling with the cycle-proof memory.

| before | after |
|---|---|
| `QpOptions::degeneracy_repair_key`, `degeneracy_drop_band`, `degeneracy_ratio_band`, `degeneracy_exchange_band`, `degeneracy_perturbation` (options dump `qp.degeneracy_*`) | removed: naming one is a compile error; delete the assignment. The solve then runs the default walk, which is what every caller that left them `false` (the default) already ran. |
| `QpdCounters`, `SqpCounters::diagnostics.qpd`, `HVEN_QPD_COUNTERS_FIELDS`, `detail::accumulate_qpd_counters` | removed |
| `diagnostics.qpd.perturb_activations`, `perturb_resets`, `perturb_resumes`, `cycle_events`, `cycle_stops`, `point_memory_holds` (C++, trace, `dump_counters`) | `SqpCounters::diagnostics.<same name>` (trace `counters.diagnostics.<name>`, `dump_counters` `diagnostics.<name>`); same values. `QpCounters::diagnostics.<name>` unchanged. |
| the eleven arm counters `repair_order_snaps`, `drop_band_repicks`, `ratio_band_ties`, `ratio_band_repicks`, `band_closing_repicks`, `band_pin_shift_admits`, `band_flag_extra_passes`, `band_closing_passes`, `band_budget_exhausted`, `exchange_band_repicks`, `exchange_leaver_residual_drops` (QP diagnostics and SQP `qpd`) | removed (each was 0 on every solve with the arms off) |
| a version-1 QP dump with `rk=1`, `db=1`, `rb=1`, `eb=1` or `pt=1` on its `result` line | refuses to load, naming the removal: it recorded a solve under an arm that no longer exists |
| the QP replay tools' `rk`, `db`, `rb`, `eb`, `pt` arms | removed |

`perturb_activations`, `perturb_resets` and `perturb_resumes` are not zero by construction: the
cycle-proof memory's first cycle event arms the lazy data perturbation on the default path.

**Correction (a declared behaviour change, found after the round).** "The default walk" above is
not exactly the walk that callers who left the arms `false` ran before this step, and "same
values" holds except as follows. The removal did not change source arithmetic, but it changed
generated code. In the walk's near-tie test `rho = max(0, slack - alpha_min * rate)`, the product
`alpha_min * rate` now has a single use, and under the library's fast-math build it is contracted
into a fused multiply-add. Where the tie band is narrower than one unit in the last place of the
slack, the fused and unfused results can fall on opposite sides of the band, which changes whether
the degeneracy perturbation activates. Observed effect: 2 of 284 training-set cell-runs (CUTEst
STEENBRD and STEENBRE, default SQP configuration) take a different but equally valid path to the
same local minimum, and their counters differ accordingly; every other measured cell is identical.

Rebuild: `QpOptions`, `SqpOptions`, `QpCounters` and `SqpCounters` change size; code built against the
old headers needs a rebuild. Aggregate initializers of `SqpDiagnosticCounters` take four nested
aggregates now (`ssn`, `ipqp`, `terminal_certificate`, `experimental`).

## Three SQP restoration and scaling levers become experimental keys (M8)

The three opt-in SQP levers below are no longer options fields. Each is an experimental key of the
SQP layer, set through `SqpOptions::experimental` and read back the same way; absent means the
default, which is the removed field's default, so a caller that never set them sees no change.

| before | after |
|---|---|
| `SqpAdvancedOptions::restoration_slack_reset` (bool, default `false`; options dump `advanced.restoration_slack_reset`) | `opts.experimental.set("sqp.restoration_slack_reset", true)` (bool, default `false`); a key that is set is dumped as `experimental.sqp.restoration_slack_reset = true`, among the experimental lines at the dump's end; an unset key is not dumped |
| `SqpAdvancedOptions::restoration_proximity` (double, default `0.0`) | `opts.experimental.set("sqp.restoration_proximity", zeta)` (double, default `0.0`, finite and >= 0) |
| `SqpOptions::row_scaling_power_of_two` (bool, default `false`) | `opts.experimental.set("sqp.row_scaling_power_of_two", true)` (bool, default `false`) |
| a negative, NaN or infinite `restoration_proximity` refused by the solver's `validate()` ("... 0 is OFF") | refused at `set` by the registry's range check ("experimental option 'sqp.restoration_proximity' (v) must be finite, >= 0"), and re-checked by `validate()`; `restoration_proximity > 0` with `QnMode::kLbfgsDamped` is still refused by `validate()`, the message now naming `sqp.restoration_proximity` |

Naming a removed field is a compile error; replace the assignment by the `set` call. An interior-point
options object refuses the three keys as SQP-only. 0.2.3 removes `sqp.restoration_slack_reset` and
`sqp.row_scaling_power_of_two` again: they throw at `set`, and leaving them out is the solve with
them off. Rebuild: `SqpOptions` and `SqpAdvancedOptions` change size.

## Why a QP subproblem ended `kInexact` (M8)

New public types in `hven/core/solver_status.h`: `QpInexactReason` (the first condition of the
QP's optimality test a `kInexact` answer fails) and `QpInexactDisposition` (what the SQP engine did
with that answer), each with `to_string`. `docs/qp-subproblems.md` states both and the acceptance
rule. Nothing a caller reads today changes meaning: `qp_status` on the callback and the trace row is
still the effective status (an accepted inexact answer reads `kOptimal`, a refused one
`kNumericalError`).

| before | after |
|---|---|
| `SqpCounters::diagnostics.qp_inexact_accepted_row_gray` | `qp_inexact_accepted_row_feasibility` |
| `SqpCounters::diagnostics.qp_inexact_accepted_second_order` | `qp_inexact_accepted_second_order_unverified` |
| `SqpCounters::diagnostics.qp_inexact_refused_sign` | `qp_inexact_refused_multiplier_sign` |
| `SqpCounters::diagnostics.qp_inexact_refused_reading` | `qp_inexact_refused_residual` |
| (the same four keys in the trace's `solve.end.counters` and the counters JSON) | renamed as above |
| -- | `SqpIterationInfo::qp_inexact_reason`, `qp_inexact_disposition` (`std::optional`, both present iff the row's QP answer was raw `kInexact`) |
| -- | trace `iter.sqp.qp_inexact_reason`, `iter.sqp.qp_inexact_disposition` (trailing keys, string or `null`) |
| -- | `SolveRecord::inexact_reason` (`std::optional`, present iff `status` is `kInexact`) |

A reader of the trace that pins the `sqp` block's key count sees 38 keys (was 36). Naming a renamed
counter is a compile error; use the new name. Rebuild: `SqpIterationInfo`, `SqpIterationRow` and
`SolveRecord` change size.

## Iteration records: one shape for both engines (M8)

`IpmIterationRow` and `SqpIterationRow` are removed. An `IterationRecord` (`IpmResult::history`,
`SqpResult::history`, the trace `iter` row) carries the SAME engine block as the callback's
`IterationEvent`, plus an unstable `diagnostics` member:

```cpp
struct IterationRecord {
    /* core, unchanged */
    std::optional<IpmIterationInfo> ipm;   // the type IterationEvent::ipm carries
    std::optional<SqpIterationInfo> sqp;   // the type IterationEvent::sqp carries
    IterationDiagnostics diagnostics;      // .ipm / .sqp: everything else the row reported
};
```

`IpmIterationInfo` / `SqpIterationInfo` moved from `solve_result.h` to
`hven/solver/iteration_record.h` (included by `solve_result.h` and `hven.h`, so includes need no
change).

| before | after |
|---|---|
| `rec.ipm->phase`, `mu`, `alpha_primal`, `alpha_dual`, `line_search_trials`, `regularization_primal`, `regularization_dual`, `inertia_corrections` | unchanged (`IpmIterationInfo`) |
| `rec.ipm->alpha_scale`, `regularization_primal_total`, `proximal_primal`, `perturbed_pivots`, `barrier_objective`, `feasibility_eq`, `feasibility_ineq`, `merit`, `merit_penalty_1`, `merit_penalty_2`, `max_multiplier_eq`, `max_multiplier_ineq`, `first_rejected_trial`, `theta_first_rejected`, `eval_exceptions` | `rec.diagnostics.ipm->...` |
| `rec.sqp->depth`, `trust_radius`, `violation_l1`, `regularization_dual`, `qp_solved`, `qp_status`, `qp_inexact_reason`, `qp_inexact_disposition`, `qp_minor_iterations`, `active_set_size`, `verdict`, `elastic`, `tr_binding`, `cap_binding` | unchanged (`SqpIterationInfo`) |
| `rec.sqp->mode`, `qp_factorizations`, `elastic_clamped`, `restoration_seed_used`, `ipqp_least_infeasible_primal`, `ipqp_farkas_corroborated`, `active_set_delta`, `weak_active_rows`, `near_active_rows`, `active_rows`, `active_lower_sides`, `active_upper_sides`, `switching_ratio`, `ladder`, `pred_df`, `f_trial`, `h_trial`, `soc_f`, `soc_h`, `h_lin`, `qp_minor_iterations_total`, `qp_factorizations_total`, `factorizations_delta`, `t_s` | `rec.diagnostics.sqp->...` |
| `IterationEvent::ipm->alpha_primal` / `alpha_dual` NaN, `regularization_primal` / `regularization_dual` / `line_search_trials` / `inertia_corrections` 0 at a phase's first point | `std::nullopt` |
| `IterationEvent::ipm->inertia_corrections == -1` (non-finite Newton direction) | `std::nullopt` (the trace row's `null`) |
| `IterationEvent::sqp->verdict`, `regularization_dual`, `qp_status`, `qp_minor_iterations` on a row with `qp_solved == false` (defaults) | `std::nullopt` |
| trace `iter.ipm.<key>` / `iter.sqp.<key>` for a key in the diagnostics rows above | `iter.diagnostics.ipm.<key>` / `iter.diagnostics.sqp.<key>` (same name, same value) |

The values do not change. Code that read a now-optional callback member as a number writes
`*e.ipm->alpha_primal` behind a presence check (or `value_or`). A reader of the trace that read a
moved key looks one level down, under `diagnostics`; the stable `ipm` / `sqp` objects are frozen
with trace v1, `diagnostics` may change at any breaking release without a deprecation period, never in a
patch release (`docs/trace-schema-v1.md` section 6.1 defines the term). Rebuild: `IterationRecord`,
`IpmIterationInfo` and `SqpIterationInfo` change size.

The two carriers keep their timing on the interior-point engine: the event describes the step that
REACHED its point (it fires before the point is factorized), the record the step taken FROM it, and
the event's `alpha_primal` / `alpha_dual` are the fraction-to-boundary maxima where the record's are
the lengths actually taken (identity 5 of `docs/trace-schema-v1.md`). On the SQP the event's block
and the record's are equal, member for member.

## Trace keys are the members' names (M8)

A trace key is now the C++ member's name, and a duration is `<what>_seconds`. Key and member are
renamed together; values, key order and meanings are unchanged.

| record | before (key and member) | after |
|---|---|---|
| `solve.end` (`SolveEndTraceEvent`) | `wall_s` | `wall_seconds` |
| `solve.end.ipm` (`IpmSolveEndInfo`) | `total_time_s`, `pre_time_s`, `func_time_s`, `kkt_time_s`, `print_time_s`, `solver_init_time_s`, `misc_time_s` | `total_seconds`, `preprocessing_seconds`, `evaluation_seconds`, `kkt_seconds`, `print_seconds`, `solver_initialization_seconds`, `other_seconds` |
| `solve.end.sqp` (`SqpSolveEndInfo`) | `obj_scale`, `col_spread` | `objective_scale`, `column_spread` |
| `solve.begin.ipm` (`IpmSolveBeginInfo`) | `n_reduced`, `me`, `mi`, `max_acceptable_iterations`, `initial_mu`, `obj_scale`, `kkt_dim`, `kkt_nnz` | `reduced_variables`, `equality_rows`, `inequality_rows`, `acceptable_iterations`, `barrier_initial`, `objective_scale`, `kkt_dimension`, `kkt_nonzeros` |
| `solve.begin.sqp` (`SqpSolveBeginInfo`) | `me`, `mi`, `ws_algebra` | `equality_rows`, `inequality_rows`, `working_set_algebra` |
| `iter.sqp` (`SqpIterationInfo`) | `tr_binding`, `cap_binding` | `trust_region_binding`, `step_limit_binding` |
| `iter.diagnostics.sqp` (`SqpIterationDiagnostics`) | `t_s`, `pred_df` | `elapsed_seconds`, `predicted_decrease` |
| `iter` core (`IterationRecord`), keys unchanged | members `stationarity` / `tested_stationarity` (keys `stationarity_caller` / `stationarity`); likewise feasibility and complementarity | members `stationarity_caller` / `stationarity`, the keys' names |
| `iter` core (`IterationRecord`), step 12c | keys `iter`, `step` (members `iteration`, `step_norm`) | keys `iteration`, `step_norm`, the members' names |
| `message` (`MessageTraceEvent`), step 12c | `iter` (key and member) | `iteration` |
| `ipm.phase.exit` (`IpmPhaseExitTraceEvent`; the row's index is `IpmIterate::iteration`), step 12c | `iter`, `total_s`, `func_s`, `kkt_s`, `print_s` (and `IpmIterate::iter`) | `iteration`, `total_seconds`, `evaluation_seconds`, `kkt_seconds`, `print_seconds` (and `IpmIterate::iteration`) |
| `ipm.kkt_analysis` (`IpmKktAnalysisTraceEvent`), step 12c | `kkt_dim`, `nnz`, `analysis_time_s` | `kkt_dimension`, `kkt_nonzeros`, `analysis_seconds` |

**The core members swap: no compiler error catches it.** `IterationRecord::stationarity` used to be
the caller-unit value and is now the TESTED value (the scaled problem's, what the convergence test
compares with `optimality_tol`; equal to the caller value on an unscaled solve). Code that read
`rec.stationarity` for the caller-unit number reads `rec.stationarity_caller`; code that read
`rec.tested_stationarity` reads `rec.stationarity` (it no longer compiles, so it is found). The
callback's `IterationEvent::stationarity` is unchanged: still the caller-unit value. A trace reader
that read a renamed key reads the new one; every other key is unchanged. `iter.diagnostics` and
`solve.end.counters` are the schema's two extensible regions (section 6.1 of
`docs/trace-schema-v1.md`): a reader treats a missing key there as absent.

**One join key, one name (step 12c).** The row index that joins records was `iter` on three records
(the `iter` record, `message`'s requesting row, `ipm.phase.exit`'s selected row); it is `iteration` on all
three, and an IPM row joins its phase events on (`ipm.phase`, `iteration`). A reader that joined on `iter`
joins on `iteration`; the record NAME `iter` (`"ev":"iter"`) is unchanged. C++ code that read
`MessageTraceEvent::iter` or `IpmIterate::iter` reads `::iteration` (the old names no longer compile).

## Reported bound complementarity: a signed price belongs to its active bound (M8)

`SolveResult::stationarity` and `complementarity` (and the same three on `IterationEvent` and the
best-iterate snapshot) are unchanged in meaning except for one input: which bound a signed bound
price `z_j` prices. The interior-point engine's `z = z_lower - z_upper` is split by sign as before.
The SQP engine exports `z_j = (grad L)_j` at an active bound, and its sign alone is the wrong
witness there: a rounding-level wrong-signed price at an active lower bound used to be read as an
upper-bound price and multiplied by the distance to the upper bound. Now, on the SQP engine:

| coordinate | complementarity | stationarity |
|---|---|---|
| exactly one finite bound within `feasibility_tol` | `\|z_j\|` x distance to THAT bound | also the wrong-signed part of `z_j` (`max(-z_j,0)` at a lower bound, `max(z_j,0)` at an upper one) |
| fixed variable, `l_j == u_j` | nothing (the violation is in `feasibility`) | `\|grad L - z\|` only |
| neither bound active | by sign, as before | also `\|z_j\|` when it prices a bound that does not exist |
| both bounds active (narrow box, `l_j < u_j`) | by sign, as before | unchanged |

What moves: only values at a point where some `z_j` has the wrong sign at its active bound, or
prices an absent bound, or is a fixed variable off its value. Example: hs071 from the start
`(1, 5, 5, 1)` with zero row prices has `z = grad f = (12, 1, 2, 11)`; `z_2 = 1` and `z_3 = 2` are
wrong-signed at their active upper bounds. Before: `complementarity = 2 x (5 - 1) = 8`,
`stationarity = 0`. After: `complementarity = 0`, `stationarity = 2`. Solver behaviour (iterates,
statuses, counters, `SqpResult::convergence`) does not change.

A limitation of releases before 0.2.3: the SQP's termination test contained no
bound-complementarity term -- bounds entered it only through its sign-tolerant stationarity, at the
engine's own activity tolerance and units. In those releases a `kOptimal` SQP solve bounded
`SqpResult::convergence`, not by itself the reported `complementarity`, which on a problem with
bounds could be the larger. From 0.2.3 the test also charges a bound's price times the distance to
that bound, where the variable is within `common.feasibility_tol` of it; a price that pays for a
side the variable is not near stays in the stationarity.

Comparable solvers: Ipopt keeps two nonnegative bound multipliers and never produces a
wrong-signed price, so its products are the sign split above. SNOPT's user guide (Major optimality
tolerance, (7.2)) also splits its reduced cost by sign but caps the distance at 1 and divides by
`||pi||`, which bounds a wrong-signed reduced cost's charge by its magnitude; hven charges that same
magnitude to `stationarity` (the dual residual of the sign-constrained KKT system, as the SQP's
own test reads it) and keeps the products uncapped and in the caller's units.

## Retired option values (the v0.2.0 truth pass)

Option values that lost their pre-registered selection, were rejected by a ratification, or were
never referenced are removed. They were stable-tier enumerators of ordinary options fields, not
experimental keys, so no experimental tombstone applies (`removed_experimental_options()` lists
keys only); this table and the CHANGELOG are their record. Naming a removed enumerator is a compile
error. The library has no by-name path for them: `dump_options` writes the names but nothing in the
library parses them back; the one string path in the repository, the corpus runner's command line,
refuses a removed spelling naming the removal (noted per row). No surviving enumerator changes its
integer: a removed value's integer becomes a hole that `validate()` refuses naming the removed
enumerator, at the tail of an enum as in its middle, and that no later enumerator reuses. Option enums are inputs, unlike
`StopReason`, whose renumbering above was acceptable because it is an output the solver produces
and nobody feeds back; a stale stored option integer that silently selected a different algorithm
would be a wrong behaviour without an error, the class these removals gate against.

| removed | what happens now | replacement |
|---|---|---|
| `IpmStepLengthRule::kEqualityMultipliersDual` (options dump `advanced.step_length_rule = kEqualityMultipliersDual`) | compile error; the integer 2 is refused by `validate()` ("advanced.step_length_rule is 2: 2 was kEqualityMultipliersDual, removed in 0.2.0; ...") | `kEqualityMultipliersPrimal` (the default) or `kAllMinimum` |
| `IpmStepLengthRule::kEqualityMultipliersMaximum` (dump `kEqualityMultipliersMaximum`) | compile error; the integer 3 is refused by `validate()` ("advanced.step_length_rule is 3: 3 was kEqualityMultipliersMaximum, removed in 0.2.0; ...") | `kEqualityMultipliersPrimal` (the default) or `kAllMinimum` |
| `IpmSolvePhaseMode::kOptimizeWithoutObjective` (options dump `advanced.solve_phase_mode = kOptimizeWithoutObjective`) | compile error; `kSolveEquations` keeps 2, and the integer 1 is refused by `validate()` ("advanced.solve_phase_mode is 1: 1 was kOptimizeWithoutObjective, removed in 0.2.0; ...") | `kSolveEquations` (the default; the feasibility system) or `kOptimize` (the optimality iteration with the objective) |
| `SsnSigmaRule::kResidualAlways` (options dump `advanced.ssn_sigma_rule = kResidualAlways`) | compile error; the integer 2 is refused by `validate()` ("advanced.ssn_sigma_rule is 2: 2 was kResidualAlways, removed in 0.2.0; ..."); `hven_sqp_corpus --ssn-sigma-rule residual-always` is refused, naming the removal | `kResidualArmed` (the residual sizing once the ladder arms) or `kLadder` (the default) |
| `SsnHintRule::kWatchdog` | removed with its selector (next row): it left `SsnHintRule` one value, and a one-valued selector is an option that does nothing (design principles section 8) | none: the hinted first SSN step always takes the iteration-0 exemption, the old default |
| `SsnHintRule` (enum, with `kIterationZeroFree`) and `SqpAdvancedOptions::ssn_hint_rule` (options dump `advanced.ssn_hint_rule`) | removed: naming either is a compile error; the options dump loses the line; `hven_sqp_corpus --ssn-hint-rule <any value>` (`watchdog` or `exempt`) is refused, naming the removal | delete the assignment; the behaviour is the old default's (`kIterationZeroFree`), bit for bit |
| internal: `detail::SsnOptions::hint_rule`, `watchdog_q`, `detail::kSsnWatchdogQ`, `detail::SsnResult::watchdog_returns`; the probe mode `hven_sqp_ssn_safeguard_probe lever-watchdog` | removed (the probe mode exits 2 naming the removal) | none |
| `SqpRestorationCurvature::kRegularized` (options dump `advanced.restoration_curvature = kRegularized`) | compile error; `kModelThenRegularized` keeps 2, and the integer 1 is refused by `validate()` ("advanced.restoration_curvature is 1: 1 was kRegularized, removed in 0.2.0; ...") | `kModelThenRegularized` (the default: the phase runs on the solve's curvature and restarts on the same regularized model at its first failed subproblem, under `kExact`) or `kModel` |

Rebuild after the `ssn_hint_rule` removal: `SqpAdvancedOptions` and `SqpOptions` shrink by 8 bytes
(the field and the padding it forced; macOS arm64 measured 424 -> 416 and 760 -> 752, Linux
x86-64 432 -> 424 and 768 -> 760).

## The QP second-order report (M8)

New, no rewrite needed (reporting only; no solver behaviour changes):

- STABLE: `hven::QpSecondOrder` (`<hven/core/qp_second_order.h>`, also in `<hven/hven.h>`;
  `kCertified`, `kConvex`, `kIndicated`, `kUnverified`, spelled `certified`, `convex`,
  `indicated`, `unverified`), `SqpIterationInfo::qp_second_order`, `SolveRecord::second_order`,
  and the trace key `iter.sqp.qp_second_order` (a string or `null`, after
  `step_limit_binding`).
- DIAGNOSTIC: `QpSecondOrderDiagnostics` and its types, `SqpIterationDiagnostics::qp_second_order_diagnostics`
  (trace key `iter.diagnostics.sqp.qp_second_order_diagnostics`), `SolveRecord::second_order_diagnostics`,
  and the counters `counters.diagnostics.qp_second_order_{certified,convex,indicated,unverified}`.
- Meanings and placement: `docs/qp-subproblems.md`, "Second-order evidence".

Breaks:

| before | after | rewrite |
|---|---|---|
| an exhaustive list of `SqpIterationInfo` / `SqpIterationDiagnostics` members (e.g. a hand-written equality) | one more member each | add `qp_second_order` / `qp_second_order_diagnostics`; compare them as optionals |
| object code built against the earlier layouts | `SqpIterationInfo`, `SqpIterationDiagnostics`, `IterationRecord`, `SolveRecord`, `SqpCounters` change size | rebuild |
| prose and comments calling the walk's inertia read a "trusted verdict" | an agreeing inertia read: evidence, not a proof | none in code; `QpInexactReason::kSecondOrderUnverified` and the acceptance rule are unchanged |

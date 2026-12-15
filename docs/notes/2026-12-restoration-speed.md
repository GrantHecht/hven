# Restoration that is too slow or stalls, and the elastic weight (resto-slow, 2026-12)

Branch `resto-slow` from m8 b830743c1. Follows `2026-12-restoration-invariant.md` (resto-mono),
which left three restoration failure classes as "a design, not a local fix": the phase too slow
for the budget (37 cells: HS99EXP 22, NET1 13, LAKES 1, NET3 1), the phase stall window (26:
LAKES 20, HS99EXP 6) and the phase walking to a non-finite point (16: S365). Counters and
statuses only; nothing here quotes a timing. Data: `$HVB_DATA/tmp/resto-slow/` (README there).

## 1. The classes on m8 b830743c1

The 79 cells of the three classes (taken from the resto-mono per-cell mechanism classification of
`remeasure-diag`, the TRAIN-238 starts, the two `caller_step_limit` corpora and NLP-46) re-run on
m8 b830743c1 (`resto-followup`'s binary), co-run: one process per physical core of one box lane,
`MKL_NUM_THREADS=1`, 600 s per cell. **All 79 still fail**, with the same statuses as at
cc6717b33.

**An independent oracle.** IPOPT 3.14 (cyipopt 1.7, exact Hessian, `tol` 1e-8, dense CUTEst
derivatives through the C interface; `tools/ipopt_cutest.py`, finite-difference checked) on the
same problems, as stated and with the objective replaced by 0 (the pure feasibility problem):

| problem | IPOPT, the NLP | IPOPT, feasibility only |
|---|---|---|
| HS99EXP | optimal, 19 iterations, f = -1.26000625e12 | feasible, 7 |
| NET1 | optimal, 43 | feasible, 28 |
| LAKES | optimal, 14, f = 350525.1 | feasible, 16 |
| NET3 | optimal, 192 | feasible, 64 |
| S365 | restoration failed | restoration failed |

So HS99EXP, NET1, NET3 and **LAKES are feasible** -- LAKES's SIF comment "Probably infeasible" is
wrong, and its 20 stall-window exits are not honest stops at an infeasible stationary point. S365
is the exception (section 2.4).

## 2. Mechanisms, on fresh traces

### 2.1 The main loop spends ~40 majors shrinking the radius before restoration

HS99EXP (TRAIN, `default`): the start violates the rows by h = 1.44e6 (l1). Every QP is
incompatible within the radius, so every major is the elastic tier's. **The elastic weight is not
small**: the ladder is at rho = 1e8 (its maximum) on every one of the 50 main majors of every
default-config HS99EXP cell, and of the NET1 caller-step-limit cells (trace `ladder.rho`). The
elastic step does minimize the linearized violation inside the radius -- it simply cannot reduce it
by more than about the radius (the violation sits in rows whose closing variables must move by
~1e5). The funnel's h-type test (Eq. (12)) wants `h_new <= 0.99 * width`; once the width has
caught up with h (eight h-steps), a 1% reduction (~1e4) is out of reach at R = 256, the step is
refused (`reject_h_funnel`), the radius halves -- and halving can only make the attainable
reduction smaller. 41 refusals take the radius from 256 to 1e-10, where the floor requests
restoration. The same pattern costs 37-42 majors on every LAKES, NET1 (`caller_step_limit` 0.1)
and HS99EXP cell and 17-22 on every S365 cell (`reject_h_funnel` counts, all target cells).

The resto-mono inference "the main loop's elastic weight is too small for the scale" is refuted.

### 2.2 The phase is limited by an absolute ceiling on the linearization error

In the phase, h is the WRAPPER's row violation `|c(x) + sigma (s+ - s-)|`, which at the start
point is 0 by construction and afterwards is exactly the linearization error of the rows the step
moved (the QP moves the slacks along the linearization). The phase funnel is seeded from that h0
~ 0, so its width is the absolute floor `kFunnelTauBar` = 100 (raw row units), and the width only
shrinks after that. Every phase rejection on the uncapped target cells is `reject_funnel_ceiling`
(HS99EXP 61, LAKES 24, NET3 14 per cell): a trial whose curved rows move 100 units away from their
linearization is refused, whatever the violation being restored (1e4 on LAKES, 1e6 on HS99EXP).
The radius then oscillates between the largest radius whose error stays under the width and twice
that (LAKES: 2-4-8; HS99EXP sqp-qn: 16384-32768), and the phase gains about the radius per two
majors. On LAKES that is ~4% of h per stall window, so the window cuts the phase: **"stall" there
measures a slow phase, not a stationary one** (the window asks for 10% over its factorizations).

IPOPT's restoration also carries p and n as NLP variables, but its restoration filter's
theta_max is `resto.theta_max_fact` = 1e8 times max(1, theta) (`IpRestoMinC_1Nrm.cpp`) -- no
absolute ceiling of the kind that binds here.

### 2.3 The regularized curvature caps the step at O(1) far from feasibility

After a failed phase QP (the `kModelThenRegularized` switch), the phase runs on
B = mu D^2 with mu = min(1, h). NET1 (`caller_step_limit` 1, x1): h = 1.5e3, the phase step is
interior to its radius (64) at length 1.467 every major and the violation falls by 1.467 per major
(actual reduction twice the predicted: the true l1 has no curvature along the step). The rule is
cited as Levenberg-Marquardt's mu ~ ||c|| (Yamashita-Fukushima 2001, Fan-Yuan 2005), but those
rates are for the least-squares objective, whose gradient J^T c shrinks with ||c||; the l1
objective's gradient is O(1) whatever h is, so at mu = 1 the step is O(1/d^2) however far the
point is from feasibility. 16 of the 79 cells switch.

### 2.4 S365's non-finite point is the problem's

S365's elements PX and QX are `ROOT + Y^2` with ROOT = sqrt(X^2) = |X| and gradient X / ROOT,
which is 0/0 at X = 0. The phase drives x2 (and x3) to exactly 0 -- the l1 violation decreases
toward that face -- where the values are finite and the Jacobian is NaN (checked through the CUTEst
interface: a non-finite Jacobian at x2 = 0 and at x2 = 1e-300). hven's existing non-finite step
rollback (M7 W2 R2-1) does what IPOPT and Uno do on an evaluation error -- reject, shrink, retry
(62 rollbacks on TRAIN sqp-qn x1) -- until the radius floor. IPOPT itself ends "restoration
failed" on S365 from the same start. The derivative is undefined where the violation's minimum
lies (S365MOD exists to remove the kink); the exit is honest, and nothing here changes it.

## 3. Prior art

(Papers and documentation; IPOPT 3.14.19 source (EPL) and Uno at aca3551 (MIT) read, nothing
copied; SNOPT's user guide only.)

- **IPOPT** (Waechter & Biegler 2006, Sec. 3.3). Restoration minimizes
  `rho sum(p + n) + zeta/2 ||D_R (x - x_R)||^2`, rho = `resto_penalty_parameter` = 1e3,
  zeta = sqrt(mu), D_R = diag(1/max(1, |x_R,i|)) (`IpRestoIpoptNLP.cpp`). p and n are initialized
  in closed form for x (`IpRestoIterateInitializer.cpp`; n = a + sqrt(a^2 + b), the mu-smoothed
  max(0, -c)), and are reset to that closed form for the current x only by the
  restoration-within-restoration (`IpRestoRestoPhase.cpp`), when the phase's own line search fails.
  The restoration filter's theta_max is 1e8 max(1, theta_ref). Exit: acceptable to the original
  filter and theta <= max(kappa_resto theta_entry, ...), kappa = 0.9. **Infeasibility is in raw row
  units** (no row scaling of theta beyond the NLP's own gradient-based scaling). **Fast
  convergence** comes from Newton steps on the barrier restoration problem (no trust region).
  **Evaluation errors**: `Eval_Error` in the line search cuts alpha by `alpha_red_factor` = 0.5 and
  skips the SOC; restoration uses the same line search.
- **filterSQP** (Fletcher & Leyffer 2002; Fletcher, Gould, Leyffer, Toint, Waechter 2002; KLV
  arXiv 2409.09208 Sec. 2.3): restoration minimizes the l1 violation `||c(x)||_1` with a trust-region
  SLP/SQP whose subproblem carries the elastic variables u, v (`c + A d - u + v = 0`); the elastic
  variables live in the subproblem only, so the restoration merit is the true violation at x.
- **SNOPT** (Gill, Murray & Saunders 2005; SNOPT 7 guide): elastic mode on an infeasible QP or
  QP multipliers above `sigma_k * omega`, with gamma = sigma_k * omega, sigma_k = 1 + ||g(x_k)||_inf,
  `Elastic weight` omega = 1e4; gamma times 10 at an elastic optimum with nonzero v, w; at the
  maximum, locally infeasible. The elastic variables are QP-level; the merit is the true violation.
- **Uno** (Vanaret & Leyffer, arXiv 2406.13454; `l1RelaxedProblem`, `TrustRegionStrategy`): the
  elastic variables are NLP-level (set at the switch to restoration: IPOPT's closed form under the
  IPM, 0 under the active-set preset), but acceptance reads the true constraint violation of x
  (`set_infeasibility_measure` is not overridden). An evaluation error shrinks the trust radius.
- **Penalty SQP with steering.** Byrd, Lopez-Calva & Nocedal (Math. Program. 133, 2012): the
  slacks live in the QP only, the merit is `f + pi v(x)`, pi steered so the step attains a fraction
  epsilon_1 of the best linearized infeasibility reduction (their (2.12)-(2.13)). Byrd, Curtis &
  Nocedal (SIOPT 20, 2010) and Burke, Curtis & Wang (SIOPT 24, 2014, SQuID): a pure feasibility
  QP beside the penalty QP, the combination required to attain beta of the feasibility QP's
  linearized reduction (BCW (3.10)), and the penalty driven to O(R_inf^2) near an infeasible
  stationary point (3.13) for quadratic local convergence to it (Thm 4.25).
- **Knitro** documents a feasibility mode (`bar_feasible`, `bar_switchrule`) and states that
  feasibility error is always measured in the original, unscaled values; nothing on scaling it.
- **Levenberg-Marquardt** for c(x) = 0 (Yamashita & Fukushima 2001; Fan & Yuan 2005): mu_k =
  ||c||^2 or ||c||^delta for the objective 1/2 ||c||^2, whose gradient is O(||c||); globalized LM
  adapts a multiplier of that mu by the actual/predicted ratio (Fan 2006), i.e. a trust region.

**Answers to the brief's questions.** *Scaling of the infeasibility measure*: every solver above
measures it in the model's own row units (IPOPT after its NLP scaling, Knitro explicitly
unscaled); none rescales rows inside restoration. *The elastic weight*: SNOPT scales it by
1 + ||g|| and raises it tenfold; steering methods (BLCN, BCN, BCW) raise it until the step attains
a fraction of the best linearized infeasibility reduction. hven's ladder already climbs to 1e8 and
its step attains the best linearized reduction inside the radius (2.1), so steering would not
change these cells. *Fast convergence to feasibility*: Newton steps without a radius (IPOPT), or a
trust-region method whose merit is the true violation so the radius can grow (filterSQP, Uno,
SL1QP). *Evaluation failures*: reject and shrink (IPOPT, Uno), as hven's rollback already does.

## 4. Design, what shipped, and what awaits a ruling

**Shipped, default on: the elastic step's funnel restoration** (`elastic_funnel_restoration`).
An elastic-tier step refused by Eq. (12) requests restoration at once, the refused trial as the
offer, when ALL of the following hold (`elastic_step_requests_restoration`, funnel.h):

1. the iterate is infeasible, `h_old > feasibility_tol` (restoration has something to restore);
2. the elastic ladder is exhausted, `ElasticLadderReport::weight_exhausted`: the final rung solved
   kOptimal, ran at `kElasticRhoMax`, and the last tenfold increase left the violation bound FLAT:
   `|gain| <= kElasticWeightGainRel * max(1, bound)` (0.1%), `gain = bound(rung below) - bound(final
   rung)`, or no rung lay below it (a first rung placed at the cap). The test is symmetric (4.1,
   third finding). False whenever the penalty could still be raised, on a real gain, on a real
   worsening, on a non-finite bound, on a last-optimal-rung hand-back and on the stall early-exit
   (two equal rungs below the cap do not say a higher weight cannot help);
3. the step's own linearized violation exceeds `kFunnelBeta * width` (strictly);
4. the restoration entry rule would admit the request right now (`restoration_entry_admissible`,
   the one predicate `enter_restoration` also uses), so the trigger can never produce a refusal the
   shrink route would not.

Main driver only (a phase never services a nested request); not on a reduced equality basis (the
step's linearized violation is then measured on fewer rows than the funnel's h, and is not
computed).

**What the argument needs, and what the guard gives.** The argument "no smaller radius can pass
Eq. (12)" holds only if the elastic step attains the least linearized violation available inside
the radius: that minimum cannot fall as the radius shrinks. A finite-penalty elastic step trades
objective against violation and need not attain it (the first version of this lever assumed it
did, and also fired at feasible iterates). No value in the tier gives that minimum directly (there
is no separate feasibility solve; adding one costs a QP per refusal), so condition 2 reads the
ladder's own rungs: raising the penalty tenfold at the cap bought essentially no violation. This
guarantees the weight is at the largest value the tier ever tries and no longer moving the step;
it does not prove optimality of the violation: an l1 penalty is exact only past a threshold (the
multiplier norm) that the ladder does not compute, so an objective gradient above `kElasticRhoMax`
could keep the step off the minimizer at the cap (the cap-crossing case in the tests shows the
check does notice a penalty that is still gaining, but not one that is stuck from the start).
Where the ladder could still be raised (a rung below the cap that was not stalled), the trigger
does not fire and the radius shrinks as before.

### 4.1 The guard, its review rounds and what closed each

1. *First review* (BLOCKER): the first version requested restoration whenever the funnel refused
   an elastic step for its decrease, assuming the elastic step minimizes the linearized
   violation; it could fire at a feasible iterate or while the penalty could still rise. Closed by
   conditions 1-3 (`h_old > feasibility_tol`, `weight_exhausted`, the strict `h_lin` bound),
   afe94a342. The same review's SHOULD-FIX (the slack-reset acceptance compared wrapper
   objectives, not the parent violation) was closed by `slack_reset_admits`.
2. *Scoped re-review of that fix*: the trigger could request restoration at a state the entry rule
   would then refuse (a refusal the old shrink route would never have produced), and the stall
   early-exit was counted as exhaustion although two equal rungs below the cap say nothing about a
   higher weight. Closed by condition 4 (`restoration_entry_admissible`, shared with
   `enter_restoration`) and by removing the stall branch from `weight_exhausted`, b6ee051b8.
   Those commits also required a gain in [0, rel * max(1, bound)] at the cap.
3. *Measured, third finding (this round)*: with the gain required to be >= 0 the six HS99EXP default
   class cells went optimal in 110 majors -> stalled in 12-14, and the elastic human-trace golden
   became Debug/Release sensitive. The cause was measured, not inferred: at major 8 (the step fix7
   requested restoration at) the last two rung bounds are 1066558.5989279444 -> 1066558.598927987
   in Release (gain -4.3e-8) and 1066558.5989276357 -> 1066558.5989276781 in Debug (gain -4.2e-8),
   i.e. |gain|/bound = 4e-14, rounding. Over the 14 majors of the cell the cap gain takes both signs
   and exact zero, never above ~1e-12 relative, and which majors read as exhausted differs between the
   two builds (Release: gains 0, -1.3e-6 (a 1e-12 relative), +4.9e-9, -4.7e-8, ...; Debug: -2.3e-10,
   -7e-10, +5.1e-9, +6.5e-9, ...). A hard zero threshold on a quantity at rounding level therefore
   decides on the build, not on the ladder. Closed by making the test symmetric: flat within
   tolerance IS exhaustion. A real worsening (`gain < -tol`) is still not exhausted.

**Review claim: restoration requested this way ends in a later kNumericalError where the old path
would not** -- see 5.6.

**Implemented, default OFF, for a ruling: the slack reset** (`restoration_slack_reset`,
`RestorationModel::reset_slacks`). A phase trial refused by the phase funnel's ceiling is judged
once more with its slacks set to their closed form for its x (IPOPT's restoration-within-
restoration is the analogue) and taken if the parent violation falls. It attacks mechanism 2.2
directly, and on the class cells it moves violations by orders of magnitude (5.2), but on TRAIN
it is not yet neutral (5.3), so it ships off.

**Measured and dropped: mu = min(h, 1/h)** in the regularized curvature (2.3). It turned NET1
(`caller_step_limit` 1, x1) into a solve in 14 majors, and lost NET3 three times (default,
sqp-ipm, sqp-ssn: optimal in 13 -> a stall-window exit at major 1; the regularized phase at
mu ~ 6e-6 is an SLP that the stall window cuts) and CRESC100 (default, optimal -> numerical_error
at major 1). The far-field rule needs the adaptive multiplier of globalized LM (Fan 2006), i.e.
state across phase majors; that is the design below, not a constant.

Not changed: the elastic ladder (its weight is at its maximum on these cells, 2.1: a steering rule
would not change them), the non-finite rollback (S365, 2.4), the stall window (it measures
progress; it cuts LAKES because the phase crawls, 2.2).

**The design left for a ruling (larger than local).** What the class cells need is a
restoration phase whose step is Newton-like far from feasibility and whose acceptance reads the
true violation: (i) the slack reset made unconditional in the phase, with (ii) a second-order
correction or a nonmonotone/watchdog acceptance for the l1 merit's Maratos effect near
feasibility (the always-reset variant crawled at R ~ 1e-3 on BRITGAS, HS101 and DEMBO7 at
h ~ 1e-3: ratio < 0.75 at every accepted step, so the radius never grew -- the classic SL1QP
Maratos behaviour, which the slack formulation's funnel had been hiding), (iii) a convex
regularized model with an adaptive LM multiplier mu_k = lambda_k h_k updated by the
actual/predicted ratio, and (iv) a third curvature-switch trigger on a solved phase step with a
negative predicted decrease (a nonconvex phase QP's local answer: HS99EXP, every trial at twice the
accepted radius). Each of (i)-(iv) was prototyped here; their interaction on TRAIN (5.3) is what
needs the next round.

## 5. Evidence

Co-run per CLAUDE.md section 7: one process pinned per physical core of one box lane,
`MKL_NUM_THREADS=1`, 600 s per cell, the lane's 300-iteration budget; counters and statuses only.
Base: origin/m8 5aded0a55 (the row-accuracy `train-off` leg's binary, hven 7e4ad8717, whose
`src/`, `include/` and `cmake/` are identical to 5aded0a55's, verified by `git diff --stat`).
Branch library: resto-slow head (merge of 5aded0a55). Data: `$HVB_DATA/tmp/resto-slow/`.

### 5.1 The class cells (79), base -> shipped

Solved 0 -> 6, no cell lost: HS99EXP TRAIN `default` m0 and x1..x5, stalled -> optimal in
106-110 majors at f = -1.26000625e12 (IPOPT's optimum), feasibility 1e-9. The other 73 keep their
status; S365 x1/x2/x4 (sqp-qn) end numerical_error at 59 instead of 80 majors (same h).

### 5.2 The slack reset (off by default), class cells

With the reset on top (reset + funnel restoration, 'fix5'): the same 6 solves, and LAKES phases
reach h = 5.8e3..8.9e3 instead of 9.9e3 (six of them then end numerical_error instead of stalled,
same major count); the always-reset prototype brought HS99EXP sqp-qn phases from 1.4e6 to 1e-10 in
74 phase majors (the main loop then stopped on a walk QP failure, outside this scope) and NET3
NLP-46 x1 from 3.4 to 2.8e-3.

### 5.3 TRAIN 547 vs base

Shipped (funnel restoration only): 528 cells bit-identical, 19 status/iteration movers, solved
484 -> 487, **no solved cell lost**, no other column changed. Movers: HS99EXP default, sqp-ipm,
sqp-ssn stalled -> optimal (50 -> 106-110); iteration cuts on solves with the same objective --
HS74 and HS75 (all four configs, ~50 -> ~28), BT7 default 97 -> 72, NET1 sqp-qn 48 -> 21, HS101
sqp-qn 270 -> 251; BURKEHAN (all four) certified infeasible in 28-31 majors instead of 43-60; one
rise, HS91 sqp-qn 141 -> 209 (optimal, same objective). Every mover re-run alone reproduces the
co-run row (see the data dir, `alone6/`).

Slack reset on (fix5, mover cells of the earlier always-reset run): won CRESC100 sqp-ipm and
sqp-ssn (max_iter -> optimal) beside the HS99EXP three, lost NET3 default, sqp-ipm, sqp-ssn
(optimal in 13 -> max_iter at major 4: the second restoration entry, at h = 1.7e-4, ran the whole
budget). The always-reset variant lost BRITGAS x3, DEMBO7 x2, HS101 x3, SAWPATH, MSS1 and CRESC4
sqp-ipm (the Maratos crawl of section 4).

### 5.4 Tests

`tests/sqp/test_restoration_speed.cpp`: the closed form and refusals of `reset_slacks`; a far
linear row beside a curved one (HS99EXP's structure in two variables), solved by the shipped
defaults in 6 majors against 27 with the funnel restoration off. Failing first: the file does not
compile against 5aded0a55 (no lever, no `reset_slacks`). Added with the guard (section 5.5):
- `ElasticFunnelRestorationTrigger`: the boundary is strict at `kFunnelBeta * width` (one ulp above
  fires, at and below does not), no fire at `h_old <= feasibility_tol`, no fire while the ladder
  is not exhausted, and each other conjunct (lever, main driver only, elastic step, refused for the
  decrease, a computed `h_lin` -- nullopt is a reduced basis) is necessary;
- `ElasticLadderWeightEvidence`: a climb to the cap with nothing gained reads exhausted; the stall
  early-exit reads exhausted below the cap; a ladder that closes does not; a last increase that
  still buys violation (g = 5e7: p = -1 at rho 1e7, p = 1 at the cap) does not;
- `ElasticFunnelRestorationIntegration`: a row duplicated so the equality basis drops one never
  fires the trigger (lever on == lever off, counters equal); a feasible start never restores;
- `RestorationSlackReset.RefusesATrialWhoseWrapperObjectiveFallsButParentViolationRises`: a pair of
  augmented points with `f_new < f_old` and the parent violation larger at the trial; the
  acceptance (`slack_reset_admits`) refuses it, takes the opposite pair, refuses a tie and NaN;
- `RestorationSlackReset.ShortensThePhaseOnACurvedRow`: min (x-1000)^2 s.t. 20 (x^2 - 100) = 0, every
  phase trial a ceiling refusal; reset on 19 phase iterations, off 37, same majors -- deleting the
  reset block makes them equal and the test fail.
The nested-driver exclusion is the `may_restore` argument of the same predicate (the call site
passes `allow_restoration_`), pinned at the predicate; no integration test drives a nested request.

**Declared pin moves.** Nine fixtures (seven in `test_sqp_restoration.cpp`, two in
`test_trace_messages.cpp`) carry `elastic_funnel_restoration = false` because their subject is the
elastic-exhaustion route. With the corrected guard each was re-run with the lever ON (pins
removed): all still fail -- the model there is infeasible, the ladder always ends at the cap, the
step's own violation exceeds the width, so the guard is satisfied and restoration is requested
before the exhaustion route is reached. They genuinely exercise the old route; the pins stay. The
SQP human-trace goldens regenerated at the lever's first version still match (the guard fires on
those fixtures); the options dump and reference gain the two levers.

### 5.5 The guarded trigger (fix7 = afe94a342), same protocol

Release and Debug full ctest, 4610/4610 each (the previous head had no clean full Debug run).
`elastic_funnel_restoration = false`: the 19 TRAIN movers of 5.3 are identical to the m8 base in
every column but timing, label and pin (19 of 19). The guard removed none of the gain:

- the 79 class cells: **bit-identical status, iteration count and violations to the unguarded
  binary** (the six HS99EXP solves, S365 at 59 majors, LAKES/NET1/NET3 unchanged); vs base 0 -> 6
  solved, none lost;
- TRAIN 547: **547 of 547 bit-identical to the unguarded binary**; vs base the same 19 movers,
  solved 484 -> 487, none lost, 31 numerical_error cells before and after (the same 31). HS99EXP
  (default, sqp-ipm, sqp-ssn), HS74, HS75, BT7, NET1, HS101, BURKEHAN keep their gains; HS91 sqp-qn
  keeps its one rise (141 -> 209 majors, optimal, same objective).
- Five starts (x1..x5, 137 problems, default and sqp-qn; base = the row-accuracy options-off legs,
  hven 7e4ad8717, source-identical to 5aded0a55): solved per start default +1 each (HS99EXP stalled
  -> optimal, 5 of 5), sqp-qn +0 each; no loss. 57 status/iteration movers: the 19 TRAIN movers
  at every start where the cell moves, plus S365MOD (infeasible, iterations 64 -> 51 default,
  51 -> 37 sqp-qn), S365 sqp-qn 80 -> 59 (numerical_error both). HS91 sqp-qn rises 141..143 ->
  209..212 at all five starts: the one regression in cost, optimal and same objective. Four
  cells hit the 600 s deadline in base and in this leg alike (sqp-qn YORKNET x1, ACOPR118 x2/x4/x5).

Re-run alone under `box-lane --exclusive` (base and fix7): HS91 sqp-qn m0 141 -> 209 majors and
x1 143 -> 211 reproduce (factorizations 757 -> 873: a real, if modest, cost rise); the two other-
column ensemble changes, HS101 sqp-qn x3 and x4, are max_iter at 291 iterations on both binaries
with different factorization counts (11825 -> 10723, 11826 -> 10724): not solved either way, so
no status or solved-count effect. No cell lost a solve, so there was no loss to re-run.

The unguarded and guarded binaries agree everywhere because on every cell where the lever acted
the ladder was at its cap and the last increase gained nothing (2.1 measured that on HS99EXP and
NET1); the guard is a safeguard against a premise that did not fail on this corpus, not a
restriction of the gain.

### 5.7 The symmetric gain test (fix9 = af14a2cf7, on the merge of m8 4f1cf3269)

Same protocol as 5.5. Base: a lane binary built from origin/m8 4f1cf3269 (a detached worktree);
branch: resto-slow af14a2cf7 (code) = b6ee051b8 + the m8 merges + the symmetric test. Data:
`$HVB_DATA/tmp/resto-slow/` (README, "Guard round 3").

- *Measured cause (4.1, third finding).* Ladder bounds traced on HS99EXP default m0 in a Release
  and a Debug build of the same tree: the cap gain is a rounding-level number of either sign.
- Release and Debug full ctest, 4634/4634 each, on the commit; the human-trace goldens
  (`TheRestorationFixture`, `TheElasticFixture`) pass in both builds against the checked-in files,
  unregenerated.
- The 79 class cells: solved 0 -> 6 vs base, none lost; the six HS99EXP default cells are optimal
  in 110 majors again; all 79 cells are identical to fix7 in every column but timing and pin.
- `elastic_funnel_restoration = false`: the 19 TRAIN movers equal the base in every column but
  timing, label and pin (19 of 19, against the m8 4f1cf3269 sweep and against the earlier row-accuracy
  base).
- TRAIN 547 (four labels): solved 484 -> 487, none lost; 528 cells bit-identical to base, 19
  status/iteration movers (the same 19 as 5.3: HS99EXP default/sqp-ipm/sqp-ssn stalled -> optimal,
  the HS74/HS75/BT7/NET1/HS101 iteration cuts, BURKEHAN in 28-31 majors, HS91 sqp-qn 141 -> 209);
  no other column changes; 31 numerical_error cells before and after. Against fix7: 0
  status/iteration movers; 42 cells differ in the symbolic-analysis counters only, which is the
  m8 merge (the retained-analysis list), not this branch.
- Five starts (default and sqp-qn, 1365 cells; base = the row-accuracy options-off legs): solved per
  start default +1 each (HS99EXP), sqp-qn +0; no loss; the only status changes are the five
  HS99EXP solves. Against fix7's leg: 0 status/iteration movers. Four cells hit the 600 s deadline
  as in base and fix7 (sqp-qn ACOPR118 x2/x4/x5, YORKNET x1).
- Re-runs alone: none needed -- no solved cell was lost and none moved into numerical_error.

### 5.6 Does a restoration requested this way end in a later numerical_error?

The review's concern: the entry rule (`max_restoration_entries`, and a later request is refused
unless the main loop has accepted a step since the previous resume) makes a refused request exit
kNumericalError, so an earlier request might use an entry the old path would not have needed.
The old path requested restoration too, at the radius floor, under the same rule and from the same
iterate state -- no step is accepted while the radius shrinks to the floor when the premise
(guard, section 4) holds, so a second request after a resume is refused in both routes. A
difference could arise only where the old path would have found an acceptable step at some smaller
radius, which is exactly what the guard's premise excludes. Measured: the numerical_error set on
TRAIN 547 is the same 31 cells before and after; none of the 57 ensemble movers or 79 class cells
changes status to numerical_error (S365 sqp-qn is numerical_error in base and after, fewer
majors). A trace of a lever-induced kNumericalError: none found, and the argument above says it
cannot arise where the premise holds; where the premise is only evidenced (section 4's caveat) it
is not excluded.

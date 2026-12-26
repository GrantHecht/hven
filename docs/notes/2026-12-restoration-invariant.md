# The restoration invariant and the SQP guards (resto-mono, 2026-12)

Branch `resto-mono` from m8 cc6717b33. A diagnosis of the SQP engine's two restoration-related
failure classes of the 2026-12 failure triage, the prior art on how restoration is safeguarded,
the invariant hven should enforce, and four small changes. Counters and statuses only; nothing
here quotes a timing. Data: `$HVB_DATA/tmp/resto-mono/` (README there).

## 1. The two classes on m8 today

The triage (`$HVB_DATA/tmp/failure-triage/`, QB rows of round 2026-12-qpd-l0, older than m8's
false-certificate, column-scaling and SSN-start fixes) names two classes. Their 425 cells -- every
member (x0 and x1..x5) of TRAIN-238 and of the two caller-step-limit corpora CAP-238-1 and
CAP-238-01, plus the NLP-46 members, configs `default` and `sqp-qn` -- were re-run at cc6717b33
with each cell's exact options label, co-run (one process per physical core of one box lane,
`MKL_NUM_THREADS=1`, 600 s per cell):

| class (triage) | cells | solved on m8 | still failing |
|---|---|---|---|
| A: restoration cannot reduce h / ends worse (RESTO-FAILED 72, RESTO-BUDGET 65, RESTO-WORK-LIMIT 50, RESTO-NO-CLAIM 27, STUCK-AT-START 45, INF-OTHER 50) | 309 | 121 | 188 |
| B: QP failure routed to restoration (QPFAIL-RESTO-LOOP 96, MAXITER-QPFAIL 20) | 116 | 6 | 110 |

All of STUCK-AT-START (45) and most RESTO-FAILED (39 of 72) are solved on m8 already.

## 2. What the restoration phase does

`enter_restoration` (src/sqp/sqp_solver.cpp) builds `RestorationModel` and runs a nested SQP on it.

- **Objective.** `sum sigma_E (s+ + s-) + sum sigma_I s_I` with `c_E + sigma_E (s+ - s-) = 0`,
  `c_I - sigma_I s_I <= 0`: exactly the l1 violation of the rows it carries, in the raw model's
  row units (the sub-solve is unscaled; its variables are the column-scaled engine variables).
  No proximity term at the shipped `restoration_proximity = 0`.
- **Rows.** When the equality basis is reduced (E1), the phase carries only the RETAINED rows
  (E1-R).
- **Its own acceptance.** The sub-solve's funnel judges (f = the slack sum, h = the wrapper rows'
  violation) under a trust region. At phase-feasible points f is the parent's l1 violation, so the
  phase is monotone in l1 there; a phase-infeasible iterate can be accepted (LAKES: an f-step to a
  point with phase violation 47.9).
- **What it hands back.** Its best phase-feasible point by parent l1 h, or its last point when no
  phase-feasible iterate improved on the start (RF-1 B2).
- **Exit.** Resume when the restored point passes the convergence test's feasibility (inf-norm,
  rows and box), or when `h_r <= 0.1 h_in` in l1 (the reduction resume); else a certified
  kInfeasible (second-order checked), a no-claim kNumericalError, or the phase's failure -- and
  until this branch, the restored point `x_r` was reported whatever its violation.

So the phase can end with the violation larger than at entry by three routes, all measured:

1. **Norm mismatch.** l1 falls, the convergence test's inf-norm rises: 30 failing exits.
2. **Dropped rows (E1-R).** The retained rows are restored exactly and the dropped rows -- dependent
   on them only to first order at the split point -- get worse: LEWISPOL (9 rows, 6 variables),
   full l1 27 -> 35 at a converged phase (24 cells, every one a no-claim exit at the worse point).
3. **Last-point hand-back.** No phase-feasible improvement, so the last point, worse in both norms
   (2 MSS1 cells).

## 3. Mechanisms of the 298 failing cells

Classified from a diagnostic build of cc6717b33 (an env-gated stderr print at the restoration
exit, the restoration routing sites and the failed-QP step gate; byte-for-byte the same solves: the
TRAIN 547-cell sweep under it matches the cc6717b33 sweep on every status, iteration and counter,
the harness's own eval tallies aside, which count the print's extra evaluations).

**Class A (188).**

| mechanism | cells | problems |
|---|---|---|
| local-infeasibility certificate (second-order checked) | 44 | S365MOD 30, LEWISPOL 12, CRESC100 1, CRESC50 1 |
| retained-rows phase leaves the full violation worse (E1-R) | 24 | LEWISPOL 24 |
| phase progress too slow for the budget | 37 | HS99EXP 22, NET1 13, LAKES 1, NET3 1 |
| phase stall window | 26 | LAKES 20, HS99EXP 6 |
| phase QP failures (the walk) | 28 | LAKES 15, CRESC100 9, MSS1 2, YORKNET 2 |
| phase walks to a non-finite point | 16 | S365 16 |
| QP-failure loop / entry cap in the main loop | 13 | CRESC100 4, MSS1 4, SPANHYD 3, NET3 2 |

- **Phase QP failures are QP-solver failures.** The oracle harness's corpus A (m8 0df64eaf3) judges
  the restoration sub-driver's failed QPs on these problems as convex with an established optimum
  that the walk did not reach (`honest_failure`): LAKES `qp_p2367832_s1_00084/00087/00089/00092/
  00094/00096/00098`, CRESC100 `qp_p2367673_s1_00003/00013/00020/00057/00064` (default) and
  `qp_p2368669_s1_00018/00024` (sqp-qn), CRESC50 `qp_p2367701_s1_00003/00040`, `qp_p2368675_s1_00018`,
  MSS1 `qp_p2367858_s1_00039..00042`, YORKNET `qp_p2368621_s1_00066..00079` (sqp-qn) and
  `qp_p2367576_s1_00045`, HS99EXP `qp_p2368807_s1_00013`. Restoration logic is not the cause; they
  belong to the walk work (branch `walk-degen`).
- **Slow phase.** HS99EXP (h ~ 1e6): the phase's QP step reduces the l1 objective by about the
  radius each major; the radius doubles to 102 where the trial is rejected (the rows' curvature),
  halves to 51 where it is accepted, and alternates, so the phase gains ~50 per two majors. The
  main loop before it sat in elastic mode for ~50 majors, its steps decreasing f and not the
  linearized violation (an elastic weight too small for this scale). NET1: l1 1.3e4 -> 1.2e2 within
  the 300-major budget. Neither is a defect of the exit logic.
- **LAKES** is labelled "Probably infeasible" in its SIF file; its failures are phase QP failures
  and stalls on a problem that may have no feasible point. **LEWISPOL** is feasible: the all-rows
  phase (section 5) reaches inf-norm violation 1.3e-8 from six starts, and from 18 others a
  second-order-verified local minimizer of the violation at h = 4.69e-5 -- a genuine local
  infeasibility, which is what the sqp-qn cells already certify.

**Class B (110).** 80 are the restoration loop: 23 enter restoration only at FEASIBLE points
(QP solver failure, nothing to restore), 52 also accept failed-QP steps that violate the QP's
linearized rows (SPANHYD 33: from h ~ 1e-12 a failed walk's iterate is accepted as an f-step to
h = 0.08 .. 2.6, then the next failed QP goes elastic, then restoration restores it), 5 the second
alone. The other 30 end on QP failures directly (MSS1, STEENBRB, MESH, YORKNET), on the radius
floor (MESH 6), or on the budget (MESH 12). On the TRAIN sweep (547 cells, m0) a restoration
request at a feasible point occurs in 14 failing cells and in **no** solved cell.

## 4. Prior art

Read for this note (papers, documentation; IPOPT 3.14 source (EPL) and Uno's (MIT) read, nothing
copied; SNOPT's documentation and paper only).

- **IPOPT** (Waechter & Biegler 2006, Sec. 3.3; `IpRestoConvCheck.cpp`, `IpRestoFilterConvCheck.cpp`,
  `IpRestoMinC_1Nrm.cpp`, `IpBacktrackingLineSearch.cpp`). Restoration minimizes
  `rho sum(p+n) + zeta/2 ||D_R (x - x_R)||^2`; its own line search may raise the original violation.
  The safeguard is the EXIT: at least one step, `theta(x) <= max(kappa_resto theta(x_R),
  min(tol, constr_viol_tol))` in the max-norm (`required_infeasibility_reduction` = 0.9), acceptable
  to the main filter augmented with the entry point, and a sufficient decrease against the entry
  point. The filter's theta is the 1-norm by default; kappa and convergence are max-norm. A converged
  restoration that fails the exit test is LOCALLY_INFEASIBLE, or RESTORATION_FAILED when it converged
  to a nearly feasible point (tolerance tightened once first). Restoration is REFUSED at an
  almost-feasible point ("Cannot call restoration phase at point that is almost feasible"): IPOPT
  returns an acceptable point if it has one, else STEP_COMPUTATION_FAILED.
- **filter-SQP** (Fletcher, Gould, Leyffer, Toint, Waechter, SIAM J. Optim. 13 (2002), Sec. 2.3,
  Step 2): restoration is entered only when the trust-region QP is incompatible, and must return a
  point acceptable to the filter (augmented with x_k) at which the QP is compatible -- or stop
  (local infeasibility). It is never entered on a solver failure at a feasible point: at theta = 0
  the QP is compatible.
- **SNOPT** (Gill, Murray, Saunders, SIAM Review 47 (2005); SNOPT 7 user's guide): no restoration;
  elastic mode on an infeasible (or unbounded-at-infeasible) QP, weight raised tenfold until the
  elastic problem's solution has zero violation or the weight is maximal (locally infeasible). A
  numerical failure at a feasible point is a terminal exit ("current point cannot be improved"), not
  elastic mode. A QP stopped by its minor limit is used as a direction only after it is QP-feasible
  (the reduced QP is finished first).
- **Uno** (Vanaret & Leyffer, arXiv 2406.13454; `FeasibilityRestoration`, `TrustRegionStrategy`):
  switch back to optimality only when the infeasibility is sufficiently reduced against the entry
  (`theta <= beta theta_entry` with funnel/filter acceptability) and, by default, the linearized
  constraints are met. Only an INFEASIBLE subproblem enters restoration; an ERROR shrinks the trust
  region, below its minimum the solve stops. No step of a failed subproblem is used.
- **Knitro** (documentation): distinct exits for "converged to an infeasible point" and "feasible
  but cannot be improved"; no documented restoration. **WORHP**: not reached.

What they guarantee across a restoration: a sufficient decrease of the violation against the entry
point (kappa ~ 0.9, max-norm in IPOPT) plus acceptability to the main filter/funnel; never a worse
point. At an infeasible stationary point of the violation: declare local infeasibility. At a QP
failure at a feasible point: never restoration -- shrink, then a terminal "cannot be improved" exit.
A failed QP's step is used only if it is QP-feasible (SNOPT) or not at all (Uno, filterSQP).

## 5. The invariant and the guards

**The invariant.** A restoration exit never reports a point whose violation, in the convergence
test's own measure (`kkt.feasibility`: inf-norm, rows and box, engine units), is larger than at
entry. hven's resume gates already require feasibility in that measure, or an l1 reduction to 0.1
of the entry (stronger than IPOPT's 0.9, in l1); measured, no resume on the TRAIN sweep or the
class cells violated the invariant except restorations ENTERED at already-feasible points (G2
removes those). The failure exits did: 56 of the class cells. The prior is right in its norm and in
its object; what it needs is the IPOPT reading -- the invariant is enforced at the EXIT, not inside
the phase, whose l1 globalization may legitimately wander.

- **I1, the no-worse exit.** A restoration that neither resumes nor certifies reports the entry
  point (its multipliers and measurement) when the restored point is worse in `kkt.feasibility`;
  the verdict and the excursion record are unchanged. A kInfeasible verdict keeps the restored
  point (the certificate is taken there).
- **R1, every row when the retained rows are not the problem.** When the phase ran on a reduced
  equality basis and its point is no better than the entry in `kkt.feasibility` (all rows), the
  phase is run once more over every row from the requesting iterate (same entry, remaining budget).
  Later the same for a phase that leaves a row it did not carry violated, from its own point where
  that is better than the entry.
  Kept as a separate commit: on LEWISPOL it turns 24 numerical_error exits at a worse point into
  mostly second-order-verified local-infeasibility certificates (and the TR-floor exit at a feasible
  point from six starts) -- honest, but a status change the settler may want to rule on.
- **G2, no restoration for a solver failure at a feasible point.** A walk QP that ends
  kNumericalError/kIterationLimit at a point within `feas_tol` (convergence measure) never requests
  restoration: not from the spent retry ladder at the radius floor, not from an exhausted elastic
  ladder (a verified-infeasible QP still may). The solve ends with the subproblem failure
  (kNumericalError + kSubproblemFailure, or kStalled + kSubproblemIterationLimit). **Precedence:**
  at the radius floor the pre-existing trust-region-floor exit is checked first (feasible point,
  predicted decrease at noise level: kStalled + kTrustRegionFloor); G2 only sees the failures that
  exit leaves, so a floor-exit-eligible failure ends as the floor exit, not as the subproblem
  failure. This reverses
  RF-1 design 3.4's "a failure that promises a decrease requests restoration as before"; five seam
  fixtures pinned that restoration-as-radius-reset and are declared pin moves. **Its one measured
  cost** is a unit fixture: HS15's parametric warm sweep (`HsSweepCorpus.Hs15WarmKdOffWith
  TheFailedSubproblemStep`), whose failed-subproblem-step arm RF-1 rescued THROUGH that restoration
  -- the radius it reset let the failed walks' steps carry the iterate off a singular branch. It
  now stops with the held-off arm (declared). No TRAIN cell and no class cell relies on it (6).

**G1 -- a failed QP's step only if it is QP-feasible -- is NOT implemented; design and data for a
ruling.** Prior art is unanimous (SNOPT uses a truncated QP iterate only once QP-feasible; Uno and
filterSQP use no failed-QP step), and the class cells show the damage the current rule does: of
the accepted failure steps in the 298 failing cells, 477 stood off their linearized rows
(SPANHYD 366: from h ~ 1e-12 to h = 0.08 .. 2.6, each followed by an elastic exhaustion and a
restoration). Gating them (absolute, `max |A p - b| <= feas_tol`) on top of G2 turned 4 more MESH
cells into solves on the failing set and SPANHYD's restoration loops into direct subproblem-failure
exits. But on TRAIN (default, sqp-qn) it lost **DALLASM (sqp-qn), optimal -> numerical_error**: its
major-2 failure step stood 8.7e-6 off its rows (absolute; still off under the walk's relative row
scale) and was the move that let the solve finish; it also moved the dense-arm radius fixture by one
major. It won ACOPR57 (sqp-qn, max_iter -> optimal). A row gate that keeps DALLASM and stops SPANHYD
needs a threshold this data does not determine (DALLASM's trial raised h to 2e-4 from 6e-13;
SPANHYD's to 0.08 and beyond), so it is left for a ruling rather than tuned here. Options: (a) the
relative row gate with a looser tolerance (e.g. the walk's own `qp.feasibility_tol` scaled by the
step), measured on TRAIN; (b) keep offering off-row steps but refuse an f-step that raises h above a
small multiple of max(h, feas_tol) when the step is a failed QP's; (c) finish the failed walk's
phase-1 before offering (SNOPT's rule), which is QP-solver work.

`qp_failure_is_retryable` (box only) is unchanged: it decides retry eligibility.

**Not changed, with the design for a ruling.** The slow phase (HS99EXP, NET1) and the phase's
radius oscillation are a restoration-convergence question (a radius rule that does not re-grow
past a just-rejected radius, or a Gauss-Newton phase step) and the main loop's elastic weight on
badly scaled problems is a steering question (Byrd-Curtis-Nocedal steering); both are designs, not
local fixes. Phase QP failures belong to the walk.

## 6. Evidence

Branch head library = 91ab86e62 (the later commits are tests and docs). Co-run protocol as in
section 1. Data: `$HVB_DATA/tmp/resto-mono/` (README.txt; `classes-fix2/`, `sweep-fix2/`,
`movers-fix2.txt`, `diff-fix2.txt`).

**The two classes, before (cc6717b33) -> after (425 cells):** solved 127 -> 133, no cell lost.
A 121 -> 122, B 6 -> 11. Wins: MSS1 x5, MSS2 x1 (kAcceptable at the point the loop stood on).
Restoration entries in class B 626 -> 445; cells ending on the entry cap (`kRestorationRefused`)
64 -> 5. Of the failing cells that entered restoration, 41 now report the entry point (I1) where
they reported a worse one. LEWISPOL's 24 retained-rows exits are now second-order-verified local
infeasibility certificates (18) or a stall at a feasible point (6).

**TRAIN 547 vs the cc6717b33 sweep (`stat-guard/final/sweep-base`, same binary build recipe, same
lane source, same protocol):** 530 cells identical (timing aside), 17 differ, 13 status/iteration
movers, **no solved cell lost**:

| cell | before -> after | why |
|---|---|---|
| sqp-qn MSS1 | numerical_error (entry cap) -> acceptable | G2: the loop of restorations at feasible points is gone |
| default, sqp-ipm, sqp-ssn LEWISPOL | numerical_error (no claim, h 4.0) -> infeasible, certified, second order passed (h 4.69e-5) | R1 |
| default, sqp-ipm, sqp-ssn SPANHYD | numerical_error 79 -> 39 majors (entry cap -> subproblem failure) | G2 |
| sqp-qn ALLINITC | numerical_error 39 -> 27 | G2 |
| sqp-qn NET3 | max_iter -> numerical_error (subproblem failure) | G2 |
| sqp-qn STEENBRC, STEENBRG | stalled (QP cap) -> numerical_error (subproblem failure) | G2 |
| sqp-ssn MESH | max_iter -> numerical_error (subproblem failure) | G2 |
| sqp-ipm TAX53322 | numerical_error 4 -> 3 majors | G2 |

The four other differing cells (default and sqp-ipm MSS1, sqp-qn MSS2 and SPANHYD) keep status and
iterations; their stop reason moves from the refused restoration to the subproblem failure (G2).

**Tests.** Failing first against cc6717b33 (the new seam file only): the G2 fixture (restoration
entered), the I1 fixture (x = 0.333, inf-norm 12.95 reported against the entry's 10) and the
declared R2A pin fail there (`ff.log`). Full ctest, `--timeout 3000`: Release 4524/4524 at
0952b538b; Debug 4524/4524 at 566da2356 (an earlier Debug run measured the HS15 corpus Debug
minors pin, 3341, which 566da2356 sets). CI: see the PR.

**G1 (not shipped), for the ruling.** With G1 (absolute row gate) on top: failing set +4 (MESH);
TRAIN default/sqp-qn: ACOPR57 (sqp-qn) max_iter -> optimal, **DALLASM (sqp-qn) optimal ->
numerical_error**; the relative gate behaved the same on DALLASM.

## 7. Review fixes (outside review of 9d71e8dbb; six findings, all accepted)

Fixed in one commit each, each with a fixture that failed on 9d71e8dbb; then `origin/m8`
(1b76fffac) merged. Data: `$HVB_DATA/tmp/resto-mono/review-fixes/`.

- **B1, I1 exempted every `kInfeasible` exit.** The kInfeasible status is assigned before
  certification, and certification can still be refused (the second-order check refutes the point
  past the escape budget; or `feasibility_subsolve_certifies` refuses at `restoration_proximity >
  0`). I1 now exempts only `kInfeasible && infeasibility_certified`; every other exit, uncertified
  kInfeasible included, is held to the rule with its verdict standing. Fixtures: a second-order-
  refuted exit and a certificate-gate refusal, each reporting a restored point at inf-norm 13.28
  against the entry's 10 before the fix.
- **B2, I1, R1 and G2 read only the engine unit.** The convergence test also requires, on a row-
  or column-scaled solve, the caller-unit measure (`caller_scale_row_measures`: rows over their
  factors, the box times the column factors). One struct, `detail::FeasibilityGates`
  (`sqp_solver_impl.h`), now spells "the convergence test's feasibility gates" and the convergence
  test itself, G2, I1 and R1 all read it; on an unscaled solve every comparison reduces to the
  engine inf-norm, byte for byte (the sweep below is the check). G2 calls a point feasible only
  when EVERY active gate is within tolerance. **"Worse" is worse in ANY active gate**, not in all:
  the invariant is that the reported point is never worse than the entry in the measure the
  convergence test would apply, and that test passes a point only when every gate passes. If the
  restored point were better in the engine unit and worse in the caller unit, "all" would keep it,
  and a point whose entry passed the engine gate and failed the caller gate could become one that
  fails the other way (the test then sees a different refusal at the reported point than at the
  entry). "Any" makes the reported point dominate the entry gate by gate, so whenever the entry
  passes a gate the reported point does too. Its cost is a rollback of a restoration that improved
  one unit system at the expense of the other; that is the conservative direction for a failed
  restoration. R1 retries unless every active gate strictly improved or is within tolerance. The
  trust-region-floor exit's own feasibility test (`trust_region_floor_exit_applies`, RF-1) read
  the engine unit only when this was written; it reads the struct since the follow-up (section 8). Fixtures: row-scaled G2 (one row of gradient 1e4, residual 5e-5:
  engine 5e-7 inside, caller 5e-5 outside) fails on the old head; the struct's gates and
  comparisons (incl. caller-only worse, NaN, unscaled-ignores-caller) are unit-tested. **Not
  built:** an end-to-end crossed-unit fixture for I1 and R1. Crossing the units on I1 needs a
  restored point whose engine inf-norm is no worse than the entry's and whose caller inf-norm is
  worse; with rows scaled by `min(1, G/||grad||)` the l1 phase (which runs in engine units) is
  driven toward the rows with the heaviest ENGINE weight, which are the ones the caller units
  also weight most, and I could not construct a small fixture that crosses; the shared struct's unit tests cover both sites' predicates.
- **S3, R1 was not one logical entry.** The retained-rows attempt emitted `restoration_entered`, an
  undeclared exit value (`retained_rows_not_reduced`) and recursed into a second `entered`; only
  the final excursion counted in `restoration_entries`, and the escape count restarted, allowing
  twice `max_restoration_escapes`. The all-rows attempt is now a continuation of the same entry:
  no second admission check, entry count or `entered` event, no exit event for the first attempt,
  the escape count carried across, and the m8 stasis-window reset taken once per entry. One
  `restoration_entered`, one final `restoration_exited`, `restoration_entries` equal to both. No new
  trace exit value. Fixture: rows (x - 5, 2x + 3), a dropped parallel row, the elastic tier
  exhausted by the seam: two `entered` events and the undeclared exit before the fix.
- **S4, exhausted-elastic G2 bypassed terminal QP-failure accounting.** The early return happened
  before the shared block that counts `qp_maxiter_exits` / `qp_numerical_exits` and emits
  `subproblem_failure`. The counting and the message are two lambdas shared by that block and the
  G2 exit, once each. Fixture (two seam knobs, `as_iteration_limit` and `exhaust_main_elastic`):
  both statuses, the trace-schema identity (lines == counted exits) holds. On the 425 class cells
  the only effect is that `qp_numerical_exits` is higher by the exits that were never counted (31
  cells).
- **S5, counter documentation.** `restoration_h_out` / `f_out` / `feas_out` are the phase
  candidate's telemetry, recorded before an I1 rollback; header and `docs/counters.md` say so. No
  value changed.
- **N6.** The pre-existing trust-region-floor exit is checked before G2 (stated in section 5).

**Evidence on the merged tree** (library = 214d3b8f7, Release, same lane protocol as section 6):
TRAIN 547 vs `stat-guard/final/sweep-merged` (m8 at 1b76fffac's code): 530 identical, 17 differ,
13 status/iteration movers, **the same 13 movers with the same iterations and objectives as the
branch's earlier list against cc6717b33**, no solved cell lost; all 17 differing cells re-run alone
reproduce the co-run row on every non-timing column. The 425 class cells: 133 solved, as before the
review fixes; no cell changes status or iterations against the earlier branch run; 31 differ in
`qp_numerical_exits` only (S4), one (YORKNET member x1) in the shared `kkt_stationarity` /
`kkt_complementarity` columns, which read NaN on m8's own code too (m8's change, not this
branch's). Full ctest, `--timeout 3000`: Release 4569/4569, Debug 4569/4569 (tests that skip on a missing
corpus, or are disabled, are not counted).

## 8. Follow-ups after the re-review (branch `resto-followup`)

The re-review of the landed work found no correctness blocker and four loose ends. One commit each.
Data: `$HVB_DATA/tmp/resto-followup/`.

- **The trust-region-floor exit reads every gate.** `trust_region_floor_exit_applies` took the
  engine-unit `kkt.feasibility` alone, so on a row- or column-scaled solve it ended the solve
  `kStalled`/`kTrustRegionFloor` when the engine gate passed and the caller-unit gate failed --
  ahead of G2 and restoration, at a point the convergence test would refuse. It now takes
  `FeasibilityGates::within` (a `bool feasible`), the same verdict G2 reads; the precedence stated
  in section 5 (the floor exit is checked first, then G2) stands, and now both use one meaning of
  "feasible". On an unscaled solve nothing changes (the sweep below). Fixture: B2's row-scaled model
  with every failed QP forced to a zero step (predicted decrease 0): on c78af6c22 the solve ended
  at the floor with `restoration_entries` 0; now restoration is requested. The unit test of the
  predicate gained the crossed rows.
- **The stasis window resets where the entry is created.** The `RefusalWindow` reset sat above the
  admission and budget checks, so a refused request reset it although no entry existed. It moved
  into the admitted, non-continuation block beside the entry count. No test can see it: every
  refusal ends the solve (only a RESUMED phase continues the main loop; the nested, entry-rule and
  budget refusals all return to a finish arm), so the window is never read after a refusal. The
  change states the invariant; it changes no behaviour.
- **An exception out of the restoration phase closes the entry.** After `restoration_entered`, an
  exception from the sub-solve (a callback's at a depth-1 event, a model's) bypassed every exit:
  an unmatched trace entry and the sub-solve's work lost from the counters. Now one owner per entry
  (the first frame of `enter_restoration`; the all-rows continuation is a deeper call of the same
  entry and arms none) closes it on unwinding with the declared exit value `interrupted` -- no new
  trace value -- with `a` absent, and `run_phase` folds the sub-solve's partial counters (the
  partial result its own unwinding kept) through the same fold a returned phase uses. The in-flight
  exception is never touched: the guards are destructors that swallow their own failures, so the
  original object propagates (the fixture asserts the thrown type, message and a field). **Counter
  rule, stated once:** `restoration_entries` counts MEASURED excursions. The exception exit has no
  restored point and records no excursion, exactly as the non-finite exit (`restoration_exited{s:
  non_finite}`, `a` absent) which was already paired in the trace and excluded from the count; both
  are documented in `docs/counters.md`, the counter's header and `docs/trace-schema-v1.md`:
  `restoration_entered` lines == `restoration_entries` + the `restoration_exited` lines with `a`
  absent. The fixture throws from an iteration callback at the third depth-1 event (the public,
  seam-free way into the phase; `SolveThrowInjector` is not needed to reach it). Failing first on
  c78af6c22: entered 1, exited 0, `restoration_iters` 0 in two of three scan points.
- **Crossed-unit I1 fixture: not built.** An end-to-end fixture needs a restored point whose engine
  inf-norm is no worse than the entry's and whose caller inf-norm is worse. With rows scaled by
  `min(1, G/||grad||)`, a falling row that drives the l1 phase must have the larger gradient (the
  phase follows the l1 slope), hence the smaller factor, while the crossing needs the RISING row to
  carry the smaller factor than the row that dominates the entry; with linear rows these two
  conditions contradict (algebra: the rising row `r2 a2' <= E0` forces `r1 > r2`, the l1 fall forces
  `g1 > g2`, i.e. `r1 < r2`), and nonlinear rows that evade it (large gradient at the start, small
  total rise) make the phase's first linearized step take the other direction. No existing seam knob
  injects a restored point. The predicates of both sites are unit-tested on crossed gates
  (`RestoMonoB2.FeasibilityGatesReadEveryActiveUnitSystem`).

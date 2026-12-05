# The walk on degenerate faces: the dependent-blocker dead end, diagnosed and judged at QP level (2026-12)

Branch `walk-degen` from m8 10a16aa4d with `qp-harness` (341c11784) merged. Judge: the QP oracle
harness (`docs/notes/2026-12-qp-oracle-harness.md`, `tests/qp/oracle_harness/`). Data:
`$HVB_DATA/qp-corpus/runs/walk-degen-*` (judged tables), `$HVB_DATA/tmp/walk-degen/` (traces,
classification tables, scripts). STATUS: diagnosis done; candidate c2 implemented and
judged; it misses the literal bar by ONE tolerance-band false optimum on corpus A default, and it
does not remove most dead ends (section 6); per the brief it is held for a ruling: no test
rewrites, no NLP sweep, no PR.

## 1. What was measured, and how

- **Base reproduction.** The harness's replay built from this branch (m8 10a16aa4d + harness) gives
  exactly the m8 base tables of the harness note on all three corpora (every QP's class identical:
  A default 2 965, A sqp-qn 3 560, MM 113). The candidate's control arm `off` (both new options off)
  reproduces them again, QP by QP.
- **Per-minor traces.** A new test-only tool, `hven_qp_trace_replay` (HVEN_TESTING build, the walk's
  read-only trace seam `walk_trace.h`), replays a dump and prints every nonzero QpCounters field and
  one line per minor (action, blocker, step, working-set signature, working-row residual, the add
  site's a'p, ...). Every base honest failure on a solvable QP was traced: 268 + 213 + 44 = 525
  (`tr-all/`), and classified by `scr/classify.py` (exit kind from the counters; whether the iterate
  ever moved; start and exit feasibility and objective gap from the m8 export, same run: minors
  match on all 525).
- **Targeted experiments**: the MM failures re-started from a feasible vertex (HiGHS simplex point of
  the constraints, empty seed working set); the walk with converged refinement on every pass.

## 2. Diagnosis (verified unless marked)

### 2.1 Exits of the base walk's honest failures on solvable QPs

| exit | A default | A sqp-qn | MM |
|---|---|---|---|
| dependent-blocker dead end (incl. rejected certificate, MM 13) | 113 | 110 | 35 |
| zero-motion exhaustion | 54 | 38 | 1 |
| saddle-exit miss (trusted kWrong inertia, no saddle direction) | 43 | 10 | 0 |
| stagnation stop | 24 | 5 | 0 |
| minor-iteration cap | 23 | 18 | 3 (per-QP time cap) |
| certificate refusals (bound/sign/row) | 11 | 32 | 3 |
| total | 268 | 213 | 44 (+1 toleranced) |

### 2.2 The dead end is an exit; what stands behind it

Each dead end classified by the iterate it ends on (precedence in this order):

| mechanism behind the dead end | A default | A sqp-qn | MM |
|---|---|---|---|
| **never moved**: degenerate START vertex, every pass a zero-motion add/exchange until the add-site rule ends it | 12 | 11 | 26 |
| **iterate off its rows**: exit primal violation > 1e-6 (start infeasible, never reached its rows) | 40 | 33 | 9 |
| **iterate off its rows**: started feasible and DRIFTED off rows it had met | 5 | 36 | 0 |
| nonconvex: zero-multiplier probe / ride (negative curvature) involved, feasible iterate | 46 (30 already at the local optimum) | -- | 1 |
| convex feasible degenerate vertex, no probe | 10 (5 at optimum) | 30 (22 at optimum) | 2 |

What the traces show, case by case:

1. **Stuck at a degenerate start vertex (MM's dominant case; verified on 26/26).** x never moves
   (x_inf constant over every pass). MM's cold start x0 = clamp(0, l, u) puts every variable on a
   bound; the face is flat (LP-like), so the regularized EQP answer is the ray
   p = -(1/primal_delta) P_Z (Hx + g) (`eqp_solve.h`). It is blocked at alpha = 0 by one tied bound
   per pass; each pin is one pass and one border update. QGROW7: 312 passes, 0 moving, 12 565
   dependency tests of which 12 387 dependent, 12 249 dependent blockers passed over, 130
   exchanges every one of which needed the locked-vertex unlock, 3 rank repairs, then the end.
   **Starting from a feasible vertex does not cure it** (8 of 41 MM failures solved from a HiGHS
   feasible vertex; QGROW7 is feasible at x0 already): infeasibility of the start is not the cause.
2. **Spurious dependent blockers come from the dual-regularization footprint (verified by
   intervention, inferred per-pass).** A constraint IMPLIED by the working set, c_r = A_W' v, has
   rate c_r' p = v' A_W p, exactly 0 for a step in the face. The one-step mu-free refinement leaves
   A_W p = dual_mu * lambda, and on flat faces lambda carries the 1/primal_delta of the ray: the
   traced add-site rates a'p of dependent blockers are O(1)..O(1e9) (QSHIP04S -4.9e9, QGROW7 -70,
   QSHARE1B -2.6e3). So implied constraints "block" at zero motion, the add site meets them as
   dependent blockers, and the pass-over / exchange / unlock / rank-repair chain runs until it
   ends the solve. The intervention: converging the refinement (the walk's existing
   EqpRefinement::kConverged, armed from the first pass) alone solves 10 of the 44 MM failures
   (QGROW7, QGROW15, CVXQP1_M, QSCFXM1, QSCRS8, QSCSD1, QSTANDAT, QETAMACR, QPCBOEI1, HUESTIS) and is
   the largest single lever on corpus A (section 6). The per-pass leak magnitude is read from the
   traces' a'p, not separately measured against A_W p (no trace column carries A_W p).
3. **Drift off the working rows (verified on traces; the walk-rows root cause 1).** sqp-qn STEENBRC
   m60: the working-row residual grows monotonically over 119 MOVING ordinary steps, 3.8e-13 ->
   1.27e-2, every step an ordinary add; the dead end comes at the end, at an iterate 1e-2 off rows
   it had met. 36 sqp-qn dead ends (SPANHYD 19, STEENBRC 8, STEENBRG 8, ...) are this.
4. **Infeasible start never reaching its rows** (A default 40, A sqp-qn 33, MM 9): the walk has no
   phase 1; equality rows are targeted by the EQP and every blocked step leaves them unmet. With the
   footprint gone (c2) part of these are solved; the rest is a phase-1 matter (section 8).
5. **Nonconvex second-order machinery** (A default 46): zero-multiplier probes and rides find
   negative curvature at a point that is already IPOPT's local optimum (30 of 46, gap < 1e-6),
   drop, ride, and the ride's blocker is dependent. MESH dominates (37).
6. **Wrong dependency verdict: the integer screen under rank-deficient equality rows (the
   dominant feasible-iterate dead end on A default).** `dependency_test` returns kDependent when
   `me + |W| + 1 > n` whatever the measured rho (`ws_independence.cpp`: `t.screen || rho <=
   kDepTol`). That count proves the FAMILY {Ae, A_W, a} dependent; it proves a in span(Ae, A_W)
   only when {Ae, A_W} is itself independent -- which a rank-deficient equality Jacobian denies
   (the walk's own E2 FIX8 note says so for the repair, and counts the add-site case as
   `dep_screen_under_mandatory_dependence`, "possibly a false dependent (the safe direction)").
   Once me + |W| reaches n with dependent equalities, EVERY further blocker is "dependent", its
   coefficients describe nothing, no member is admissible, and the add-site rule ends the solve.
   Counted on the traces: the last admitted add before the dead end was screen-positive with the
   equality rows detected dependent (`mandatory_dependent_entries` > 0) in **65 / 113** A default
   dead ends, 16 / 110 sqp-qn, 4 / 35 MM; another 19 / 14 / 11 were screen-positive without a
   detected equality dependence. Traced instance: sqp-qn MESH m38 (n = 41, me = 24 rank-deficient,
   |W| = 17): the walk reaches the optimum (-8729.56, IPOPT's value) at minor 3 and every later
   blocker is screen-dependent; dead end at minor 8 (that the final blocker's verdict came from the
   screen is inferred from the monotone count, the dead-end pass records no add). A second,
   smaller kind: ALLINITC sqp-qn m35/m36 (n = 4): the equality row (-2e-8, 2, 0, 0) and the pin
   e_1 are at angle 1e-8 < kDepTol = 1e-6, so the pin is "dependent"; the dead end is at x = 0,
   the optimum to 1.5e-7.

**Is the dead end mostly a symptom? Yes (ruling point (a)).** On corpus A about half of the dead
ends (114 / 223) end on an iterate that is off its own working rows -- a symptom of the missing
phase 1 (73) and of the footprint drift (41). Of the dead ends on feasible iterates, the largest
group is a wrong "dependent" verdict, the integer screen under rank-deficient equalities (item 6:
65 of the 113 A default dead ends were in that state at their last add). On MM it is mostly the
degenerate-vertex crawl itself (26 / 35), with footprint-made dependent blockers. Only the
footprint is common to several of these and fixable as one change; the candidate below fixes
it, and section 6 shows it is a broad gain that does NOT remove most dead ends (it solves 15 / 113
and 10 / 110 of them; its gains are zero-motion, cap and certificate failures). The dead end itself
needs the screen fix and a phase 1 (section 8).

### 2.3 The other half of the failures (coarse)

- zero-motion exhaustion (A 92): drop -> re-entry cycles at one point; under c2 they fall to 15 + 29.
- saddle-exit misses (A default 43, sqp-qn 10): a trusted kWrong inertia with no saddle direction;
  31 of the 43 default ones are at IPOPT's local optimum (the inertia verdict, not the point, is
  wrong); the 10 on sqp-qn are CONVEX QPs (a wrong inertia read on a PD Hessian).
- iteration cap / stagnation (A 70): mostly long degenerate crawls (BRITGAS, CRESC*), unchanged in kind.
- certificate refusals (A 43): bound/sign/row halves of the terminal gate.

## 3. Prior art (papers and documentation only)

- **Perturbation and lexicographic rules.** Charnes (1952); Dantzig, Orden & Wolfe (1955): perturb
  the right-hand side symbolically so no basic variable is zero; the lexicographic ratio test is
  its exact form. Wolfe (1963, "A technique for resolving degeneracy in linear programming", J.
  SIAM 11) perturbs only the constraints tied at the current degenerate vertex, lazily, and
  recursively inside the tied subproblem; the perturbation is removed when the vertex is left.
  `degeneracy_perturbation` (QPD-P) is a Wolfe-style lazy perturbation (index-keyed shifts of the
  tied members only); it differs in restoring once per solve and never re-arming.
- **Bland (1977)**, smallest-subscript rules: finite, slow. The walk's locked-vertex unlock (R-B)
  uses the Bland tie rule.
- **Harris (1973)** two-pass ratio test: relax bounds by delta, then pick the largest pivot within
  the relaxed step. `degeneracy_ratio_band` (R1a) is a Harris band.
- **EXPAND** (Gill, Murray, Saunders & Wright 1989, Math. Prog. 45): a working feasibility
  tolerance growing every iteration, a Harris ratio test against it, a guaranteed positive minimum
  step -- so the objective strictly decreases and no working set repeats -- and periodic RESETS
  that put nonbasics back exactly on their bounds and re-solve (always before termination).
  MINOS/SQOPT/SNOPT ("Expand frequency"). Hall & McKinnon (2004, Math. Prog. 100) give examples
  where EXPAND still cycles. The walk has no growing tolerance and no forced positive step; its
  finiteness rests on caps (the zero-motion cap 2(n + mi), budgets; `Termination.lean`).
- **Bound shifting / perturbation with clean-up** in simplex codes: CLP perturbs costs and bounds
  when it detects degeneracy; HiGHS's dual simplex perturbs costs and shifts bounds (Huangfu & Hall
  2018, Math. Prog. Comp. 10; Koberstein 2005 thesis); SoPlex shifts bounds (Wunderling 1996). The
  common pattern: solve the perturbed problem, REMOVE the perturbation, run a clean-up phase from
  the final basis, certify on the exact data only. QPD-P's restore-and-resume is this pattern with a
  single clean-up and no re-perturbation.
- **qpOASES** (Ferreau et al. 2014, Math. Prog. Comp. 6; Potschka et al. 2010): parametric active
  set; ties broken by RAMPING (a linear ramp on the homotopy data so no two constraints become
  active at the same parameter), FLIPPING BOUNDS for dependent bound pairs, and periodic DRIFT
  CORRECTION that re-establishes primal/dual feasibility of the working set -- the analogue of
  item 3 above. A dependent entering constraint is handled by an exchange chosen by a dual ratio.
- **Goldfarb & Idnani (1983**, Math. Prog. 27) dual method: a violated constraint dependent on the
  active set (zero primal step direction) takes a pure dual step and drops the active constraint
  with the minimum ratio u_j / r_j over r_j > 0; no such r_j: infeasible. **DAQP** (Arnstrom,
  Bemporad & Axehill 2022, IEEE TAC 67) is the same rule with recursive LDL' updates. The walk's
  exchange (ExchangePick; Gill & Wong 2015, Math. Prog. Comp. 7, Result 3.4(b)) is this rule in
  the primal method.
- **Fletcher (1993**, "Resolving degeneracy in quadratic programming", Ann. Oper. Res. 46/47;
  BQPD): at a degenerate vertex, a recursive local LP over the tied constraints only either finds a
  direction leaving the vertex or proves stationarity; the lexicographic order lives only in the
  tied subproblem. (A 2014 Fletcher reference named in the brief could not be identified from
  memory; not cited.)
- **SQOPT/SNOPT** (Gill, Murray & Saunders 2005, SIAM Review; user guides): phase 1 minimizes the
  sum of infeasibilities from a crash basis, then phase 2; EXPAND for degeneracy; elastic mode for
  infeasible subproblems.

**Where the walk's mechanisms sit against these, and what is missing.** Every one of the five
degeneracy options is a tie-breaking or tie-removing rule (Harris band, pivot bands, a fixed key,
Wolfe-style perturbation). None of the prior-art methods needs the walk's dependent-blocker
machinery, because in all of them a step lies EXACTLY in the face: simplex and dual active-set
codes compute it from a basis factorization, EXPAND and qpOASES correct drift explicitly. The walk
computes its step from a REGULARIZED KKT system and refines it ONE step, so implied constraints
acquire a nonzero rate (2.2 item 2). The first thing the prior art implies is therefore not another
tie-breaking rule but an exact face step -- the qpOASES "drift correction" / EXPAND "reset" idea,
applied at every solve by converging the iterative refinement the walk already has. Wolfe/EXPAND
perturbation is the natural second lever (degenerate vertices that remain degenerate with exact
steps), and the measurements below keep it an option.

## 4. Design (candidate c2)

Two options, default ON (`QpOptions`, `include/hven/qp/qp_types.h`):

1. **`converged_refinement` -- exact face steps.** Every EQP solve takes THE CONVERGED REFINEMENT
   (`eqp_solve.h`: further mu-free refinement steps against the proximal target, dual_mu backed out
   and primal_delta kept, each kept only if it strictly reduces the residual, to
   kBorderRefineRelFloor * max(1, ||rhs||) or kMaxBorderRefineSteps) from the first pass, instead of
   one step. No factorization is added. Derivation: for a working set W and an iterate on its face,
   the exact proximal step satisfies A_W p = b_W - A_W x = 0; any constraint c_r = A_W' v then has
   c_r' p = 0 and can never be a blocker; with one refinement step c_r' p = dual_mu v' lambda, whose
   size on flat faces is set by 1/primal_delta (2.2 item 2). Converging removes the term to the
   refinement floor. Prior history: global convergence was measured at NLP level in M8 QPC and
   rejected for ALLINITC ("removes the zero-centred stabilization a degenerate NLP needs"); the QP
   judge here says the opposite at QP level, and the TRAIN sweep (section 7) is the second judge, not yet run.
2. **`strict_row_certificate` -- the strict row certificate.** (a) The row contract
   (`worst_row_ratio`) reads a working inequality row on BOTH sides when its multiplier carries
   stationarity (lambda_j max|a_j| > optimality_tol * the KKT-point test's scale): a priced row the
   point is not on is a complementarity error (HS101 rung 2 under converged refinement alone: a
   working row 2.4e-4 inside, multiplier on it, false optimum by 1.7e-2). (b) A contract still past
   1x once the gray returns are spent REFUSES the certificate (kNumericalError) instead of
   certifying gray; counted `optimal_row_gray_exits` (not `certificate_row_refusals`, which routes
   the SQP to elastic mode). This is the harness note's recommendation 3b (the gray band) and it
   removes the false optima that exact steps would otherwise certify on gray rows (MSS2, STEENBRG/C,
   SPANHYD: primal 1.4e-6..6.6e-6).

`degeneracy_perturbation` stays an option (off): c2 + pt is the strongest arm on correct optima but
adds four tolerance-band false optima (section 6).

## 5. Termination

Neither option adds a loop, a constructor or an allowance to `proofs/lean/QpdProofs/Termination.lean`:
- `converged_refinement` changes the numbers a pass computes (p, the multipliers), not which pass
  kinds exist or what they spend. Every premise of the model is unchanged; the one premise that
  is about arithmetic, `move`'s h_descent ("UNBACKED", R's exact-arithmetic idealization), is
  approached MORE closely: the computed step is nearer the exact face step the premise assumes.
- `strict_row_certificate` (a) feeds the existing gray return (the `restart` constructor's THE GRAY
  RETURN, kGrayReturnBudget = 16, unchanged); (b) is a terminal exit (no successor state).
- So the measure argument and the caps (zero-motion cap 2(n + mi + Q), kRankRepairBudget, the minor
  cap) hold verbatim. Not re-proved because nothing the model states changed.

## 6. QP-level evidence (the harness; all three corpora; base = m8 10a16aa4d)

Class counts, base -> candidate (solvable = truth optimal/local; "unsolvable" = truth infeasible or
UNKNOWN):

| corpus | arm | correct opt | FALSE OPT | saddle | correct infeas | FALSE INFEAS | honest fail (solvable) | honest fail (other) |
|---|---|---|---|---|---|---|---|---|
| A default | base | 2090 | 9 | 5 | 501 | 0 | 268 | 90 |
| A default | **c2** | **2174 (+84)** | **5** | 7 | 502 | 0 | 197 | 78 |
| A default | c2 + pt | 2204 (+114) | 7 | 7 | 501 | 0 | 175 | 69 |
| A default | pt (m8) | 2126 (+36) | 12 | 5 | 500 | 0 | 235 | 85 |
| A sqp-qn | base | 2531 | 24 | 0 | 724 | 0 | 213 | 67 |
| A sqp-qn | **c2** | **2597 (+66)** | **9** | 0 | 725 | 0 | 166 | 62 |
| A sqp-qn | c2 + pt | 2611 (+80) | 10 | 0 | 733 | 0 | 152 | 52 |
| A sqp-qn | pt (m8) | 2552 (+21) | 25 | 0 | 729 | 0 | 193 | 59 |
| MM | base | 68 | 0 | 0 | 0 | 0 | 44 | 1 |
| MM | **c2** | **74 (+6)** | 0 | 0 | 0 | 0 | 37 | 2 |
| MM | c2 + pt | 85 (+17) | 0 | 0 | 0 | 0 | 28 | 0 |
| MM | pt (m8) | 79 (+11) | 0 | 0 | 0 | 0 | 32 | 2 |

Ablations (A default / A sqp-qn, correct optima, new false optima): converged refinement alone
+76 / +66 with 3 / 4 new false optima (HS101 D 1.7e-2; NET3 F; SPANHYD, MSS2 x3, STEENBRG P with a
gray row); the strict certificate alone +8 / -8, removing 4 / 9 false optima.

**False optima.** c2 removes 4 + 15 base false optima (3 + 6 become correct, 2 + 9 honest
failures) and adds ONE: A default NET3 m41 (convex, primal 1e-15, stationarity 6.8e-10 relative to
S = 1e4, objective 1.2e-5 above Clarabel's; IPOPT's own KKT-verified point on this QP is 1.3e-6 off,
also past 1e-6). It is the harness note's tolerance-band signature: the walk's stationarity test
holds; the residual times the distance to the optimum is the gap. **This is the one miss of the
literal bar.** c2 + pt adds four of the same kind (LAKES m5/m6/m7 rung, SAWPATH m3) and gets NET3
right. Zero FALSE_INFEASIBLE anywhere. Two new `optimal_saddle` on A default (HS92 m24/m25): the
point is IPOPT's own stopping point on the same QP (gap 2.7e-11), the kind the harness note lists
for base.

**Every QP that got worse under c2** (correct -> not correct), with the exit:
A default (19 correct optima and 1 correct infeasibility lost; exits from the c2 trace of each):
nonconvex trajectories that now take the inertia machinery differently -- BRITGAS m7 / m4 (minor
cap 11 700 / 4 500, 5 919 / 1 894 kWrong verdicts), BRITGAS m39 and CRESC100 m0, CRESC50 m1, DEMBO7
m7 (zero-motion exhaustion), BRITGAS m48, MESH m6 rung0 / m10 and SPANHYD m43 / m53 / m57 / m71 /
m75 / m77 (saddle-exit misses); dead ends -- ACOPR57 m1 / m2, MESH m14, NET3 m12; and DALLASM m0
(correct infeasible -> dead end: the verified-Farkas route is no longer reached).
A sqp-qn (4 correct optima and 3 correct infeasibilities lost): CRESC100 m12 soc, DEMBO7 m2, HS91
m11 (correct infeasible -> dead end, as DALLASM), MESH m92 (dead end), MSS1 m75 / m81 / m104 soc
(zero-motion exhaustion).
No QP that c2 made worse was made worse by a false answer: every one is an honest failure.
MM (4 lost): QCAPRI (minor cap), QSHELL (numerical error), STADAT1 (numerical error), STADAT3 (the
600 s per-QP cap -- cost, below). MM solved by c2: CVXQP1_M, HUESTIS, QETAMACR, QGROW7, QGROW15,
QPCBOEI1, QSCFXM1, QSCRS8, QSCSD1, QSTANDAT; c2 + pt adds CVXQP2_L, MOSARQP1, QBANDM, QBEACONF,
QPCBOEI2, QSCAGR25, QSCSD6, QSCSD8, QSCTAP2, QSCTAP3, QSIERRA and loses QAFIRO, QSTAIR, STADAT2,
QCAPRI.

**Cost** (QPs correct in both arms; informational, co-run): A default minors 70 862 -> 70 056, wall
170.7 s -> 205.0 s (+20 %, the refinement solves); A sqp-qn minors 42 284 -> 41 977, wall
254.8 s -> 239.6 s; MM minors 21 289 -> 21 287, wall 238.7 s -> 460.5 s, dominated by POWELL20
(135 s -> 302 s) and STADAT2 (44 s -> 95 s); STADAT3 now hits the 600 s per-QP cap. The converged
refinement's back-solves are the cost: on large MM QPs it roughly doubles the wall. Not a
measurement (co-run); an exclusive timing would be needed before quoting it, and the NLP-level
deadline check (section 7) is where it matters.

## 7. NLP level (TRAIN 547 cells vs m8 10a16aa4d)

NOT RUN. The lane binary for c2 is built (`$HVB_DATA/tmp/walk-degen/nlp/hven_bench_cell.c2`, hven at
83d1de066, lane source ainf-fix-v2/lanesrc, the ainf-fix-v3b procedure; the base is
`$HVB_DATA/tmp/ssn-start/review-fixes/sweep-after`, whose code is m8 10a16aa4d's). The sweep was
queued and withdrawn before it started: the QP-level bar is not met (section 6), which the brief
makes a stop-and-report point, and the TRAIN sweep is step 5 after it.

**ctest under c2 (Release, full suite, `--timeout 3000`):** 85 of 4 521 fail (layout pins updated
first: sizeof(QpOptions) 88 -> 96, sizeof(SqpOptions) 776 -> 784). By kind:
- options / reference / golden-trace pins (new `qp.` lines, the human trace header): 5.
- MECHANISM fixtures that assert a mechanism FIRES on a dump (rank_repairs, dep_implied_passovers,
  ride exchanges, refused exchanges, converged_refinement_arms, saddle shifted directions, the
  ascent footprint, stagnation readings, polish adoption, grey re-reads, band budget): about 55.
  With exact face steps those dumps no longer reach the mechanism; each would keep its coverage by
  running with `converged_refinement = false` (the control) -- a route pin, not a regression.
- count pins (battery corpora minors / factorizations / refine steps, HS sweep, warm-start corpus,
  latch counts): about 12.
- STATUS changes, the ones that matter: ACOPR57 primal QPs (TheLockedVertexUnlocks..., optimal ->
  kNumericalError; the harness shows the same two ACOPR57 QPs lost), ACOPR57 restoration QP
  (optimal -> iteration limit), ACOPP118 QP1 refactorize (optimal -> numerical error), ACOPR118
  entry 9 (objective 1.6 off the reference), E2Fix4 (a real terminal violation no longer ends
  kInfeasible -- the infeasibility verdicts the harness also shows lost: DALLASM, HS91, DEMBO7,
  CRESC100), and SQP-level elastic / restoration routes (elastic activations, restoration entries,
  majors). In the other direction STEENBRB restoration QP2, DALLASM-qn and BRITGAS-qn subproblems
  now certify optimal where the fixtures expected refusals (each needs the harness's check before a
  pin is rewritten). One seam assertion (a minor with action kUnset) is a pre-existing gap in the
  trace's action coverage (the gray return claims no action), exposed by the strict reading's
  extra gray returns.
None of these were rewritten: the brief allows test rewrites only after a candidate meets the bar.

## 8. Open, for the settler

1. The bar: c2 misses "zero new false optima" by NET3 m41 (tolerance band, 1.2e-5, IPOPT also
   misses it at 1.3e-6) while removing 19 false optima and adding +84 / +66 correct optima. c2 + pt
   adds four of that kind for +30 / +14 more. Ruling asked: accept c2 with NET3 recorded, or hold.
2. What remains behind the dead end after c2 (which base failures c2 solves, by mechanism:
   A default zero-motion 37 / 54, cap 13 / 23, stagnation 10 / 24, saddle miss 10 / 43, dead end
   15 / 113; A sqp-qn certificate refusal 14 / 17, zero-motion 16 / 38, cap 10 / 18, dead end
   10 / 110). The next fixes, in order of the counts:
   (i) THE SCREEN UNDER DEPENDENT EQUALITIES (item 6): the integer screen may decide dependence only
   when the equality rows are independent; with `mandatory_dependent_entries` > 0 the add site must
   use the measured rho, and the count invariant (R6, me + |W| <= n) must read rank(Ae), not me.
   Up to 65 A default / 16 sqp-qn dead ends. A change to a settled invariant: a design of its own.
   (ii) A PHASE 1 for infeasible starts (73 A dead ends; most of MM): the walk targets the true
   equality rhs from a box vertex with no feasibility phase; SQOPT/SNOPT minimize the sum of
   infeasibilities first, qpOASES homotopes from a feasible auxiliary QP.
   (iii) The nonconvex probe/ride machinery at points already at IPOPT's local optimum (A default
   46 dead ends, 31 saddle-exit misses).
   (iv) The degenerate start-vertex crawl (MM): QPD-P (pt) is the lever measured (+11 alone,
   c2 + pt below); a re-arming perturbation with a proper clean-up (EXPAND-style resets) is the
   principled form.
3. The harness's F criterion (1e-6 relative objective) is tighter than the walk's own
   stationarity tolerance guarantees on flat, large-gradient QPs (NET3, LAKES, SAWPATH): a
   tolerance-band rule in the judge or a sharper certificate is a separate decision.

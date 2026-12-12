# The walk on degenerate faces: the dependent-blocker dead end, diagnosed and judged at QP level (2026-12)

Branch `walk-degen` from m8 10a16aa4d with `qp-harness` (341c11784) merged. Judge: the QP oracle
harness (`docs/notes/2026-12-qp-oracle-harness.md`, `tests/qp/oracle_harness/`). Data:
`$HVB_DATA/qp-corpus/runs/walk-degen-*` (judged tables), `$HVB_DATA/tmp/walk-degen/` (traces,
classification tables, scripts). STATUS (round 1): diagnosis done; candidate c2 implemented and
judged; it missed the literal bar by ONE tolerance-band false optimum on corpus A default, and it
does not remove most dead ends (section 6); held for a ruling. STATUS (round 2, sections 9-16):
the settler accepted c2's direction and set landing conditions; this round carries them out --
the judge's TOLERANCE-BAND class, the lost infeasibility verdicts, the QPs c2 made worse, the
refinement's cost, the final harness pass, the TRAIN sweep, tests. Round-2 data:
`$HVB_DATA/qp-corpus/runs/walk-degen-r2-*`, `$HVB_DATA/tmp/walk-degen/r2/`. STATUS (landing,
section 17): settler ruling -- the code lands with BOTH options default OFF and documented as
EXPERIMENTAL; the default path is m8's walk (identity evidence in section 17); the default flips
later, after the NLP-level losses of section 14 are diagnosed and a phase 1 exists. Sections 4-16
describe the candidate with both options ON (round 2 called it "the defaults"); read "default" there
as "option on". Landing data: `$HVB_DATA/qp-corpus/runs/walk-degen-land-*`,
`$HVB_DATA/tmp/walk-degen/land/`.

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

Two options (`QpOptions`, `include/hven/qp/qp_types.h`; default ON in rounds 1-2, landed default
OFF and EXPERIMENTAL, section 17):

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

## 9. Round 2: the judge's TOLERANCE-BAND class, and the base and c2 tables re-read under it

Settler ruling: an answer that passes primal feasibility, stationarity, multiplier signs and
complementarity within 1e-6 on the independent recomputation, but whose objective gap to the
established convex optimum exceeds 1e-6, is `tolerance_band`, reported on its own and not a false
optimum (`judge.py`: the reason set is exactly `F`; `stat_xonly` is the best sign-respecting
multiplier fit on the active set, so it already carries signs and complementarity). The bar from
here on: zero NEW KKT-violating false optima, zero false infeasible, on every corpus.

The re-tabulation applies that rule to the existing judged rows (a pure function of the `reason`
column; `runs/walk-degen-r2-rejudge-*`). Old numbers in brackets:

| corpus | arm | correct opt | FALSE OPT | tolerance band | correct infeas | FALSE INFEAS | fail (solvable) |
|---|---|---|---|---|---|---|---|
| A default | m8 base | 2090 | 9 [9] | 0 | 501 | 0 | 268 |
| A default | c2 | 2174 | 4 [5] | 1 (NET3 m41) | 502 | 0 | 197 |
| A sqp-qn | m8 base | 2531 | 13 [24] | 11 | 724 | 0 | 213 |
| A sqp-qn | c2 | 2597 | 4 [9] | 5 | 725 | 0 | 166 |
| MM | m8 base | 68 | 0 [0] | 0 | 0 | 0 | 44 |
| MM | c2 | 74 | 0 [0] | 0 | 0 | 0 | 37 |

The base's 11 sqp-qn band answers are the harness note's "objective-only" signatures (CRESC50 x7,
HS84 x4: KKT within 1e-6, the gap the residual times the distance to the optimum, and HS84's a
positive multiplier on a row the point is off by 1.3e-5 absolute). Under the band class c2 has NO
new false optimum on any corpus: every FALSE_OPTIMAL left in c2 is a base one (A default CRESC50
soc m105/m116/m139/m150, D, nonconvex; A sqp-qn CRESC50 m77/m98/m123/m147, DF). NET3 m41 -- round
1's one miss of the literal bar -- is band.

## 10. The lost infeasibility verdicts

**Which half (verified).** The replay arms `cr` (converged refinement alone) and `src` (strict row
certificate alone) on the five QPs: every loss is the converged refinement's (`cr` loses all, `src`
keeps all). A default DALLASM m0, A sqp-qn CRESC100 m12 soc, DEMBO7 m2, HS91 m11; the ctest fixture
`E2Fix4ARealTerminalViolationStillEndsInfeasible` is the same mechanism (section 15).

**Why (verified on traces; HS91 m11 is the smallest: n = 5, one inequality row, all bounds).** The
row cannot be met inside the box. On the one-step walk the working face (the row and four bounds)
gives the regularized COMPROMISE point: the step balances the row's 1/dual_mu stiffness against H,
moves 0.43 to a point inside the box with the row still violated by 0.019, takes it (no blocker),
and the terminal classification reads the structural violation and verifies the Farkas certificate
(`terminal_farkas_certificates`). Under exact face steps the same face's step is the exact one,
2.33 long: it leaves the box, its blocker is the last free variable's bound, which is DEPENDENT on
the working set (|W| = n), no member is admissible, the add-site certificate (built from that
blocker's dependency) does not verify, and the add-site rule ends the solve kNumericalError --
the terminal classification, where the proof lived, is never reached. DALLASM and DEMBO7 are the
same (an iterate off rows it cannot meet; the exact step blocked by a dependent bound). CRESC100 m12
is different in kind: the exact walk crawls to a vertex (|W| = n = 6) off its rows by ~1 relative
where neither certificate verifies; the one-step walk wanders elsewhere (to a point 640 off) and
finds its add-site certificate there. That is path-dependent: the converged walk has no phase 1,
and the one-step walk's compromise steps are an implicit least-squares one.

**Fix (two parts).**
1. THE DEAD-END ROW CERTIFICATE (`walk_engine.cpp`, add site; `walk_engine.h`, Degeneracy): a dead
   end that would end kNumericalError on an iterate whose rows carry a structural violation reads
   the terminal classification's own row-half certificate, `verify_terminal_farkas`, at that
   iterate. It is verified on the QP's data with the classifier's margin (min over the box of
   w'x - y'b > floor + 10 sum |y_j| tol_j), so it is a proof wherever it is read; nothing else
   changes. Recovers DALLASM, DEMBO7, HS91 (and E2Fix4). Unconditional (it is a proof): it also
   fires under `converged_refinement = false` (the `off` arm gains 44 / 14 correct infeasibility
   verdicts on corpus A).
2. THE ONE-STEP FALLBACK (`QpEngine::run_with_fallback`): a converged solve that ends
   kNumericalError or kIterationLimit with its final iterate OFF ITS ROWS (a row past
   kInfeasibilityMarginFactor x feasibility_tol at the walk's own row scale), or at THE ASCENT
   REFUSAL (section 11), is redone once from the same seed with `converged_refinement` off, and that
   answer is adopted only if it is a verdict (kInfeasible or kOptimal; the strict row certificate
   stays on). Both solves' minors, factorizations and refinement steps are charged. It never
   recurses. Recovers CRESC100 m12; it is also what recovers the infeasible-start QPs exact steps
   leave at a crawl (MM QSHELL, QCAPRI, STADAT1: section 11). It is a stopgap for the missing
   phase 1 (out of scope here, section 8 (ii)), and is offered as such for the ruling (section 16).

Prior art. Active-set QP codes certify infeasibility from a phase-1 problem or a dual ray, never
from where a primal-feasibility homotopy happens to stall: SQOPT/SNOPT minimize the sum of
infeasibilities (phase 1) and declare infeasibility when that minimum is positive (Gill, Murray &
Saunders 2005, SIAM Review 47; SQOPT/SNOPT user guides); Goldfarb & Idnani's dual method (1983)
declares it when a violated constraint admits no dual step (the dual ray is the certificate); qpOASES
detects it when the homotopy cannot reach the target data (Ferreau et al. 2014); LP codes (HiGHS,
CLP) return a Farkas ray from the dual simplex. The walk's certificate is the Farkas inequality
checked on the data, which is the same object; reading it at every dead end on an off-row iterate
is what a code without a phase 1 can do, and the fallback is what it borrows until it has one.

**Result (final candidate, section 13):** no correct infeasibility verdict is lost on any corpus
(A default 501 -> 547, A sqp-qn 724 -> 742), and no false infeasibility anywhere.

## 11. The QPs c2 made worse: causes, and what answers each

Every QP round 1 listed (c2 vs m8, 31 on corpus A, 4 on MM), traced under c2 and under the arms
`cr` / `src`; the exits are c2's (`tr-c2loss/`, `r2/worse/`):

| cause | QPs | c2 defect? | answered by |
|---|---|---|---|
| infeasible face met at the add site, not the terminal classification (section 10) | A default DALLASM m0; A sqp-qn DEMBO7 m2, HS91 m11 | yes | the dead-end row certificate |
| infeasible start: the exact walk crawls / dead-ends OFF its rows (no phase 1) | A default ACOPR57 m1 / m2, NET3 m12; A sqp-qn CRESC100 m12 soc; MM QSHELL, QCAPRI | yes (the regularized compromise was the walk's only motion toward its rows) | the one-step fallback |
| an exact 7-pass ASCENT CYCLE to the minor cap: drop 112, ride 275 to f = -0.2429, add 112, then the EQP step on the new kWrong face -- a verified ascent (slope +56, p'Hp -447) whose p leaves its rows (the converged refinement cannot converge on an indefinite face: mu / (mu + s_i) > 1 for s_i in (-2mu, 0)), so the ascent guard's footprint branch declines and the step returns to the start point | A default BRITGAS m4 (4500 minors, 1894 kWrong), m7 | yes | THE ASCENT SADDLE RIDE (ride the face's verified negative curvature; fires 3x on corpus A) else THE ASCENT REFUSAL + the one-step fallback |
| a ZERO-MULTIPLIER PROBE drop at a stationary point: the exact post-drop step is ZERO (the dropped multiplier was 1e-30), so no ride is armed and the probed face's kWrong ends at the saddle exit, which finds no usable direction; under the one-step step the 4e-9 residual armed THE DECLINED RIDE, which undid the drop | A default MESH m10 | yes | THE VERIFIED PROBE (a probe's kWrong kept only with a usable negative-curvature direction; 209 restores on corpus A default) |
| zero-motion exhaustion at a feasible, stationary (stat 1e-13), kOk vertex with a real wrong-signed multiplier whose release re-enters at zero length: a degenerate vertex the exact path lands on and the one-step path's rounding residual stepped around | A default BRITGAS m27 (and m39 in round 1), CRESC100 m0, CRESC50 m1, DEMBO7 m7, SPANHYD m39 | no (degeneracy: the perturbation / EXPAND lever, section 8 (iv)) | the one-step fallback |
| saddle-exit miss: trusted kWrong on a nonconvex face at IPOPT's own local optimum, no verified direction (the base walk's 43-QP class; c2's path lands there instead of on the kOk face) | A default SPANHYD m43/m53/m57/m71/m75/m77, MESH m6 rung0, BRITGAS m48 | no (section 2.3) | the one-step fallback |
| a wrong-inertia read (trusted kWrong) on a CONVEX QP, the suspect ladder exhausted | MM STADAT1 | no (the 10 convex sqp-qn saddle misses of section 2.3 are the same misread) | the one-step fallback |
| dependent-blocker dead end at a feasible iterate on a kWrong face | A default MESH m14; A sqp-qn MESH m92 | no (nonconvex probe/ride, section 8 (iii)) | m14: the one-step fallback; m92: not answered (unknown truth) |
| the strict row certificate refuses a band answer (a positive multiplier on a row the point is off by 1.3e-5 ABSOLUTE) | A sqp-qn HS84 m3 / m4 | no: the certificate doing its job on a band answer | m3 recovered under the final candidate; m4 not (section 13) |
| stagnation stop on a band answer | A sqp-qn CRESC50 m97 / m108 / m162 soc | no (CRESC50's long degenerate crawls, section 2.3) | not answered |
| zero-motion exhaustion on QPs infeasible at 1e-8 (both LPs: infeasible) where base returned a 1.5e-8-feasible point the judge passes at 1e-6 | A sqp-qn MSS1 m75 / m81 / m104 soc | no: base's "optimal" is a tolerance-feasible answer on an infeasible QP | not answered (m81 recovered) |
| cost: the per-QP 600 s cap | MM STADAT3 | yes (cost) | section 12 |

What "the one-step fallback" means for the remaining rows (QpEngine::run_with_fallback): a converged
solve that ends kNumericalError, or kIterationLimit with its final iterate off its rows, is redone
once from the same seed on the one-step walk (`converged_refinement` off, the strict row certificate
on), and only a verdict (kOptimal, kInfeasible) is adopted. The rows marked "no" are not c2 defects
in the sense the ruling asks: they are the base walk's own failure classes (degenerate-vertex
exhaustion, saddle-exit misses, convex wrong-inertia reads) that the exact path reaches on QPs where
the one-step path's rounding-sized residual happened to step around them. Fixing those classes is
sections 8 (iii)-(iv); the fallback is what keeps c2 from losing what m8 solved meanwhile, and it
is measured, not assumed: section 13 shows no QP is answered worse than m8 on corpus A default and
none KKT-falsely on any corpus.

## 12. Cost: where the time goes, and the rate rule

**Where (verified on per-pass traces; the trace tool's `refine` column is the pass's refinement
steps).** Same minors, same factorizations, more refinement solves. MM POWELL20 (n = 10 000, all
5 001 passes on the bordered path): m8 1.04 bordered refinement steps per pass (5 195 in all), c2
5.85 (29 269; 576 passes at 4, 941 at 5, 931 at 6, 958 at 7, 619 at 8, 279 at 9, 95 at the cap of
10), and 8x the unregularized polish steps (8 132 vs 1 026); co-run wall 138 s -> 302 s with
minors 5 002 -> 5 001 and factorizations 39 -> 39. Corpus A in total (eliminated + bordered
steps per minor, over QPs): m8 p50 1.00 / p90 2.00 / p99 5.3; c2 1.33 / 5.3 / 11.2.

**Why a fixed depth is wasted (verified, MM QGROW7, 735 converged solves traced step by step).**
The starting residual of the converged loop is already at rounding relative to the solution:
||r|| / ||y|| has p50 1.8e-16 (||y|| ~ 1e7: the flat faces' 1/primal_delta multipliers), so
the floor kBorderRefineRelFloor * max(1, ||rhs||) = 7e-14 is out of reach for 290 of 735 solves,
which then spend steps contracting by 0.4 (p50) to 1.3 (p90, a stall) until a step fails to
decrease or the cap of 10 stops them.

**Rules measured (corpus A, code r2g -- the round-2 fixes before the fallback was widened to every
kNumericalError -- arm base; correct optima, A default / A sqp-qn; refinement steps):**

| rule | A default | A sqp-qn | eliminated + bordered steps (A default) | verdict |
|---|---|---|---|---|
| c2: floor or no decrease or 10 | 2215 | 2598 | 501 583 + 127 175 | baseline |
| backward error at 10 u (normwise, ||K|| ||y|| + ||rhs||) | 2173 | -- | 155 849 + 79 356 | REJECTED: -42 |
| backward error + halving (Arioli-Demmel-Duff in full) | 2172 | -- | 110 990 + 63 101 | REJECTED: -43 |
| halving (a step must lower the residual by 2x to continue) | 2215 | 2588 | 172 277 + 86 367 | -10 on sqp-qn |
| **10% (a step lowering it by less than 10% is the last)** | 2212 | 2599 | 289 712 + 90 668 | **chosen** |

The normwise backward-error test is wrong for this loop for a structural reason: the footprint
the loop exists to remove is mu * |lambda| in the constraint rows, and relative to ||K|| ||y||
(||y|| carrying those same 1/primal_delta multipliers) it is below rounding -- the test declares
convergence with the footprint in place, and the implied-blocker dead ends come back. The
stagnation rule keeps every contracting step and cuts the tail.

**Result (final candidate; co-run walls are informational, the exclusive ones in section 13):**
A default refinement steps 501 583 + 127 175 (c2) -> 291 860 + 94 272; per minor p50 1.25, p90
4.4, p99 10.4. MM STADAT3, which hit the 600 s cap under c2, solves (co-run 168 s; m8 156 s).
POWELL20 is NOT reduced: its converged loop contracts by more than 10% at every step and needs
~5.6 bordered steps per pass to reach the floor (28 237 in all; co-run 281 s vs m8 138 s). What
POWELL20 pays for is real convergence on a face that does not need it (no degenerate step, no
dependent blocker: the m8 walk solves it in the same 5 002 minors), and no local quantity the walk
reads tells such a face from one that does; bounding it further needs a per-face criterion (e.g.
converge only where a blocker tested dependent or the drop/re-entry memory fired), which is a
design of its own -- offered for the ruling, not done here. The rate rule also moved one MM QP:
STADAT2 ended kIterationLimit by the stagnation reading (41 s alone); the final code's fallback
takes that exit and STADAT2 is solved (section 13).

Exclusive timings (`box-lane --exclusive`, one replay process pinned, MKL_NUM_THREADS = 1, AMD Ryzen 7
5800X3D, 2026-12-06; informational, `r2/timing/solo.log`):

| MM QP | m8 | c2 | candidate at 74ad4289e (replay r2j: the rate rule, before the rounding check and the stagnation trigger) |
|---|---|---|---|
| POWELL20 | 131 s | 282 s | 268 s (5 001 minors; 28 237 bordered refinement steps) |
| STADAT2 | 42 s | 95 s | 41 s -- kIterationLimit by the stagnation reading under r2j; the final code falls back on it (section 13) |
| STADAT3 | 155 s | > 650 s (cap) | 164 s |

## 13. The final candidate on all three corpora (harness, `runs/walk-degen-r2-{Ad,Aq,B}-k`)

Code a9ac2185b (everything above: c2 + the dead-end row certificate, the one-step fallback on every
kNumericalError and on a kIterationLimit by the stagnation reading or off its rows, the verified
probe, the ascent saddle ride / refusal, the rate rule at 10%, and THE ROUNDING CHECK: the add
site's exact Farkas certificate is read a second time with its rounding floor before it may end
kInfeasible -- added after the j pass found two false kInfeasible on MM QFFFFF80 / QSCFXM2, which m8's
walk also produces on QPs of the candidate's BRITGAS trajectory, section 14). Arms: `base` = the
candidate's defaults, `off` = both c2 options off (m8's walk plus the unconditional dead-end
certificate and rounding check). Class counts (m8 base in brackets, judge with TOLERANCE-BAND):

| corpus | correct opt | FALSE OPT | band | saddle | correct infeas | FALSE INFEAS | fail (solvable) |
|---|---|---|---|---|---|---|---|
| A default | 2221 [2090] | 4 [9] | 0 [0] | 7 [5] | 547 [501] | 0 [0] | 158 [268] |
| A sqp-qn | 2601 [2531] | 5 [13] | 10 [11] | 0 | 742 [724] | 0 [0] | 158 [213] |
| MM | 77 [68] | 0 [0] | 0 [0] | 0 | 0 | 0 [0] | 35 [44] |

**Zero new KKT-violating false optima, zero false infeasible, on every corpus**: every FALSE_OPTIMAL
left is one of m8's (A default CRESC50 soc m105 / m116 / m139 / m150, D; A sqp-qn CRESC50 m77 / m98
/ m123 / m147 / m151, DF).

**Every QP that got worse against m8 (class transitions, `trans.py`):**
- A default: NONE. (m8 -> candidate: 128 failures -> correct, 46 -> correct infeasible, 3 false
  optima -> correct, 2 -> failure, 2 failures -> saddle (HS92 m24 / m25, IPOPT's own stopping
  point).)
- A sqp-qn (4): HS84 m4 (band -> kNumericalError: the strict row certificate refuses a positive
  multiplier on a row the point is off by 1.3e-5 absolute; the fallback walk refuses it too); MSS1
  m36 main (correct -> kNumericalError: m8 certified it GRAY -- a working row past 1x of its
  tolerance, 7.7e-8 relative, inside the judge's 1e-6 -- and the strict row certificate refuses gray
  exits by design, on both walks); MSS1 m100 / m104 soc (both LPs: INFEASIBLE; m8's "optimal" is a
  1.5e-8-feasible point the judge passes at 1e-6; the candidate ends kNumericalError). The first two
  are the strict row certificate's measured cost (two refusals of answers the judge accepts, against
  the 9 sqp-qn and 1 default false optima it removed in round 1); the last two are not regressions in
  substance.
- MM: NONE (9 failures -> correct: HUESTIS, QETAMACR, QGROW22, QGROW7, QSCFXM1, QSCRS8, QSCSD1,
  QSCSD6, QSTANDAT; QSHELL, QCAPRI, STADAT1, STADAT2 kept through the
  fallback, STADAT3 inside its cap at 168 s co-run). 37 fallbacks, 5 adopted. Co-run wall over the
  corpus (informational, a cap counted 600 s): 4 680 s -> 6 874 s.

Mechanism counts (A default / A sqp-qn): dead-end certificates 44 / 15; one-step fallbacks 193 /
207, of which adopted 15 / 12; verified-probe restores 209 / 0; ascent saddle rides 3 / 0; ascent
refusals 11 / 0. Refinement steps per minor over QPs (A default): p50 1.24, p90 4.4, p99 10.4
(m8 1.00 / 2.00 / 5.3).

## 14. NLP level: TRAIN 547 cells vs m8 cc6717b33

Procedure `ainf-fix-v3b` (`$HVB_DATA/tmp/walk-degen/nlp/`: lane source `ainf-fix-v2/lanesrc`, Release,
sequential MKL, 547 cells = 141 TRAIN problems x 4 labels minus the 17 deadline-truncated ones;
co-run, one process per physical core of one box lane, MKL_NUM_THREADS = 1, 600 s per cell). Base
rows: `ssn-start/review-fixes/sweep-after` (hven 3af00ff71; `git diff 3af00ff71 cc6717b33 --
src include cmake CMakeLists.txt dep` is empty: the same solver code). Candidate a9ac2185b:
`sweep-k`, movers `movers-k.txt` (j, one commit earlier: `sweep-j`, the same four losses). Every
status mover and the deadline cell were re-run ALONE (exclusive, `r2/timing/solo.log`): all
reproduced.

| label | cell | m8 | candidate |
|---|---|---|---|
| default | ALLINITC | optimal (28) | numerical_error (103) |
| sqp-ipm | ALLINITC | optimal (28) | numerical_error (103) |
| default | BRITGAS | optimal (50) | stalled (50) [j: numerical_error (48)] |
| default | CRESC100 | optimal (211) | max_iter (272) |
| sqp-ipm | CRESC100 | max_iter (227) | optimal (48) |
| sqp-ssn | CRESC100 | max_iter (266) | optimal (44) |
| sqp-qn | ACOPR57 | max_iter (300) | optimal (140) |
| sqp-qn | MSS1 | numerical_error (109) | optimal (32) |
| sqp-ipm | MSS2 | numerical_error, 516 s alone | DEADLINE (600 s, alone too) |

Ten more cells change status between two failures (MESH x4, LAKES x2, STEENBRB/C/G sqp-qn, ACOPP57
sqp-ipm optimal -> acceptable). Co-run wall (informational): 4 099 s -> 5 883 s over the sweep;
BRITGAS default 180 s -> 373 s alone; ACOPR118 sqp-qn 181 s -> 509 s co-run.

**QP-level attribution of the four solved -> unsolved cells** (`r2/attr/`: the lane patched with
`lane-dump.patch`, built against m8 and against the candidate; every walk solve dumped and sampled
by `corpus_a.py` into `runs/walk-degen-r2-train-{m8,m8b,j}`; each trajectory's QPs judged under the
candidate's replay and m8's (`runs/walk-degen-r2-attr-*`); the dump lanes reproduce the sweep rows):

| cell | trajectory | QPs | candidate vs m8 on the same QPs |
|---|---|---|---|
| ALLINITC default / sqp-ipm | m8's | 28 each | 28 correct under both |
| ALLINITC default / sqp-ipm | candidate's | 38 each | 24 correct + 14 failures under both: identical classes |
| BRITGAS default | m8's | 61 | 17 failures -> correct; nothing worse |
| BRITGAS default | candidate's | 62 | 4 failures -> correct; 2 FALSE_INFEASIBLE under BOTH (major 47 main and its elastic rung: m8's own walk's add-site certificate, the rounding gap of section 13; the final code's rounding check turns both into honest failures) |
| CRESC100 default | m8's | 40 | 4 failures -> correct; nothing worse |
| CRESC100 default | candidate's | 55 | 1 failure -> correct; 1 FALSE_OPTIMAL under both (m92 soc) |

**Verdict: no lost cell is explained by a QP answer that got worse.** On both trajectories of every
lost cell, the candidate's answer on each QP is at least as good as m8's on the same QP (same
class or better). The SQP fares worse along answers that are as correct or more correct -- the
round-1 premonition (M8 QPC rejected global convergence for ALLINITC at NLP level: "it removes the
zero-centred stabilization a degenerate NLP needs") is exactly what happens on ALLINITC. This is the
brief's ruling point; per the brief no test was rewritten and no PR opened (section 16). The
deadline cell is the cost ruling point: MSS2 sqp-ipm is unsolved in both, but the candidate's cost
pushes it past its deadline, alone as well as co-run.

## 15. Tests: not moved (the TRAIN ruling point came first)

Per the brief, tests follow only a clean TRAIN step; section 14 is a ruling point, so no fixture
was rewritten, no pin moved, and no PR opened. What is known for the next step (ctest Release, full
suite, `--timeout 3000`, at a9ac2185b: 107 of 4 522 fail; at the j code 87): the round-1 kinds
(options / reference / golden pins; mechanism fixtures that assert an inexact-step mechanism
fires, which keep their coverage with `converged_refinement = false`; count / route pins on the HS
battery, the warm-start corpus and SQP route fixtures), and three kinds new in round 2 that are NOT
pin moves and need design attention before any rewrite:
- `SqpWitnessFold.*` (5) and `QpWitnessSeam.WitnessReadsAnchorTheExitSeamCounts`: the one-step
  fallback keeps the adopted walk's nested `witness` counters and drops the first walk's -- the
  witness fold's accounting must define what a fallback solve reports.
- `QpCapRetry.AStagnationStopIsNotRetried`: the SQP deliberately does not retry a stagnation stop;
  the walk now retries it itself (the stagnation trigger). The two contracts must be reconciled
  (the SQP's reason not to retry vs. the walk's evidence that the one-step walk solves STADAT2).
- `QpEngineStructuralViolation.E2Fix4ARealTerminalViolationStillEndsInfeasible`: the verdict is
  KEPT (kInfeasible, both algebras) -- the dead-end row certificate gives it at the box corner -- and
  only its route pins (`terminal_mu_refines`, the violation at the returned point) move.
Every fixture whose status changes still needs its harness verdict before its pin moves.

## 16. Termination, verified vs inferred, and what is open for the ruling

**The Lean termination model** (`proofs/lean/QpdProofs/Termination.lean`). Its premises, per
mechanism: the dead-end row certificate, the ascent refusal and the rounding check are TERMINAL
exits (no successor state) and add nothing. The verified probe only restores, as the probe's kOk
branch does, and each member is probed at most once per point as before. The ascent saddle ride is
a ride: a moving ride strictly decreases f; a zero-length one is a zero-motion event inside the
zero-motion cap -- the saddle exit's premises, unchanged. The rate rule only shortens a loop already
capped at kMaxBorderRefineSteps. THE ONE-STEP FALLBACK is OUTSIDE the model: it runs a second,
complete walk (`converged_refinement` off, which never falls back), so the composite is bounded by
two walks' caps (2x the minor cap, 2x every budget); the model's premises hold for each walk
verbatim, and its statement is per walk, not per `QpEngine::solve` -- that sentence is what the model
would need to say. Not re-proved.

**Verified:** the re-tabulation as the rule applied to the judged rows, and the amended judge on
every round-2 pass (it judged them); which half lost the infeasibility verdicts (replay arms); the HS91, BRITGAS,
MESH m10, POWELL20, QGROW7 mechanisms (traces); every harness table above (judged from the
replays); every TRAIN status mover re-run alone; the attribution tables (judged); the exclusive
timings. **Inferred:** that the fallback's adopted answers would be the same in-cell (the harness
replays cold/warm as the dump says; the in-cell SQP state is not replayed); that the zero-motion
and saddle-exit losses are degeneracy / inertia classes rather than defects of the exact step
(they are reached by the exact path where the one-step path's residual stepped around them; no
fix of either was attempted).

**Process notes.** Two oracle `.rc` files in the read-only `qp-corpus/oracle/` (B/mm STADAT1 and
POWELL20, QPs without an oracle answer) were rewritten by my early passes' oracle retry (same kind
of record: a crash and a timeout); every later pass ran with `QPH_NO_RETRY=1`, and the attribution
passes keep their own oracle dir (`runs/walk-degen-r2-attr-oracle`). The amended judge's full
re-run on MM was started and cancelled (lane time); the re-tabulation rests on the rule being a
pure function of `reason`.

**Open for the ruling:**
1. TRAIN (section 14): four solved cells lost (ALLINITC default / sqp-ipm, BRITGAS default,
   CRESC100 default), four gained (CRESC100 sqp-ipm / sqp-ssn, ACOPR57 sqp-qn, MSS1 sqp-qn), every
   loss with QP answers no worse than m8's on both trajectories. ALLINITC is the M8 QPC finding
   again. Options: accept the outer-iteration losses; or keep exact face steps off the SQP's
   path where it needs the zero-centred stabilization (e.g. converged refinement on degenerate faces
   only); or an NLP-side change.
2. Cost (sections 12, 14): POWELL20 stays ~2x m8 alone (268 s vs 131 s) -- its refinement converges
   honestly and the rate rule cannot tell a face that does not need it; MSS2 sqp-ipm (unsolved in
   both) is pushed past its 600 s deadline, alone as well. A per-face criterion for converging is
   the next design if the ruling wants the cost bounded further.
3. The one-step fallback (sections 10, 11) is a stopgap for a phase 1 and for the degeneracy /
   inertia classes; it doubles the walk's cost on its failures (193 / 207 fallbacks on corpus A,
   15 / 12 adopted) and changes the SQP-visible contract of a walk failure (section 15). Accept as a
   stopgap, or require the phase 1 and the degeneracy lever first.
4. The strict row certificate's measured cost: A sqp-qn HS84 m4 and MSS1 m36 refused (answers the
   judge accepts at 1e-6).

## 17. Landing: both options default OFF (settler ruling)

**Ruling.** The code lands with `converged_refinement` and `strict_row_certificate` default OFF and
documented as EXPERIMENTAL, so the default path is m8's walk; the default flips later, after the
NLP-level losses of section 14 are diagnosed (another agent) and a phase 1 exists. Code at
b21923ba5 (the gating) on m8 1b76fffac (merged at 768df4545). Data: `runs/walk-degen-land-*`,
`$HVB_DATA/tmp/walk-degen/land/` (`scr/` scripts, `nlp/` the TRAIN sweep, `logs/`).

### 17.1 What each mechanism is gated by, and why

| mechanism | armed under | inert with both options off? | evidence |
|---|---|---|---|
| exact face steps (the converged refinement from the first pass) | `converged_refinement` | yes: `eqp_refinement_` starts at kModel, as in m8 | code; identity below |
| THE RATE RULE (`refine_until_converged`'s 10% stop) | `converged_refinement` (the `rate_rule` argument is the option) | yes: the release re-admission's converged loop is m8's | code; `EqpConvergedRefinement.*` |
| THE ONE-STEP FALLBACK (`run_with_fallback`) | `converged_refinement` | yes: returns `run()`'s answer before reading anything | code; fixtures |
| THE DEAD-END ROW CERTIFICATE | `converged_refinement`, and the fallback's own walk (`fallback_walk_`) | yes: m8's add-site exit | code; `QpWalkDegen.TheDeadEndRowCertificateProvesFletchersInfeasibility` (off: kNumericalError, counters 0) |
| THE VERIFIED PROBE | `converged_refinement` (and `independent_working_set`) | yes: the probe gets no verifier | code; MESH fixture (off: counter 0) |
| THE ASCENT SADDLE RIDE / REFUSAL | `converged_refinement` | yes: the footprint branch declines as in m8 | code; BRITGAS fixtures (off: counters 0) |
| the strict two-sided row reading; the gray refusal | `strict_row_certificate` | yes: one-sided reading, gray certified | code; LEWISPOL fixture |
| THE ROUNDING CHECK (add-site certificate re-read) | nothing: UNCONDITIONAL | no, by decision (17.2) | 17.2 |

Why the dead-end certificate is gated although it is a proof: on the one-step walk it fires too
(round 2's `off` arm gained 44 / 14 correct infeasibility verdicts on corpus A, every one an m8
honest failure), so leaving it on would move the default path; the ruling keeps the default path
m8's. It is armed on the fallback walk because that walk is the exact-step path's and round 2's
candidate armed it there (the option-on tables at the landed code equal round 2's QP by QP, 17.4;
what the fallback walk would answer without it was not measured). Offered for a separate ruling:
arming it on the default path is a pure gain in verdicts (a verified Farkas certificate, never a
false one) and would be measured on its own.

The three contract questions the fallback raises stay OPEN and are option-on only (none is reached
with the option off): (a) the fallback keeps the adopted walk's nested `witness` counters and drops
the first walk's (`SqpWitnessFold.*`, `QpWitnessSeam.WitnessReadsAnchorTheExitSeamCounts` fail under
the option); (b) the SQP deliberately does not retry a stagnation stop (`QpCapRetry.
AStagnationStopIsNotRetried`) while the fallback retries it inside the walk; (c) E2Fix4's route pins
(`terminal_mu_refines`, the violation at the returned point) move under the option while its verdict
holds.

### 17.2 The rounding check (8b20ab991): unconditional, by measurement

The add-site exact Farkas certificate was accepted by `verify_farkas` without a rounding floor of its
own; the check reads the same y a second time as a row-half certificate (`farkas_certifies`: widened
w, the sum's own floor, the classifier's margin) before the walk may end kInfeasible. The gap is in
m8: m8's walk returns kInfeasible on feasible QPs through it (below). Measured with the check
unconditional and both options off:

- TRAIN 547 cells vs m8 1b76fffac: 547 bit-identical (every key, the pin sha and wall columns aside;
  17.3). No cell moved.
- Harness, default arm, QP by QP against m8's base: A default and A sqp-qn identical (class, status,
  minors, factorizations); MM identical as well; `farkas_rounding_refusals` = 0 on every QP of the
  three corpora.
- Outside the corpora, what it moves on the default path (all three found by the fixtures):
  - BRITGAS default major 47, main and elastic rung 0 (round 2's attribution trajectory,
    `runs/walk-degen-r2-train-j`): FEASIBLE (IPOPT local -9.436e-5); m8's walk ends kInfeasible on
    both (FALSE_INFEASIBLE in round 2's judged attribution); now kNumericalError (honest failure).
  - SAWPATH major 0 qp0 (ctest fixture `e2-d4/C11_SAWPATH_qp0.txt`, an m7-era scratch dump):
    INFEASIBLE (HiGHS and Clarabel, oracle run at landing, `land/sawpath/`); m8's walk ends
    kInfeasible on a certificate that fails the rounding re-read (2 refusals) -- a true verdict on an
    unsound proof -- and now ends kNumericalError. `SqpElasticWitnessStart.
    SawpathMajor0LadderNeedsTheLastOptimalRung`'s premise line is re-premised (declared); its ladder
    pins, seeded from that failed solve, are unchanged.
  The rule's condition holds: nothing moved but unsound infeasibility verdicts (two false, one true
  on an unsound proof), so the check stays unconditional.

### 17.3 Identity of the default path

- **TRAIN** (procedure ainf-fix-v3b as in section 14; lane source `ainf-fix-v2/lanesrc`; co-run,
  one lane, MKL_NUM_THREADS = 1, 600 s per cell; `land/nlp/sweep-a`, `movers-a.txt`): base =
  `stat-guard/final/sweep-merged`, built at 9d2edd860, whose `git diff 9d2edd860 1b76fffac -- src
  include cmake CMakeLists.txt dep` is empty (the same solver code as m8 1b76fffac). Result:
  **cells 547; bit-identical 547; movers 0; other-column changes 0.** Repeated after m8 moved
  (resto-mono, c78af6c22, merged at 051af99a5): the landed head a58f0d613 against resto-mono's own
  merged-tree sweep (`resto-mono/review-fixes/sweep-merged`, built at 214d3b8f7, whose `git diff
  214d3b8f7 c78af6c22 -- src include cmake CMakeLists.txt dep` is empty): `land/nlp/sweep-b`,
  `movers-b.txt`: **547 bit-identical again.**
- **Harness**: the m8 base runs (`runs/m8-*`) were made at 10a16aa4d + harness; `git diff
  10a16aa4d 1b76fffac -- src/qp include/hven/detail/qp include/hven/qp` is empty and every other
  change in src/include between them is SQP-side or a testing hook, so the walk is m8's. The landed
  replay's `base` arm (the dump's options: both off) against m8's base, QP by QP (`land/scr/
  identity.py`): **A default 2965 / 2965 identical; A sqp-qn 3560 / 3560 identical; MM 113 / 113
identical** (class, status, minors, factorizations; `farkas_rounding_refusals` = 0 on every QP).

### 17.4 Option-on tables at the landed code (arm `on`; m8 base in brackets)

| corpus | correct opt | FALSE OPT | band | saddle | correct infeas | FALSE INFEAS | honest fail (all) |
|---|---|---|---|---|---|---|---|
| A default | 2221 [2090] | 4 [9] | 0 [0] | 7 [5] | 547 [501] | 0 [0] | 184 [358] |
| A sqp-qn | 2601 [2531] | 5 [13] | 10 [11] | 0 [0] | 742 [724] | 0 [0] | 200 [280] |
| MM | 77 [68] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 0 [0] | 36 [45] |

Against round 2's final candidate (`runs/walk-degen-r2-*-k`, both options then default): A default
and A sqp-qn identical QP by QP (class, status, minors, factorizations) -- the gating moved nothing
on the option-on path; MM identical too (77 / 0 / 36; the per-QP cap 600 s, one process and one
cap per arm). Failures on solvable QPs (the judge's column): A default 158 [268], A sqp-qn 158
[213], MM 35 [44]. The rounding check fires on the option-on arm on MM QFFFFF80 and QSCFXM2 only (the
two false kInfeasible it was written for); on no QP of the default arm.

### 17.5 Tests

With the defaults off the existing suite passes except where a pin names the new fields or the
rounding check moved a default-path answer; nothing else moved (the first full Release run at the
gated code: 4 of 4572 failed, the three options-dump pins and the SAWPATH premise below). At the
landed head a58f0d613 (m8 c78af6c22 merged): full ctest Release 4582 / 4582 and Debug 4582 / 4582
passed (`--timeout 3000`). Two route pins of the new fixtures are narrowed by measurement: MESH's
verified-probe route is Release's (a Debug build rounds the face differently and ends
kNumericalError with an unadopted fallback), and BRITGAS m47's default-path route off the reference
build is recorded, not pinned (macOS/Accelerate CI: kOptimal at a point 1.0e-4 off stationarity,
UNOBSERVED whether the rounding check fired there). QSCFXM2's option-on route is recorded on every
build, never pinned: two reference-dispatch Linux CI runs of the same code split (one with the
rounding refusal, one ending kNumericalError after 4740 minors without it; neither kInfeasible).
Declared:
- options-dump pins: `tests/solver/fixtures/options_dump/sqp_{default,perturbed}.txt` and
  `support/options_perturbed.h` gain `qp.converged_refinement` / `qp.strict_row_certificate`;
  `docs/options-reference.md` regenerated; `sizeof(QpOptions)` 88 -> 96 and `sizeof(SqpOptions)` 776
  -> 784 (round 1, unchanged); the options fingerprint folds each switch when SET (tags 8, 9), so
  default options hash as before; the QP dump writes `cr=1` / `src=1` when set (absent: off), so a
  default dump is byte-identical to m8's.
- `SqpElasticWitnessStart.SawpathMajor0LadderNeedsTheLastOptimalRung`: re-premised (17.2).
New: `tests/qp/seam/test_qp_walk_degen.cpp` (fixtures `tests/qp/fixtures/walk-degen/`, README with
each corpus id and oracle value): the default/fingerprint/dump round trip of the two switches, and
one fixture per mechanism, option on, expectation the oracle's -- HS91 sqp-qn m11 (a lost
infeasibility verdict, infeasible), FLETCHER default m1 (the dead-end row certificate, infeasible),
CRESC100 sqp-qn m12 soc (the one-step fallback, infeasible), MESH default m10 (the verified probe,
IPOPT -0.0128), BRITGAS default d1 m7 (the ascent saddle ride, a KKT point no worse than m8's
-16.3347), BRITGAS default m4 (the ascent refusal + fallback, -1.394354726514926), LEWISPOL default
m0 rung 3 (the strict row certificate refuses m8's false optimum; optimum 7.618682952675449),
MM QFFFFF80 and QSCFXM2 (the rounding check on the option-on path, optima 873147.46 and 27776161.58;
QSCFXM2 Release only, ~140 s, its route recorded), BRITGAS m47 main / rung 0 (the rounding check on the default path,
feasible). Routes (which mechanism fired) are pinned on the reference build only.

### 17.6 Termination (final statement)

`proofs/lean/QpdProofs/Termination.lean`'s statement is PER WALK (one `QpEngine::run`), and its
header now says so. With the options off (the default) a public solve is exactly one walk. Under
`converged_refinement` a solve may run a second, complete walk (the one-step fallback, which never
falls back): bounded by two walks' caps, each walk satisfying the model's premises verbatim; the
composite is not stated in Lean. walk-degen adds no constructor (section 16).

### 17.7 Oracle records (housekeeping)

The two `.rc` files round 2's early passes rewrote in the read-only `oracle/B/mm` are valid
no-answer records in run_pool's format (`<rc> <wall>` then the stderr tail; no `.json`, so the
judge reads the truth as unknown, as in every judged run since m8): STADAT1 `-6 8.17` with
"double free or corruption (out)" (a crash inside a comparator package), POWELL20 `124 300.01` (the
300 s cap). Re-derived at landing into a scratch directory (`land/oracle-check/`, run_pool's own
invocation and cap): STADAT1 aborts again (SIGABRT, 8.3 s, the same message), POWELL20 times out
again at 300 s. Left as they are. Every landing pass ran with `QPH_NO_RETRY=1`.

### 17.8 Verified vs inferred; open

Verified: the gating (code and the off-arm assertions of the fixtures); the default path's identity
on TRAIN and on the harness corpora; the rounding check's movers and their truths; the option-on
tables equal round 2's QP by QP. Inferred: that no other default-path QP outside the corpora and the
suite is moved by the rounding check (the check fired on no corpus QP and no TRAIN cell).
Open for the settler: (1) arming the dead-end row certificate on the default path (17.1); (2) the
three fallback contract questions (17.1); (3) the NLP-level losses and the cost (sections 14, 16),
which decide when the defaults flip.

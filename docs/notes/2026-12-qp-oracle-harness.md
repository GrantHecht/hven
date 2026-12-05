# The QP oracle harness, and the m8 QP solver's base rates (2026-12)

Branch `qp-harness` from m8 0df64eaf3. A measurement, not a fix: no solver code changes. The
harness lives in `tests/qp/oracle_harness/` (README there); its data in `$HVB_DATA/qp-corpus/`.

Why. Three rounds of walk fixes judged at NLP level (`walk-rows`, its note sections 1-2 and 8)
showed that NLP outcomes are a poor judge of a QP fix: an SQP can converge along a wrong QP answer
and fail along a right one. This instrument judges each QP against independent oracles.

## 1. Method

**Corpus A, subproblem QPs from real solves.** The 141 TRAIN problems (no HOLDOUT) under `default`
and `sqp-qn`, minus the 9 deadline-truncated cells of the standing sweeps (`deadline17.txt`):
273 cells, run by the hven-bench lane at m8 0df64eaf3 with the library's own QP dump
(`SqpAdvancedOptions::qp_dump_dir`, policy `kAll`) turned on by a 7-line lane patch
(`lane-dump.patch`, an environment variable, applied after the options dump). Co-run: one process
per physical core of one box lane, `MKL_NUM_THREADS=1`, 600 s per cell -- the standing TRAIN sweep
procedure. **The dump does not change the solve:** all 273 dumping cells' rows are identical to
the m8 0df64eaf3 TRAIN sweep's (`walk-rows/sweep/sweep-m8base`) on every shared column -- statuses,
iterations, objectives, residuals, every counter -- timing and the pin-string format aside
(`scripts/cmp_rows.py`: 273 identical, 0 differing). Each cell's dumps are sampled into the corpus
and the rest deleted (`corpus_a.py`): every walk solve that did not end optimal (up to 60 per cell:
first 20, last 20, 20 evenly spaced), and the optimal ones in full when a cell has at most 40, else
24 (first, last, evenly spaced). Kinds from the dump name: `main`, `soc`, `retry`, `fallback`,
`elastic` (a ladder rung), and `rest-<kind>` for the restoration sub-driver. Size cap
n + me + mi <= 20000 (no TRAIN dump exceeded it). Each kept file's sha256 and provenance (problem,
config, major, site, kind, solve sequence, in-cell status, dims) is in `A/manifest-<label>.tsv`.

**Corpus B, Maros-Meszaros.** The 138 convex QPs as the qpbenchmark project ships them (`.mat`,
`github.com/qpsolvers/maros_meszaros_qpbenchmark` at afa738d9, `data/`; EXDATA not fetched),
`B/raw/SHA256SUMS`. `mm_convert.py` turns `l <= Ax <= u` into equality rows, `<=` rows and the
variable box (the identity tail of A), and writes cold-start dumps solved on default `QpOptions`.
Size cap n + me + mi <= 20000: 113 problems kept, 24 larger ones listed and skipped (AUG2D*,
BOYD*, CONT-101/200/201/300, DTOC3, LISWET*, UBH1). CUTEst QPs were not added (the decoded CUTEst
tree on the box holds the TRAIN NLP set, not the QP set).

**Arms** (`qp_oracle_replay.cpp`; each a fresh engine, the dump's options, seed and overrides):
`base`; `wit` (`stationarity_witness_reading` on -- non-enforcing by contract, so its class is
base's and its value is its counters); `rk`, `db`, `rb`, `eb`, `pt` (one degeneracy option each);
`ipqp` (IpqpEngine, default IpqpOptions, trust region folded into the box); `ssn` (SsnEngine,
default SsnOptions, started from the seed x with zero multipliers). The replay starts a hot in-cell
solve warm (the dump does not carry the hot factor); the `incell` column records the in-cell status
so reproduction can be read.

## 2. Oracle

Per QP, on the effective QP (the trust region folded into the box), `oracle.py`:
- **convexity**: lambda_min(H) (dense up to n = 4000, else Lanczos); convex iff
  lambda_min >= -1e-10 max(1, |lambda_max|).
- **feasibility**: two LPs with zero objective, HiGHS (simplex) and Clarabel (interior point).
  Both infeasible = infeasible; both feasible = feasible; otherwise unknown.
- **optimum**: convex: IPOPT (cyipopt; tol 1e-10, bound_relax_factor 0, honor_original_bounds),
  Clarabel (gap/feasibility tolerances 1e-10) and HiGHS QP; nonconvex: IPOPT alone (a LOCAL point).
- **truth**: convex optimal when two or more oracles agree to 1e-7 relative (`agree`), or one is
  optimal, none contradicts, and its point passes the KKT reading at 1e-8 (`kkt`), or the oracles
  disagree and a KKT-verified point exists (`kkt`, with the disagreement recorded); unbounded when
  Clarabel and HiGHS both say so; nonconvex `local` when IPOPT's point passes the KKT reading at
  1e-8; otherwise UNKNOWN -- never guessed. A local truth is never used to call a hven answer false
  by objective.
Comparators are external tools called through their Python packages, never linked or vendored.

## 3. The judge

Every quantity is recomputed from the QP data (`kkt.py`), in hven's sign convention, against the
effective box. Scales: a row's own max(1, |b_j|, ||a_j||_1 ||x||_inf) and a bound's
max(1, |bound|, ||x||_inf) (the walk's own row/bound scales); stationarity over
S = max(1, ||g||_inf, ||Hx||_inf) -- the data's gradient scale, with the multiplier terms
deliberately left OUT of S so a huge multiplier cannot hide a residual -- after each component's
rounding floor c_i u m_i is removed (the dump test-support's own floor). The active set for the
multiplier search: slack at most 1e-6 of its scale.
- **primal**: worst relative violation of the equality rows, the inequality rows and the box.
- **dual, x only**: the smaller of (stage 1) the returned row multipliers with wrong signs projected
  to 0 and multipliers on rows the point is not on set to 0, every active bound's multiplier chosen
  optimally (this also recovers the TR duals the walk exports as 0), and (stage 2) the BEST
  sign-respecting multipliers on the active set by bounded least squares. Stage 2 answers "is x a
  KKT point at all", independent of what the solver returned; for a convex QP a pass is a
  certificate of optimality.
- **objective**: gap to an established convex optimum, FEASIBILITY-ADJUSTED: each optimal oracle's
  objective is charged the value of its own constraint violations at x's best multipliers
  (sum |lambda_j| viol_j), and the gap is read against the cheapest charged oracle. Section 5 shows
  why the adjustment is needed.
- **second order** (nonconvex, n <= 3000): lambda_min of H on the null space of every active
  constraint; below -1e-8 max(1, ||H||) refutes a local minimum.
- **signature readings of the export as returned**: `given_stat_raw` (stationarity of the exported
  multipliers, no projection), `given_sign` (worst wrong-signed exported multiplier / S),
  `given_compl` (a multiplier on a constraint the point is not on), and `gate_*` -- the walk's own
  terminal certificate gate (`QpEngine::terminal_certificate_gate`: bound half, sign half, row
  contract; it reads no data half) re-run on the exported point and a working set rebuilt from
  the export.

Classes: `correct_optimal`; `FALSE_OPTIMAL` (status optimal and P: primal > 1e-6, or D: no
sign-respecting multiplier meets stationarity at 1e-6, or F: adjusted objective gap > 1e-6
relative to max(1, |f*|)); `optimal_saddle` (nonconvex first-order point with negative curvature on
the active face); `correct_infeasible`, `FALSE_INFEASIBLE` (status infeasible, both LPs feasible),
`infeasible_unverified`; `honest_failure` (any other status, the per-QP cap included; the tables
count those on QPs the oracle solved). **Why 1e-6:** the walk's own feasibility and optimality
tolerances are 1e-9; 1e-6 is a thousand times looser, so nothing flagged is a tolerance artifact of
the solve, and the flagged answers are wrong by an amount an SQP step can feel. The tables also
give the FALSE_OPTIMAL count at 1e-8 and 1e-4.

## 4. Corpus and oracle facts

- **Corpus A**: 273 cells, 22 833 walk solves dumped (default 8 609, sqp-qn 14 224), 2 347 of them
  non-optimal in-cell; kept 6 525 QPs (default 2 965, sqp-qn 3 560), 427 MB. Kinds kept (default /
  sqp-qn): main 1 827 / 2 418, elastic 790 / 796, soc 110 / 147, restoration main/soc/elastic
  238 / 199. Every cell rc 0.
- **Corpus B**: 113 Maros-Meszaros QPs (n + me + mi <= 20000), 33 MB with the raw files. The
  oracle outputs take 82 MB and the three passes' results 532 MB: `$HVB_DATA/qp-corpus/` is 1.1 GB.
- **Replay reproduction** (base arm vs the in-cell status the dump records): default 2 920 / 2 965
  (98.5 %), sqp-qn 3 536 / 3 560 (99.3 %). The movers are hot in-cell solves replayed warm and
  minor-cap edges (e.g. default 20 in-cell kNumericalError replay optimal, 13 the reverse). The
  tables classify the replay, which is the solve the arms are compared against.
- **Convexity**: default 1 422 convex / 1 543 nonconvex (the exact-Hessian subproblems); sqp-qn all
  3 560 convex (the damped L-BFGS Hessian); B 107 convex, 1 numerically nonconvex, 3 unknown.
- **Truth** (`oracle-agreement.md` in `runs/`): default 549 infeasible (both LPs), 1 099 convex
  optimal (1 082 by agreement, 17 by a KKT-verified single/dissenting oracle), 1 167 nonconvex
  local, 150 UNKNOWN; sqp-qn 760 infeasible, 2 739 optimal (2 638 agree, 101 kkt), 61 UNKNOWN;
  B 104 optimal (103 agree), 3 local, 4 UNKNOWN (one oracle process crashed in a comparator
  library on STADAT1; two A QPs hit the oracle cap).
- **Oracle agreement** on the convex optima, pairwise within 1e-7 relative: Clarabel~IPOPT 1 076 /
  1 089 (default), 2 610 / 2 711 (sqp-qn), 104 / 105 (B); HiGHS is the outlier (HiGHS~Clarabel
  disagree beyond 1e-5 on 23 / 36 / 2), mostly by returning a point feasible only to its own 1e-9
  tolerance whose objective is lower than the exact optimum (section 5) or by its QP solver stalling
  (a 20 s cap; it stalls on degenerate elastic QPs). The two feasibility LPs disagree on 9 sqp-qn
  QPs: those are UNKNOWN, never guessed.

## 5. Calibration: ALLINITC default major 20 is NOT a false optimum

The brief's calibration case (from `walk-rows`' note section 8.3: "m8's walk returns kOptimal on a
face whose exact bound multiplier is -4.1e7, wrong sign; f = +1.475e-5 vs the true -1.8965e-5").
The QP (`A/default/ALLINITC/qp_p2367655_s1_00020_d0_m20_main.txt`, sha256 f21e9276..., identical to
the pilot's dump): n = 4, H positive definite (lambda_min 12.7), one row
-1.812e-6 x0 + 2 x1 = -8.21e-13, x1 >= 0, x3 fixed at 0, trust region 1.
**Solved in exact rational arithmetic** (Python `fractions`, both candidate faces):
- the face x1 = 0 (the walk's answer): x = (4.530e-7, 0, 3.297e-7, 0), f = +1.47495e-5, row
  multiplier +2.053e7, bound multiplier z1 = **+4.106e7 -- the right sign** in hven's convention
  (z > 0 at a lower bound; `qp_problem.h`). A KKT point of a strictly convex QP: the global optimum.
- the face with x1 free (the note's "true minimizer"): x1 = **-1.642e-12 < 0**: infeasible.
The note's minimizer violates x1 >= 0 by 1.6e-12 and buys 3.4e-5 of objective with it (the row
multiplier is 2e7: the QP is hypersensitive). Its "wrong sign" is a sign-convention reading. The
walk's answer is exact. The harness reads it as `correct_optimal` (primal 0, stationarity 0,
exported multipliers sign-correct) -- **verified**. What made the case look false: every
tolerance-feasible oracle undercuts it (HiGHS returns x ~ 0, f ~ 0, the row violated by 8.2e-13;
IPOPT returns f = 2.0e-5, WORSE than the walk; Clarabel agrees with the walk), so a judge that
compares objectives without charging the oracle for its own infeasibility calls it false (the
pilot's first judge did: 6 ALLINITC majors "F"). That is why the objective gap is
feasibility-adjusted (section 3). Consequence for `walk-rows`: section 8.3's ALLINITC diagnosis
("the SQP converges ONLY along that false answer") should read "along the exact answer; the
row-scaled mu returns a 1.6e-12-infeasible point the SQP then cycles on".

The judge's real calibration is therefore the other direction: a constructed wrong answer must be
caught. The corpus supplies them (section 6): sqp-qn ALLINITC major 21 (the walk-rows root-cause-1
fixture's neighbour) is caught as P (equality row violated 1.8e-6 relative, gap -9.1: "better"
than the optimum only by being infeasible), and every catch was checked against its numbers.

## 6. m8 base rates

Counts per class (1e-6 tolerances; FALSE_OPTIMAL also at 1e-8 / 1e-4; "solvable" = honest failures
on QPs the oracle solved):

| corpus | arm | QPs | correct opt | FALSE OPT | saddle | correct infeas | FALSE INFEAS | infeas unverified | honest failure | (solvable) | FO@1e-8 | FO@1e-4 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| A default | base | 2965 | 2090 | 9 | 5 | 501 | 0 | 2 | 358 | 268 | 16 | 0 |
| A default | rk | 2965 | 2091 | 9 | 5 | 501 | 0 | 2 | 357 | 268 | 16 | 0 |
| A default | db | 2965 | 2093 | 9 | 5 | 501 | 0 | 2 | 355 | 265 | 16 | 0 |
| A default | rb | 2965 | 2109 | 9 | 5 | 502 | 0 | 2 | 338 | 247 | 18 | 0 |
| A default | eb | 2965 | 2096 | 10 | 6 | 501 | 0 | 2 | 350 | 259 | 20 | 0 |
| A default | pt | 2965 | 2126 | 12 | 5 | 500 | 0 | 2 | 320 | 235 | 24 | 0 |
| A default | ipqp | 2965 | 1125 | 98 | 7 | 0 | 0 | 0 | 1735 | 1067 | 455 | 36 |
| A default | ssn | 2965 | 857 | 9 | 0 | 133 | 12 | 4 | 1950 | 1390 | 287 | 0 |
| A sqp-qn | base | 3560 | 2531 | 24 | 0 | 724 | 0 | 1 | 280 | 213 | 46 | 0 |
| A sqp-qn | rk | 3560 | 2531 | 24 | 0 | 724 | 0 | 1 | 280 | 213 | 46 | 0 |
| A sqp-qn | db | 3560 | 2532 | 24 | 0 | 724 | 0 | 1 | 279 | 212 | 46 | 0 |
| A sqp-qn | rb | 3560 | 2541 | 26 | 0 | 724 | 0 | 2 | 267 | 201 | 48 | 2 |
| A sqp-qn | eb | 3560 | 2534 | 25 | 0 | 724 | 0 | 1 | 276 | 210 | 47 | 0 |
| A sqp-qn | pt | 3560 | 2551 | 25 | 0 | 729 | 0 | 2 | 253 | 194 | 47 | 0 |
| A sqp-qn | ipqp | 3560 | 1637 | 182 | 0 | 0 | 0 | 0 | 1741 | 944 | 826 | 60 |
| A sqp-qn | ssn | 3560 | 1714 | 47 | 0 | 140 | 11 | 0 | 1648 | 999 | 787 | 19 |
| B (MM) | base | 113 | 68 | 0 | 0 | 0 | 0 | 0 | 45 | 44 | 1 | 0 |
| B (MM) | rk | 113 | 68 | 0 | 0 | 0 | 0 | 0 | 45 | 44 | 1 | 0 |
| B (MM) | db | 113 | 68 | 0 | 0 | 0 | 0 | 0 | 45 | 44 | 1 | 0 |
| B (MM) | rb | 113 | 65 | 0 | 0 | 0 | 0 | 0 | 48 | 46 | 1 | 0 |
| B (MM) | eb | 113 | 64 | 0 | 0 | 0 | 0 | 0 | 49 | 48 | 0 | 0 |
| B (MM) | pt | 113 | 78 | 0 | 0 | 0 | 0 | 0 | 35 | 33 | 1 | 0 |
| B (MM) | ipqp | 113 | 40 | 8 | 0 | 0 | 0 | 0 | 65 | 60 | 25 | 4 |
| B (MM) | ssn | 113 | 37 | 0 | 0 | 0 | 10 | 0 | 66 | 61 | 18 | 0 |

The `wit` arm is identical to base in every class on every corpus (non-enforcing, as its contract
says); its value is section 7's reading.

**The walk's false optima are rare and small.** default 9 / 2 965 (0.3 %), sqp-qn 24 / 3 560
(0.7 %), B none; every base one is below 1e-4 (FO@1e-4 is 0 for every walk arm except rb on sqp-qn, 2); at 1e-8 the
counts double (16, 46): there is a band of answers between 1e-8 and 1e-6 off. **The walk claims no
false infeasibility anywhere** (0 FALSE_INFEASIBLE on 6 638 QPs; 1 225 correct infeasibility
verdicts). **Its dominant error is the honest failure on a solvable QP**: default 268 / 2 965
(9.0 %), sqp-qn 213 / 3 560 (6.0 %), MM 44 / 113 (39 %; 42 kNumericalError, 3 at the per-QP cap). The 5 default saddles: STEENBRB m71 main
(lambda_min -2.0e-5 on the active face's null space; its objective above IPOPT's local value by 1.0 relative) and four
restoration QPs of HS88/HS92 (lambda_min -7.9 on the face; IPOPT, started at the same x0, stops at
the same point).

Every FALSE_OPTIMAL of the base walk (id: corpus/problem, kind, major; magnitudes; P = primal, D =
x-only stationarity, F = adjusted objective gap, all relative):

| config | problem | kind | major | reason | P | D | F | exported stationarity |
|---|---|---|---|---|---|---|---|---|
| default | LEWISPOL | elastic rungs 3-6 | 0 | P | 7.7e-6 | <=1.5e-9 | (infeasible) | 1.5e-6..1.5e-9 |
| default | CRESC50 (nonconvex) | main | 68 | D | 3e-15 | 8.1e-6 | -- | 4.5e-4 |
| default | CRESC50 (nonconvex) | soc | 105, 116, 139, 150 | D | <=5e-16 | 1.5e-6..4.0e-6 | -- | 2.3e-3..8.7e-3 |
| sqp-qn | LEWISPOL | elastic rungs 3-6 | 0 | P | 7.7e-6 | <=1.5e-9 | (infeasible) | <=1.5e-6 |
| sqp-qn | ALLINITC | main | 21 | P | 1.8e-6 | 0 | (infeasible) | 2.0e-2 |
| sqp-qn | STEENBRG | main | 59 | PD | 7.7e-6 | 6.8e-6 | (infeasible) | 9.4e-1 |
| sqp-qn | MSS2 | elastic rung 1 | 5 | D | 1.3e-7 | 5.9e-5 | -5e-8 | 8.3e-5 |
| sqp-qn | CRESC50 | main/soc | 67, 77, 98, 123, 147, 151 | DF | <=2e-12 | 1.1e-6..8.6e-6 | 1.1e-5..2.9e-5 | 4.7e-5..5.5e-3 |
| sqp-qn | CRESC50 | main/soc | 88, 97, 108, 141, 153, 162 | F | <=8e-13 | 4e-8..9.4e-7 | 2.4e-6..5.3e-5 | 2.0e-5..2.2e-3 |
| sqp-qn | HS84 | main | 3, 4, 5, 6 | F | 0 | <=1.1e-11 | 1.3e-6..6.6e-5 | 1e-11 |
| sqp-qn | LAUNCH | main | 10 | F | 1e-17 | 1.0e-7 | 4.1e-6 | 7.1e-7 |

The other arms' lists are in each pass's `tables.md` section 2.

## 7. Signatures: which certificate measure lets the false optima through

For each base false optimum the harness re-ran the walk's own terminal certificate gate on the
export (`gate_*`; bound half, sign half, row contract -- no data half), and read the export itself.
**The gate holds on every one of the 33, with signs_hold = 1 and bound_worst = 0.** The gate does
not see them; three different measures let them through:

| signature | default | sqp-qn | what the export shows | the measure that let it through |
|---|---|---|---|---|
| exported multipliers not stationary | 5 | 7 (+1 with the row) | stationarity of the EXPORTED multipliers 4.7e-5..9.4e-1 relative, signs fine | **no data half**: nothing at the kOptimal exit reads stationarity (QPC shipped the gate without it) |
| primal past tolerance, row contract GRAY | 4 | 5 (+1) | an equality row 1.8e-6..7.7e-6 relative off; the gate's own row reading is past 1x (`row_gray`) | **the row contract's gray band**: past 1x is recorded, not refused, when the caller does not defer; the structural test absorbs up to the margin x row_tolerance, whose footprint term is dual_mu x |lambda| (LEWISPOL: lambda 9.2e3, footprint 9.2e-5 vs violation 7.7e-6) |
| objective-only, KKT holds within 1e-6 | -- | 7 (CRESC50) | stationarity 4e-8..9e-7 at x, gap 2e-6..5e-5 | the 1e-6 dual tolerance itself: the residual times the distance to the optimum (large x) -- a tolerance-band answer, honest but not tight |
| objective-only, complementarity at row scale | -- | 4 (HS84) | a positive multiplier (19) on an inequality row the point is OFF by 1.3e-5 ABSOLUTE (9e-9 relative to the row scale ||a||_1 ||x||_inf = 1.4e3; ||a||_1 = 3.1e5) | **row-relative activity**: the row "met" relative to a large row scale; lambda x slack = the objective lost (6.6e-5) |

(MM has no walk false optimum in any walk arm: there the failure mode is entirely the honest
failure, section 9.)

**The witness reading** (`wit` arm, `QpCounters::witness`; flagged = any refusal / sign / bound-flip /
data-half / component-only count): it flags **9 / 9** default and **20 / 24** sqp-qn false optima
-- every data-half and row-gray one, 7 of the 11 objective-only ones, none of the four HS84
complementarity ones -- and also **129 / 2 090 (6.2 %)** default, **83 / 2 531 (3.3 %)** sqp-qn and
4 / 68 MM correct optima.

## 8. What the arms change

QP by QP against base (counts of class transitions; full lists in `tables.md` section 4):
- `rk` (repair key): +1 / 0 correct optima (default / sqp-qn). Nothing else moves.
- `db` (drop band): +3 / +1, by honest failures solved.
- `rb` (ratio band): +19 / +10 net (default: 38 failures solved, 19 correct answers lost to
  failures; sqp-qn: 17 solved, 7 lost, +2 false optima).
- `eb` (exchange band): +6 / +3 net (default: 32 solved, 24 lost, +1 false optimum, +1 saddle).
- `pt` (perturbation, experimental): **+36 / +20 net** (default: 52 solved, 16 lost, +3 false optima;
  sqp-qn: 26 solved + 6 infeasibility verdicts, 6 lost, +1 false optimum). The best single option on
  every corpus (MM: +10, 16 solved and 6 lost; rb -3, eb -4, db and rk 0 on MM).
- No option removes a false optimum (no FALSE_OPTIMAL -> correct transition in any walk arm).
- `ipqp` and `ssn` are engines, not options: driven cheaply through the same replay (ipqp on the
  TR-folded box, default IpqpOptions; ssn from the seed x with zero multipliers, default SsnOptions
  -- neither is how the SQP drives them, so these rows judge the engines standalone). IPQP: many
  "optimal" claims with dual residual 1e-6..1e-4 (98 / 182 false optima at 1e-6, 36 / 60 at 1e-4)
  and no infeasibility verdicts. SSN: the only engine with FALSE_INFEASIBLE claims (12 default,
  11 sqp-qn, 7 B -- elastic rungs of HS101/102/103/56/19/SPANHYD/YORKNET, LAKES restoration QPs,
  ten MM problems).

## 9. Where the honest failures come from

From the replay's own counters on the base arm's non-optimal, non-infeasible results: about half
end in the dependent-blocker dead end (`dep_blocker_terminations` > 0: default 171 / 358, sqp-qn
160 / 280, B 22 / 42), and on B almost every failing walk is degenerate throughout (degenerate
steps > 50 % of minors on 41 / 42; B failures are LP-like QPs from a cold start). The `pt` arm's
gains are on exactly these.

## 10. Decisions this informs (recommendations; diagnosis only, no fix made)

1. **How often the QP solver is wrong, and through which measure.** Wrong optimum: 0.3-0.7 % of
   subproblem QPs, always below 1e-4, never on MM; wrong infeasibility: never. Through (a) no data
   half at the kOptimal exit, (b) the row contract's gray band certified, (c) row-relative activity
   (complementarity at row scale). Honest failures on solvable QPs are 10-30x more frequent
   (6-9 % of subproblems, 39 % of MM).
2. **Witness reading on by default: no**, not as an enforcing gate in its present form: it would
   catch 29 / 33 false optima but turn 3-6 % of correct optima into refusals, i.e. 7x more correct
   answers lost than wrong ones caught. As a non-enforcing reading it changes nothing. A data-half
   check at the exit is the right measure for signature (a), but its threshold needs the 1e-6-scale
   evidence here, not the witness's 10 x optimality_tol. **Degeneracy options: none by default yet**;
   `pt` is the one worth an SQP-level round (largest net gain on all three corpora, +4 false optima
   across A at sub-1e-4 magnitude); `rb` second.
3. **Fix first: the honest failures, specifically the dependent-blocker dead end on degenerate
   faces** (half of all walk failures on solvable QPs, nearly all of MM's), with this harness as the
   judge (base -> arm transitions, zero new false optima as the bar). Second, the gray-band
   certification (signature b) -- small, local, and the only false optima with a primal violation.

## 11. Verified vs inferred; limits

Verified: the dump does not change the solve (273 / 273 rows identical); replay reproduction
(98.5 %, 99.3 %); every class count above (recomputed from data); ALLINITC m20 in exact arithmetic;
the LEWISPOL / HS84 / CRESC50 mechanisms from their numbers. Inferred: that the dependent-blocker
dead end is the first-order cause of the failures it ends (it is the exit; walk-rows section 1 found
exits to be symptoms of off-face iterates); the IPQP / SSN rows as statements about the SQP's use
of those engines (different starts and options).
Limits: corpus A is a sample (all non-optimal solves up to 60 per cell, the optimal ones sampled),
so rates are per kept QP, not per solve -- the non-optimal in-cell solves are over-represented by
design, which makes the honest-failure rate an upper-biased estimate and leaves the false-optimum
rate (a property of optimal claims) roughly unbiased; nonconvex QPs have only a local truth and
their objective is never used to call a hven answer false; 150 / 61 / 4 QPs have UNKNOWN truth;
the replay starts hot solves warm; tolerances are one choice (sensitivity columns give 1e-8 and
1e-4); HiGHS's QP solver was capped at 20 s; on B, 15 QPs hit the 600 s per-QP replay cap and their
missing arms were re-run one arm per process at 400 s each (CVXQP1_L, CVXQP2_L, CVXQP3_L and QSCTAP3 still hit it in 3-4 walk arms each: counted honest failures); MM is size-capped at
n + me + mi <= 20000 (24 problems out).

## 12. Prior art

Maros and Meszaros (1999) published the convex QP set with reference optimal objective values, and
the classic validation practice was a solver's objective against those values plus its own status.
Modern solver papers and the qpbenchmark suite (qpsolvers; OSQP, Stellato et al. 2020; ProxQP,
Bambade et al. 2022) judge each returned answer by recomputed residuals rather than by the status
alone: the primal residual ||Ax - proj_C(Ax)||, the dual residual ||Px + q + A'y||, and the duality
gap, each against a fixed tolerance (qpbenchmark's high- and low-accuracy settings), with "success"
= solver status success AND residuals within tolerance; reference solutions come from a
high-accuracy commercial or interior-point solve. This harness **follows** that practice -- residuals
recomputed from the data, never from the solver's counters; two accuracy levels (here three: 1e-8,
1e-6, 1e-4); the MM set as the convex benchmark -- and **departs** in four ways, each forced by what
an SQP subproblem solver must get right: (1) the dual residual is read twice, on the returned
multipliers AND as the best sign-respecting multipliers by bounded least squares, so an inaccurate
multiplier export is told apart from a wrong x (the CRESC50 sqp-qn answers pass the second and fail
the first); (2) truth comes from independent oracles (two or three, disagreement recorded, UNKNOWN
when they do not settle it) and the objective comparison is feasibility-adjusted, because
tolerance-feasible oracles undercut exact answers on hypersensitive QPs (ALLINITC); (3) residuals
are scaled per row and by the data's gradient scale, not absolute, because subproblem rows span 12
decades; (4) infeasibility and nonconvexity are classes of their own (false infeasibility against two
LPs; saddles by the reduced Hessian), which convex benchmarks do not need.

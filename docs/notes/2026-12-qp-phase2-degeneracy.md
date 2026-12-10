# The walk's crawl at feasible points: diagnosis and design (2026-12)

Branch `qp-degen` from m8 5aded0a55. STATUS: diagnosis and design, held for ruling. No code change.
Scratch, traces and scripts: `$HVB_DATA/tmp/qp-degen/` (`scr/`, `traces/`, `dep/`, `defic/`, `xdump/`,
`runs/crawl10/`). The per-minor tap was built from a scratch copy of the tree (never committed); it is kept as `tap.patch`, against 5aded0a55. The tap
only adds fields to the test-only trace record. It is inert: the base-arm counters equal the step-0
traces and the m8 harness rows, QP by QP.

## 0. The answer in brief

**Mechanism.** The ten crawlers split into three different failures. None of them is the classic
ratio-test tie that EXPAND-style devices exist for.

1. **ACOPP118 (7 QPs, 97% of that cell's minors): a cycle through DEPENDENT working sets.**
   - Within the first ~15-50 minors the walk admits bound pins that are EXACTLY linearly dependent on
     the working set. With those pins, the 236 equality rows restricted to the free columns have rank
     227 at the measured iterates (9 exact dependencies; up to 24 elsewhere in the run). The next
     singular value is 3.75e-5, which is 6e-8 relative, and its square, 1.4e-9, is below
     `dual_regularization` = 1e-8.
   - Because of that, the pins' multipliers are not unique. The walk's regularized solve picks one
     representative. Its Dantzig "violations" (1e4-5e5) are artifacts of that choice.
   - 82% of all drops (10,350 of 12,639 over the seven QPs) release a pin that is dependent on the rest
     of the working set. The face does not change, so the exact step is zero. The computed step's
     component on the released bound is noise: median 5e-5 of ||p||, with an ASCENT slope. The bound
     re-enters at zero step, which accounts for 64-98% of the zero-motion minors. Ratio ties are exactly
     1 throughout.
   - The few steps that do move have objective changes of either sign. Every one clears the point
     memory, and the walk closes an exact cycle: period 9-70 over only 7-36 working sets in the second
     half of each run.
   - Converged refinement (exact face steps) does not remove it. It only changes which cycle the walk
     enters: period 12-90, 81% dependent drops.
2. **NET3 restoration (13,325 minors): a period-4 certification loop at the optimum.**
   - The walk reaches the optimal objective (-302.56103364, oracle -302.56103364) by minor ~2,000.
   - For the remaining ~11,000 minors it repeats one 4-pass loop, 2,958 times:
     - a blocker whose independence test is UNDECIDABLE is admitted as a deferred add;
     - the next pass's re-check removes it again;
     - a flat-face step of length 0.33 that ASCENDS (slope +0.026) moves the iterate, which clears the
       point memory and the known-dependent mark;
     - the walk then drops on a multiplier of 8.5e-5 and comes back.
   - True vertex degeneracy is present (300-650 tied blockers per zero step), but it is not what loops.
3. **STEENBRB (2 QPs): a monotone march through new vertices with real ties**, ending
   `zero_motion_exhausted`.
   - There is no cycle: almost every working set is new, and no drop is a dependent drop.
   - The default walk reaches the optimal objective but cannot certify it.
   - The Wolfe-style perturbation the QPD round left default-off (`degeneracy_perturbation`) solves both
     QPs correctly at QP level (433 and 1,499 minors).

**What the fixed-pattern prototype's 33,922 -> 945 minors means.** The ACOPP118 cycle is a numerical
attractor, not a combinatorial necessity:

- the choices that build and keep it are decided below the resolution of the regularized algebra:
  which dependent pin to admit, which non-unique multiplier representative to drop on, and the sign of
  a 1e-8 leave rate;
- another elimination order rounds those choices differently, and that trajectory did not fall into
  the cycle;
- NET3 broke the other way, for the same reason.

That is the expected behaviour of a walk whose working set is dependent and whose decisions read
μ-regularized multipliers (section 2.6).

**Recommendation: (i) and a root-cause fix, not (ii).**

| step | change | what it does |
|---|---|---|
| D1 | anti-cycling the walk can rely on (section 5.1): progress-keyed point memory and a working-set history | Makes a cycle impossible in floating point: a working set may not be re-entered unless the objective has fallen beyond its rounding floor. A detected cycle first arms the tie perturbation, then stops at the best point with the cap's status. Cheap and sound. Its yield is the minors, not the verdicts. |
| D2 | the root cause: an EXACT linear-independence invariant on the whole working set, mandatory rows included (section 5.2) | Decided mu-free and metric-free, with "undecided" treated as dependent rather than admitted. Then the walk's solves and multipliers are taken at mu = 0 (or mu much smaller than sigma_min^2) on certified-independent sets. That removes the non-unique multipliers, the dependent drops and the ascent steps. |
| D3 | the tie device for STEENBRB-type marches | Default-on `degeneracy_perturbation` (QPD-P), measured on the harness. |
| (ii) | gradient projection / block pivoting | Not first. ACOPP118 needs 0 net working-set changes to reach the oracle's local optimum: its active set equals the seed's 39 bounds. NET3 needs about 570 changes but has its optimal objective by minor 2,000. Only STEENBRB's march (185-200 changes, 920-1,212 minors, 100+ ties per zero step) would profit from multi-change steps. Registered as a conditional step 4. |
| (iii) | exact equality steps alone (converged refinement) | Measured not to end the ACOPP118 cycles (section 2.4). Under D2 it becomes the natural consequence (mu = 0 on independent sets), not a separate lever. |

Order and expected yield (section 5.6):

1. D1 first. It is cheap and sound, and its effect is predictable from the traces: the 7 capped
   ACOPP118 QPs stop within one cycle period after entering the cycle (about 9-90 minors), not at
   4,710, and NET3 stops near minor 2,000, not 13,325.
2. D2 next. It is the change expected to turn the crawls into solves.
3. D3, ruled on its harness rates.

## 1. What was measured, and how

- **Tap (scratch, `$HVB_DATA/tmp/qp-degen/tap.patch`, never committed).** Per minor, it adds these fields to the test-only trace seam's record:
  - an FNV hash of the iterate's bytes;
  - `||Ae x - be||inf`;
  - `||lambda_e||inf` and `||z||inf` from the previous price;
  - the exact working-set change since the previous pass (`+b190U`, `-r12`, ...);
  - the full pin list at minor 0;
  - optionally (env `HVEN_TAP_X=lo:hi`) the full iterate.

  `hven_qp_trace_replay` prints them. Build: Release, clang++, `HVEN_MKL_THREADING=sequential`,
  `HVEN_BUILD_TESTS=ON`.
- **Runs.** All went through `box-lane`, co-run, `MKL_NUM_THREADS=1`; counters only, no timing quoted.
  - Traces of the ten crawlers under the arms base, cr (converged refinement), rb (QPD R1a) and pt
    (QPD-P): `traces/<arm>/`.
  - Iterate dumps over cycle windows: `xdump/`.
  - A harness pass (`run_corpus.sh`, the shared oracle) with the arms base, cr, on, rb, pt, ssn and
    ipqp: `runs/crawl10/`.
- **Offline exact readings (scripts in `scr/`).** All dense, using numpy/scipy on the dumps, with the
  working set reconstructed from the trace deltas:
  - `face.py`: the face's rank, reduced Hessian and exact multipliers at a dumped iterate;
  - `dep.py`: for EVERY drop, whether the released pin is linearly dependent on the rest of the working
    set (face dimension before and after);
  - `defic.py`: the rank deficiency of the equality rows on the free columns at every minor;
  - `actdist.py`: the active-set distance from the start to the oracle's optimum;
  - `a0.py`-`a2.py`: per-minor classification from the trace columns.

  Limitation: `dep.py` and `defic.py` read equality rows and pins only. On ACOPP118 and STEENBRB no
  inequality row ever enters the working set, so the reading is complete there. On NET3 (38 distinct
  rows enter) it is approximate.

## 2. Diagnosis

### 2.1 Q1: decreasing, stalled or cycling? Distinct working sets and points

Base arm (m8 default). "Period" is the smallest P such that the working-set signature repeats at lag P
on at least 95% of the second half. "f up/down" counts minors after minor 150 where the objective at
the next pass's iterate rose or fell (beyond 1e-13 relative).

| QP | minors | distinct WS (all / 2nd half) | period | f up / f down | zero-motion | status |
|---|---|---|---|---|---|---|
| ACOPP118 m3 | 4710 | 309 / 22 | 31 | 733 / 716 | 2313 | cap |
| ACOPP118 m5 | 4710 | 163 / 13 | 24 | 945 / 762 | 1567 | cap |
| ACOPP118 m7 | 4710 | 282 / 17 | 33 | 677 / 565 | 1701 | cap |
| ACOPP118 m8 | 4710 | 318 / 36 | 70 | 262 / 134 | 2122 | cap |
| ACOPP118 m9 | 4710 | 222 / 23 | 46 | 590 / 298 | 1955 | cap |
| ACOPP118 m10 | 4710 | 125 / 7 | 9 | 1014 / 2025 | 1550 | cap |
| ACOPP118 m11 | 4710 | 502 / 27 | 52 | 189 / 366 | 2062 | cap |
| NET3 rest m0 | 13325 | 1499 / 3 | 4 | 2975 / 3292 | 902 | cap |
| STEENBRB m4 | 1212 | 1189 / 587 | none | 19 / 189 | 839 | kNumericalError |
| STEENBRB m5 | 919 | 913 / 456 | none | 16 / 37 | 545 | kNumericalError |

**ACOPP118 and NET3 CYCLE.** The objective is not monotone: it rises on roughly as many minors as it
falls. Working sets recur exactly. The objective at a recurring working set repeats to 12-13 digits,
for example m5: f = 0.6499596352302 at minors 500, 1000, 3000 and 4000, and 0.667942016 at minors 200,
2000 and 4709.

The ITERATE does not recur bit for bit: 2,400-3,200 distinct x hashes per ACOPP118 run, with no exact
(working set, x) recurrence. That is why a device keyed on "x unchanged" never fires (section 2.5).

**STEENBRB does not cycle.** It is a slow, almost monotone march through new vertices (2.3).

### 2.2 Q2: what produces each zero-motion minor (ACOPP118)

Classification of every zero-motion add (`a2.py`):

| QP (base) | zero-motion adds | re-entry of the bound the previous pass released | of which slope > 0 | ratio ties |
|---|---|---|---|---|
| m3 | 2313 | 859 | 859 | all exactly 1 |
| m5 | 1567 | 1532 | 1532 | all 1 |
| m7 | 1701 | 1658 | 1656 | all 1 |
| m8 | 2122 | 2097 | 1962 | all 1 |
| m9 | 1955 | 1770 | 1574 | all 1 |
| m10 | 1550 | 1022 | 514 | all 1 |
| m11 | 2062 | 1990 | 1984 | all 1 |

- There are no ratio-test ties at all, so this is not vertex degeneracy in the EXPAND sense. The QPD
  arms that re-decide ties are exactly inert: `rb` and `pt` reproduce the base arm's minors and
  factorizations on all seven, digit for digit.
- The dominant zero-motion minor is this: drop pin j on a Dantzig violation of 1e4-5e5, then on the
  next pass the EQP step re-enters j at alpha = 0.
- At the re-entry, `|p_j| / ||p||inf` has median 5e-5 to 6e-4 (5e-5 on m5, where |p_j| ~ 1.6e-8 against
  ||p||inf ~ 4e-4). The slope `(Hx + g)'p` is POSITIVE, and the walk's own inertia reading is kOk.
- In exact arithmetic, a drop of a strictly wrong-signed multiplier on a positive-definite face gives a
  descent direction that leaves the released constraint (slope = -violation x leave rate < 0). The
  computed direction does the opposite.

**The exact reading at the dumped iterates (m5 base, minors 2999-3013, `face.py`):**

- Pins: 100 (61 of them at TR-box faces). Free columns: 244.
- The equality block on the free columns has **rank 227 of 236**: nine singular values at 5e-14 (1e-16
  relative to the largest, 599), then 3.75e-5, then 9.8e-4. The inconsistent part of the residual (its
  component in the left null space) is 2.7e-9, so the dependence is consistent.
- The face is 17-dimensional with reduced Hessian eigenvalues 25.7 to 4.9e3, so it is
  positive-definite on the face. Full `Ae` has rank 236: the dependence is created by the pins.
- At a stationary point of such a working set the pin multipliers form a 9-dimensional affine family,
  `z_P(t) = z_P + (Ae_P' Y) t`. The regularized solve returns its own representative, and the drop
  reads it.

**Every drop, tested for dependence (`dep.py`: does releasing the pin change the face dimension?):**

| QP | base: dependent / all drops | cr: dependent / all drops |
|---|---|---|
| ACOPP118 m3 | 861 / 1146 | 1360 / 2040 |
| ACOPP118 m5 | 1727 / 1915 | 1353 / 1353 |
| ACOPP118 m7 | 2072 / 2074 | 1995 / 2216 |
| ACOPP118 m8 | 1143 / 2237 | 1129 / 1129 |
| ACOPP118 m9 | 1380 / 2066 | 2041 / 2050 |
| ACOPP118 m10 | 1025 / 1027 | 171 / 2039 |
| ACOPP118 m11 | 2142 / 2174 | 2115 / 2162 |
| **all seven** | **10,350 / 12,639 (82%)** | **10,164 / 12,989 (78%)** |
| NET3 rest m0 (rows ignored) | 0 / 3172 | 1 / 198 |
| STEENBRB m4, m5 | 0 / 105, 0 / 188 | 0 / 294, 0 / 188 |

A DEPENDENT drop leaves the face unchanged: in exact arithmetic its step is zero and its "violation"
is not a property of the QP. On cr m10, most drops are rank-independent. The cycle has the same shape
there (drop, zero-step re-entry with slope +0.03, ascending moving steps). It sits on the NEAR-dependent
direction: sigma ~ 3.75e-5, sigma^2 below mu. In the μ-regularized algebra a direction whose sigma^2 is
below mu is not resolved, so it behaves as dependent (verified: the pattern; inferred: that this
direction is the one involved on m10).

**How the dependence gets in (`defic.py`, rank deficiency of the equality rows on the free columns,
per minor).** On m5 base the deficiency goes from 0 to 8 in minors 13-24. Each step up is an ORDINARY
add (`kAdd`, the working set grows by one pin), and it reaches 24 at peak. The histogram over all
minors is 8: 1,517; 9: 2,464; 10: 575. That is, the whole crawl runs at deficiency 8-10. The other six QPs
and the cr arm are in the table in 2.2a.

So the walk's independence test admits pins that are exactly dependent. The add-site test reads
rho in the (H + delta) metric through the mu-regularized factor (`ws_independence.h`). Its own header
states that a converged grey reading is not a distance: `||H||` and a rank-deficient A_W amplify the
residual it stops on. On m5 there were 2,285 tests: 1,910 were grey re-reads, of which 193 came out
dependent, and there were 81 stall admits. Every other candidate was admitted as independent, and the
rank reading shows that many of them were not.

**So, Q2's two candidate mechanisms, separated:**

- **(a) Vertex degeneracy in the tie sense** (many constraints tied at the point): NOT present on
  ACOPP118 (ties = 1). It is present on NET3 and STEENBRB (2.3).
- **(b) Inexact equality rows and regularization noise:** present, but as the TIE-BREAKER, not the
  cause:
  - the row residual is the dual footprint, ||Ae x - be||inf ~ 1.0-1.5e-5 on base and 3e-7 to 6e-6 on
    cr, with |lambda_e| ~ 5e3 and |z| ~ 1e5;
  - it decides the sign of a leave rate that is zero in exact arithmetic;
  - removing most of it (cr) leaves the cycle in place.
- **The cause, call it (a'): a linearly DEPENDENT working set, against the LICQ the walk's drop rule
  presumes.** Dependent pins enter through an independence test that cannot certify independence. The
  drop rule then reads non-unique multipliers. Most of the cycle's minors are dependent drops whose
  exact step is zero.

The rules that produce each zero-motion minor:

1. `drop_worst` (Dantzig) releases a dependent pin on a representative multiplier.
2. The next pass's `ratio_test` admits that pin's 1e-8-sized rate as blocking. Its rate threshold is
   `kEngineDenomTol` on |p_i|, absolute, and the slack is 0.
3. The add site re-admits it through the point memory (`pt_admit`, exempt), or exchanges it.
4. The cycle's few moving steps (`kAdd` with alpha > 0, `kMoveOnly`) are row-restoring or noise
   steps. Their slope has either sign, and they clear the point memory (`pt_clear`).

### 2.2a Deficiency per QP and arm

Rank deficiency of the equality rows on the free columns (me - rank(Ae_F)), over every minor
(`defic/*.txt`). Before it is the share of minors with a dependent working set; after it, the modal
and the largest deficiency.

| QP | base: minors dependent; modal / max | cr: minors dependent; modal / max |
|---|---|---|
| ACOPP118 m3 | 4690 / 4710 (99.6%); 6 / 22 | 4690 / 4710; 4 / 22 |
| ACOPP118 m5 | 4697 / 4710 (99.7%); 9 / 24 | 4698 / 4710; 10 / 15 |
| ACOPP118 m7 | 4685 / 4710 (99.5%); 4 / 23 | 4689 / 4710; 2 / 22 |
| ACOPP118 m8 | 4677 / 4710 (99.3%); 4 / 12 | 4677 / 4710; 6 / 13 |
| ACOPP118 m9 | 4677 / 4710 (99.3%); 2 / 13 | 4673 / 4710; 2 / 19 |
| ACOPP118 m10 | 4666 / 4710 (99.1%); 6 / 15 | **529 / 4710 (11.2%)**; 0 / 15 |
| ACOPP118 m11 | 4666 / 4710 (99.1%); 5 / 15 | 4666 / 4710; 3 / 10 |

On 13 of the 14 (QP, arm) runs, the walk works on a linearly dependent working set from the first
~15-50 minors to the cap. The exception, cr m10, is the run whose drops are rank-independent (2.2):
its cycle runs on an independent but nearly dependent working set (inferred: the sigma ~ 3.75e-5
direction, whose sigma^2 is below mu). It cycles just the same. That is why D2 asks for resolution at
sigma_min (R3) as well as exact independence (R2).

### 2.3 NET3 and STEENBRB

**NET3 restoration major 0** (n 1,379, me 394, mi 127; convex; oracle optimum -302.56103364).

- The walk's objective is -302.5610336 from minor ~2,000 on: the optimal value, to 9 digits. The tail is
  an exact period-4 loop, repeated 2,958 times.
- Each period:

  | step | event | detail |
  |---|---|---|
  | 1 | a pass the trace does not label (action kUnset) | It removes pin 1173: a deferred add the re-check found dependent. |
  | 2 | `kAdd` of pin 423 | alpha = 1.08e-3, ||p|| = 307, |dx| = 0.333, slope +0.026, `p'Hp = 0`, the step inside the face. f rises by 2.8e-5. |
  | 3 | Dantzig drop of 423 | violation 8.5e-5 |
  | 4 | `kAdd` of pin 1173 | Its independence test is UNDECIDABLE, so it is admitted as a deferred add. |

- Counters: `dep_undecidable` = `dep_deferred_adds` = `dep_recheck_removals` = `dep_uncertified_trims`
  = 2,958.
- The known-dependent mark and the point memory both clear, because the iterate moves 0.333 twice per
  period. Neither device can end the loop.
- True vertex degeneracy is also present: zero-motion adds see 300-650 exactly-tied blockers. Under cr
  the walk certifies the optimum in 1,400 minors (correct by the oracle). Under rb and pt it ends
  kNumericalError at 1,113 and 1,057 minors.
- The unlabelled pass is a gap in the trace seam: the deferred-add re-check removal path sets no
  `QpWalkAction`, and the seam's own contract calls a kUnset record an instrumentation bug. Registered
  (section 7).

**STEENBRB majors 4 and 5** (n 468, me 96, mi 0; convex).

- A monotone march: 1,189 of 1,212 and 913 of 919 working sets are distinct, and f falls on 189 and 37
  of the counted minors against 19 and 16 rises.
- Zero-motion adds see 1-150 tied blockers. Every drop is rank-independent.
- The walk arrives at the optimal objective (m5: -6,048,233,778, oracle -6,048,233,777.8) and ends
  kNumericalError on `zero_motion_exhausted`.
- Under pt (QPD-P, the lazy Wolfe perturbation) both QPs end correct_optimal (433 and 1,499 minors). Under
  rb only m4 does (1,178). Under cr both end kNumericalError.
- The oracle's optimum needs 185 adds and 16 drops (m4), or 184 adds (m5), from the start.

### 2.4 Exact equality steps (Q2 (b), measured)

Under `converged_refinement` (arm cr, first walk traced):

- The row residual falls from 1.0-1.5e-5 to 3e-7 to 6e-6 absolute. It is still not at the floor: the
  refinement's contraction on the near-null direction is mu/(mu + sigma^2) ~ 0.88, and the rate rule
  stops it.
- The cycles persist: period 12-90 over 9-62 working sets, with f rising about as often as it falls.
- Dependent drops are still 78%.

In the harness, `cr` and `on` (the fallback walk included) cap all seven ACOPP118 QPs at 9,420 minors.
The phase-1 prototype's exact FIRST step solved 2-3 of the 7, by starting the walk off differently
(qp-phase1 §9). It does not stop the cycle once the walk is in one. Exact steps are necessary for
sound decisions, but they are not sufficient while the working set is dependent.

### 2.5 Q4: why the existing anti-cycling devices do not end it

| device | what it does | why it does not end the ACOPP118 / NET3 cycles |
|---|---|---|
| point memory (zero-motion re-entry rule, `WalkSeen`) | A member released and re-entered at one iterate is drop-exempt until the iterate moves. | Every cycle contains moving steps (3 in m5's period of 24; 2 in NET3's period of 4), and `pt_clear` runs on any motion. The memory never holds more than one period's worth of events. |
| zero-motion cap 2(n + mi + rereleases) | Ends kNumericalError after that many releases and re-entries at ONE point. | Counted per point, and cleared with the memory. 1,432 on ACOPP118, never approached. |
| QPD R1a/R1b/R1c (ratio, drop and exchange bands) and QPD-P perturbation | Re-decide ties, or perturb tied blockers. | ACOPP118 has no ties (ratio_tied = 1 on every zero step), so all are inert there, verified digit for digit. On NET3 they change the end (kNumericalError) but not the cause. |
| stagnation reading | 10 consecutive full steps with no blocker and no progress. | Full steps are interleaved with drops and adds; the run never reaches 10. |
| standstill retreat | Once per solve: border path to eliminated path. | Fired once (m3); it changes the algebra, not the cycle. It is what switches ACOPP118 onto the eliminated path (qp-la-cost §4). |
| independence test plus exchange | Keeps W independent and exchanges dependent blockers. | It certifies dependence only. Grey and stalled readings are ADMITTED, so exactly dependent pins enter (2.2). On NET3 the undecidable test defers, and the re-check removes, without end. |
| the Lean termination model | Measure: f strictly decreases on moving steps. | Its premise is violated in floating point: 945 rises against 762 falls on m5. The model is sound; the walk's steps are not descent steps on dependent faces. |

### 2.6 The elimination order and the fixed-pattern prototype (coordinator's items)

**Measured here.** Three decisions in the cycle are made at or below the regularized algebra's
resolution:

- the post-drop leave rate: |p_j| ~ 1e-8 against ||p|| ~ 1e-4..1e-2, and exactly 0 in exact
  arithmetic;
- the choice among non-unique multipliers (9 free parameters);
- the dependency test's grey readings.

The near-null direction has sigma^2 ~ 1.4e-9, under mu = 1e-8 and under Pardiso's static-pivot
threshold of 1e-8 ||K||. The qp-la-cost shadow run measured that the same eliminated K factored in
another order differs in inertia on 0.5% of ACOPP118 factorizations and by 1e-10 (median) in the
answer.

A 1e-10 relative change is far below most decisions, but it is not below a leave rate that is zero by
construction, or a choice among equal-cost representatives. The trajectory is chaotic with respect to
those decisions: one flipped sign sends it into a different working-set sequence.

**Inferred (not measured: no fixed-pattern trace was taken).** The fixed-pattern trajectory (945 minors,
5 majors, same NLP optimum) is one such different sequence that did not admit, or did not keep, the
dependent pins that build the cycle. NET3's break under the same switch is the other side of the same
coin. The undecidable test sits on the same resolution edge. Neither is a property of the padding.

**Consequence for the design.** No fix that keeps decisions on mu-regularized multipliers of a
dependent working set can be made robust by choosing a better factorization. The decisions have to be
taken where they are well defined: on an independent working set, with multipliers solved at a
resolution that sees its smallest singular value (section 5.2).

### 2.7 Q3: how many changes were needed, and what an ideal method needs

Active-set distance from the start x0 = clamp(seed) to the oracle's optimum (`actdist.py`; the
oracle's x within 1e-6 relative of a bound):

| QP | active at x0 | active at oracle optimum | adds / drops needed | walk minors |
|---|---|---|---|---|
| ACOPP118 m3-m11 (each) | 39 | 39 (IPOPT local) | 0 / 0 | 4710 (cap) |
| NET3 rest m0 | 785 | 967 (IPOPT) / 976 (Clarabel) / 1098 (HiGHS) | about 377-450 / 137-195 | 13325 (cap); optimal objective by about 2000 |
| STEENBRB m4 | 275 | 444 | 185 / 16 | 1212 (fails) |
| STEENBRB m5 | 259 | 443 | 184 / 0 | 919 (fails) |

ACOPP118's QPs are NONCONVEX: the oracle's lam_min is -171 on the full space. IPOPT's local optimum
has exactly the seed's active set (the same 39 bounds). The walk instead descends into a
lower-objective region at the trust-region box, ending with 99-108 pins, 61 of them at TR-box faces,
with f 0.650 against IPOPT's 0.805 on m5. That is a legitimate move for a nonconvex QP.

At minor 0 the walk runs the temporary-vertex start repair (inertia kWrong). On the seed face the
reduced Hessian has one eigenvalue at -1e-12, a zero-curvature direction: verified with `face.py`.
Inferred: it is the AC-OPF angle invariance, bounded only by the TR box. The repair and the next ~100
minors add about 60 pins. Reaching the walk's own final region needs about 60-70 changes; the walk
spent about 100 minors on them and 4,600 cycling.

What an ideal method needs:

- ACOPP118: about 1 EQP to the seed face's minimizer (IPOPT's point), or about 70 changes to the
  walk's lower region. Not 4,710 either way.
- NET3: a few hundred changes. About 2,000 sufficed for the objective.
- STEENBRB: about 200.

One change per minor is not the binding constraint on any of the ten. The cycle and the certification
loop are.

### 2.8 Q5: convexity on these faces; what reference solvers do

**Convexity.** Every face the walk works on in the ACOPP118 crawl has a positive-definite reduced
Hessian:

- the walk's own inertia reads kOk on 98-99% of passes (kWrong on 53-99 of 4,710 per QP);
- `face.py` gives eigenvalues 25.7 to 4.9e3 on the 17-dimensional cycle faces of m5.

The QP is nonconvex globally, but convex on the faces of the cycle. NET3 and STEENBRB are convex.

**References** (harness pass `runs/crawl10/`, shared oracle; `ssn` and `ipqp` are hven's other two QP
engines):

| QP | base | cr / on | rb | pt (QPD-P) | ssn | ipqp |
|---|---|---|---|---|---|---|
| ACOPP118 m3, m5, m9, m10, m11 | cap | cap (9420) | cap | cap | kNumericalError | cap or kNumericalError |
| ACOPP118 m7, m8 | cap | cap (9420) | cap | cap | **correct** | cap |
| NET3 rest m0 | cap | **correct, 1400** | kNumericalError, 1113 | kNumericalError, 1057 | kNumericalError | kNumericalError |
| STEENBRB m4 | kNumericalError | kNumericalError | **correct, 1178** | **correct, 1499** | cap | kNumericalError |
| STEENBRB m5 | kNumericalError | kNumericalError | kNumericalError | **correct, 433** | cap | kNumericalError |

The external oracles (IPOPT on all ten; Clarabel and HiGHS on the convex three) solve every QP. HiGHS's
QP solver is an active-set method (QUASS). It refused or failed STEENBRB m5 in the oracle run and
solved NET3 and STEENBRB m4. Its iteration counts were not captured (the iteration-count read in
`scr/ref.py` did not run; section 7).

## 3. Prior art (papers, guides and permissive source only)

Each entry: mechanism, guarantee, cost, fit to hven.

- **EXPAND** (Gill, Murray, Saunders & Wright, "A practical anti-cycling procedure for linearly
  constrained optimization", Math. Programming 45 (1989) 437-474; used in MINOS, QPOPT, SQOPT and SNOPT
  per their user guides).
  - Mechanism: a feasibility tolerance that grows slowly every iteration. The two-pass ratio test
    picks the largest pivot among the blockers within the expanded tolerance and forces a positive
    step of at least tau/|p_i|. Periodic resets put bounds back exactly.
  - Guarantee: a strictly positive step on every iteration, so the objective falls strictly between
    resets and cycling is impossible in practice. It is not a theorem in floating point.
  - Cost: O(n) per ratio test.
  - Fit: it targets TIES at degenerate vertices. ACOPP118 has none, and M7 W2's EXPAND arm moved
    nothing (qp-phase1 §1). It does nothing for dependent working sets. A candidate for STEENBRB-type
    ties, beside QPD-P.
- **Wolfe's perturbation** (Wolfe, "A technique for resolving degeneracy in linear programming", J. SIAM
  11 (1963) 205-211) and **Fletcher's recursive variant for QP** (Fletcher, "Resolving degeneracy in
  quadratic programming", Annals of OR 47 (1993) 307-334).
  - Mechanism: perturb only the constraints tied at a degenerate point (lazily, recursively), solve the
    perturbed problem, restore.
  - Guarantee: finite termination in exact arithmetic for the convex QP (Fletcher).
  - Cost: bookkeeping.
  - Fit: this is QPD-P (`degeneracy_perturbation`). Measured here: it solves both STEENBRB crawlers. It
    is inert on ACOPP118.
- **Lexicographic and Bland rules** (Dantzig, Orden & Wolfe, Pacific J. Math. 5 (1955) 183-195; Bland,
  "New finite pivoting rules for the simplex method", Math. Oper. Res. 2 (1977) 103-107).
  - Mechanism: a deterministic tie-break on index. Guarantee: finite in exact arithmetic. Cost: none.
  - Fit: needs ties, and needs the multipliers driving the drop to be the problem's, which fails on a
    dependent working set. Notoriously slow (stalling) in practice.
- **Harris ratio test, bound flipping and long-step rules** (Harris, "Pivot selection methods of the
  Devex LP code", Math. Programming 5 (1973) 1-28; Maros, "A generalized dual phase-2 simplex
  algorithm", EJOR 149 (2003) 1-16; Koberstein, thesis, Paderborn 2005).
  - Mechanism: a two-pass test with relaxed bounds that picks the largest pivot. Long steps pass
    breakpoints of a piecewise-linear objective.
  - Guarantee: numerical stability of the pivot; no anti-cycling guarantee by itself.
  - Cost: O(n).
  - Fit: the walk's ratio test admits any |p_i| > kEngineDenomTol (absolute) at slack 0 as a blocker.
    A Harris-style pivot-size floor RELATIVE to ||p|| would have refused ACOPP118's 1e-8-sized re-entry
    rates. That is a symptom treatment; the root is in 5.2.
  - HiGHS's QP ratio test (MIT; `highs/qpsolver/ratiotest.cpp`, read, not copied) is a textbook test
    plus a two-pass Harris variant. Pass 1 runs on bounds relaxed by `ratiotest_d`; pass 2 picks the
    largest |direction component| among blockers within pass 1's step, ignoring components below
    `ratiotest_t`; the step is clamped at 0.
- **Pricing: Dantzig, partial, Devex, steepest edge** (Goldfarb & Reid, Math. Programming 12 (1977)
  361-371; Forrest & Goldfarb, Math. Programming 57 (1992) 341-374).
  - Mechanism: choose the drop by a scaled multiplier, so the predicted objective decrease per unit
    step is comparable across candidates.
  - Fit: steepest-edge-type scaling for a drop is the multiplier divided by the norm of the post-drop
    direction's leave rate. On a DEPENDENT member that norm is 0 and the candidate is excluded
    automatically. Implemented exactly, that is the dependency test. HiGHS's QP solver ships Dantzig,
    Devex and steepest-edge pricing (`pricing.hpp`, `devexpricing.hpp`, `steepestedgepricing.hpp`).
- **Basis-based working sets: QPOPT, SQOPT and LSSOL practice** (user guides and papers only: Gill,
  Murray & Saunders, SQOPT and SNOPT user guides; Gill, Murray, Saunders & Wright, "Inertia-controlling
  methods for general quadratic programming", SIAM Review 33 (1991) 1-36; Gill & Wong, "Methods for
  convex and general quadratic programming", Math. Prog. Comp. 7 (2015) 71-112).
  - Mechanism: the working set is LICQ by construction. In a reduced-gradient (SQOPT) form, the rows
    are carried by a nonsingular basis B, LU-factored with threshold pivoting, and a bound joins only
    by a basis exchange that keeps B nonsingular. A singular or ill-conditioned basis is repaired, by
    swapping in slacks, before any decision is read. Gill & Wong §3 states the dependent-blocker
    exchange hven already uses.
  - Guarantee: unique multipliers, so every drop of a wrong-signed multiplier gives a descent direction
    that leaves the constraint.
  - Cost: a sparse LU of B and its updates.
  - Fit: this is the property hven's walk lacks. It does not have to be bought with an LU basis
    (5.2).
- **qpOASES** (Ferreau, Kirches, Potschka, Bock & Diehl, Math. Prog. Comp. 6 (2014) 327-363; paper
  only, LGPL; Potschka et al., "Reliable solution of convex QPs with parametric active-set methods",
  2010 report).
  - Mechanism: a parametric homotopy; linear independence of the active set tested on every step;
    "flipping bounds" and a ramping strategy against degeneracy.
  - Fit: confirms that the independence test is part of the core loop, not a heuristic. Ramping is a
    Wolfe-type perturbation.
- **Multiple changes per iteration.**
  - Gradient projection with CG on the face: Moré & Toraldo, SIAM J. Optim. 1 (1991) 93-113; Calamai &
    Moré, Math. Programming 39 (1987) 93-116; Conn, Gould & Toint, SIAM J. Numer. Anal. 25 (1988)
    433-460. Guarantee: finite identification of the optimal face under strict complementarity.
  - Block pivoting / primal-dual active set: Júdice & Pires, Comput. Oper. Res. 21 (1994) 587-596;
    Kunisch & Rendl, SIAM J. Optim. 14 (2003) 35-52; Hintermüller, Ito & Kunisch, SIAM J. Optim. 13
    (2003) 865-888.
  - Mechanism: many bounds change per iteration (a projected search, or a full complementarity update).
  - Cost: GP needs cheap projections, which are trivial for bounds and a QP in themselves for
    equality rows plus bounds. PDAS solves one EQP per iteration but has no global guarantee for
    nonconvex or degenerate problems.
  - Fit: hven's SSN engine is the PDAS view. Here it solved 2 of 7 ACOPP118 QPs and none of the convex
    three (`runs/crawl10`). Part 1 shows the number of changes is not the binding constraint, so this
    is not first. Registered for STEENBRB-type marches (section 5.5).

## 4. What the design must achieve

From section 2:

- (R1) No cycle in floating point, by construction.
- (R2) No decision read off a non-unique multiplier: the working set is linearly independent, as an
  invariant that is actually checked, mandatory rows included.
- (R3) Decisions (drop sign, leave rate, dependency) resolved at a precision that sees the working
  set's smallest singular value. That is not the case at mu = 1e-8 when sigma^2 ~ 1e-9.
- (R4) Ties handled (STEENBRB).
- (R5) No new false optimum. kOptimal stays certified only by the existing classification and
  certificate.
- (R6) Per-minor cost unchanged in order: one factorization per working-set change on the eliminated
  path, or per pattern under the fixed-pattern work.

## 5. Design

### 5.1 D1: anti-cycling the walk can rely on (first; cheap; sound)

**Progress-keyed point memory.**

- Today `pt_clear` runs whenever the iterate moves.
- Change: it runs only when the move DECREASES the objective beyond its rounding floor,
  `f(x+) < f(x) - phi`, with `phi = c eps (|g'x| + |x'Hx| + ...)`, or the existing
  `kEngineDenomTol ||Hx + g|| ||dx||`.
- The decrease is read on iterates that meet their working rows within the structural margin.
- A move that does not decrease is a zero-motion event for the memory: its releases and re-entries
  count toward the zero-motion cap, and exemptions persist.

**Working-set history.**

- A hash map from working-set signature (the trace's 64-bit `ws_sig`, collision-checked against the
  stored set) to the lowest objective at which that working set was LEFT.
- Re-entering a working set at an objective not below that value by phi is a CYCLE EVENT.
- First event in a solve: arm the tie perturbation (QPD-P) and Bland's least-index rule for the drop.
- After a budget of cycle events (kCycleEvents, about 2), stop kIterationLimit at the best iterate,
  with the minor cap's status, point and multipliers, reached early, exactly as the stagnation reading
  does. The SQP already handles that status.

**Termination (floating point).**

- Between cycle events, every working set is entered at most once per strict objective level, and
  there are finitely many working sets.
- Zero-motion runs are bounded by the existing cap.
- Cycle events are budgeted.
- So the walk terminates within (#distinct working sets visited, each at a strictly lower f) +
  2(n + mi) zero-motion events per point + the budget, inside the minor cap.
- In Lean terms: one new constructor, a budgeted stop, and a measure (f, then the existing per-point
  count) that holds BY CONSTRUCTION, instead of by the premise "moving steps descend", which the walk
  violates.

**Soundness.** D1 certifies nothing. Its outcomes are the cap's honest status, or the ordinary walk
continuing on perturbed ties. No new false optimum (R5).

**Cost.** One objective evaluation per pass (a mat-vec; the trace seam already pays it) and a hash
lookup. No factorization.

**Expected yield (from the traces, inferred, to be measured).**

- ACOPP118: each capped QP enters its cycle by minor ~100-300. With detection within one period
  (9-90), the 7 QPs stop at about 200-400 minors each, not 4,710: about 30,000 of 33,922 minors gone.
  They remain kIterationLimit, as today, but with the best point rather than the cap's point.
- NET3: stops near minor 2,000 at the optimal objective (kIterationLimit), not 13,325.
- STEENBRB: unaffected (no cycle).
- The NLP-level effect has to be measured: the returned point changes from the cap's to the best one.

### 5.2 D2: the root cause, an exact independence invariant, then mu = 0 on independent sets

**Invariant.** The working set W (equality rows, working inequality rows, pins) is linearly independent
at every pass, CERTIFIED, not presumed.

**Enforcement at growth.** For a candidate pin j:

- Dependent iff e_j restricted to the free columns lies in the row space of A_W,F.
- The certificate: solve, on the pass's factor TAKEN AT mu = 0 (see below), `[H_F + delta I, A';
  A, 0] [u; v] = [e_j; 0]`. Then
  `u = Z (Z' (H_F + delta I) Z)^-1 Z' e_j` and `e_j' u >= ||Z' e_j||^2 / lambda_max`.
  - Dependent iff `Z' e_j = 0`.
  - Certified INDEPENDENT iff `e_j' u >= tau_ind / ||H_F + delta I||`, with tau_ind a
    numerical-rank policy, e.g. 1e-10 relative. The bound is metric-correct both ways, because the
    solve is exact (mu = 0).
  - Certified DEPENDENT iff the refined residual of `A' v = e_j` on the free columns is within its
    rounding floor (the existing R-E machinery). v is the exchange's coefficient vector (Gill & Wong
    2015, Result 3.4).
- In between, UNDECIDED: treated as DEPENDENT for admission. The safe direction: an undecided pin is
  exchanged by the existing ExchangePick, or passed over within its allowance, or the solve ends
  honestly. It is never admitted, which is where the walk's two failures today come from (grey "admits"
  on ACOPP118, undecidable "defers" on NET3).
- A candidate row works the same way, with a_j in place of e_j.

**Entry.** At solve start, and after the start repair, the seed working set is read for numerical rank
on the free columns once. Members on null directions are released (the existing rank repair's reading,
`ws_independence.h` / `rank_repair`, run exactly). A mandatory-row dependence (rows dependent among
themselves on the free set) that a pin did not cause is handled once per solve:

- consistent: the dependent rows are identified and carried with mu > 0 on that block only, or removed
  for the solve (presolve-style row reduction);
- inconsistent: the existing Farkas route.

**Why mu = 0 is then possible, and needed.**

- `dual_regularization` exists "so an over-determined working set stays solvable": it is the walk's
  tolerance of dependence.
- With the invariant, K is nonsingular at mu = 0 whenever the reduced Hessian is (inertia kOk), and
  the solves resolve sigma_min exactly to the factor's conditioning.
- Two decisions in the cycle are currently below mu's resolution (sigma^2 ~ 1.4e-9 < 1e-8): the
  multiplier sign and the leave rate.
- The terminal polish already factors at mu = 0 on the face, so the backend path exists.
- A factorization at mu = 0 that reports perturbed pivots (Pardiso's count, already read) is a
  non-certificate. That pass falls back to today's mu > 0 solve and makes no admission it cannot
  certify. No `iparm` change.

**Drops.** With W independent and multipliers solved at mu = 0, every multiplier is unique. A strictly
wrong-signed one (the existing opt_tol test) gives, in exact arithmetic, a direction with a positive
leave rate and slope -violation x leave rate < 0. As a cheap, provable guard: a drop whose next pass
reads `slope >= -phi` or `leave rate <= tau ||p||` is a numerical failure. It is undone, the member is
marked (as THE DECLINED RIDE marks today), and the event counts toward the zero-motion cap.

**Termination (exact arithmetic).** With W independent and the reduced Hessian PD on each face (the
inertia gate, unchanged), the walk is the textbook primal active-set method (Gill & Wong 2015 §3;
Nocedal & Wright, ch. 16.5):

- every moving step strictly decreases f;
- a working set cannot recur after a moving step;
- zero steps occur only at TIED vertices, where the point memory, the lexicographic tie-break (QPD R1)
  or the perturbation (QPD-P, D3) end them;
- so termination is finite.

In floating point, D1 guards it.

**Soundness (R5).** D2 certifies nothing new:

- an exchange or pass-over replaces an admission;
- mu = 0 multipliers are what the terminal polish and the certificate already read;
- the classification and the data half are unchanged.

The risk is the opposite one: more honest failures where an undecided candidate has no admissible
exchange. That is measured by the harness's failure column.

**Per-minor cost.** The dependency solve uses the pass's own factor (as today). With mu = 0 the factor
is the same pattern, so there is no extra factorization. The entry rank reading runs once per solve. A
pass whose mu = 0 factor is refused re-factors at mu > 0: one extra factorization on that pass only,
measured as a counter.

**Interaction with the fixed-pattern KKT work** (qp-la-cost §10, branch `qp-la-cost-fixed-pattern`):

- D2 removes the reason the trajectory depends on the elimination order: decisions on non-unique or
  under-resolved quantities. That is the precondition for the fixed-pattern change to be "factor
  differently, same walk".
- The two compose: fixed pattern means one analysis per working-row set; D2 means one certified
  factor at mu = 0 per pass.
- D2 should land first, or together with it. Otherwise the fixed-pattern change's effect will again
  be a trajectory lottery (ACOPP118 better, NET3 broken).

**Interaction with the feasibility phase** (qp-phase1, `walk_phase1.cpp`):

- Phase 1 runs on the same KKT, so it inherits the invariant. Its breakpoint members join through the
  same certified test.
- Its hand-off lands on a certified-independent working set.
- Phase 1 addresses the infeasible-START classes. D1 and D2 address the feasible-point crawl. They are
  independent and both needed (qp-phase1 §9 reached the same conclusion from the other side).

### 5.3 D3: ties (STEENBRB): QPD-P on

The lazy Wolfe perturbation (`degeneracy_perturbation`) is implemented, Lean-modelled and default
off. The QPD round's NLP-level gate could not detect an improvement (CLOSE-QPD-X). At QP level on these
crawlers it turns both STEENBRB failures into correct optima, changes nothing on ACOPP118, and ends NET3
kNumericalError (where cr is correct).

Ruling to take on the full harness (5.6), after D2: with W independent, NET3's undecidable loop is gone
and QPD-P sees only true ties.

### 5.4 Answering "(i), (ii) or (iii)"

- **(i)**, anti-degeneracy inside the one-change walk: YES, in the form of D1 (a cycle-proof memory)
  plus D3 (perturbation for real ties). EXPAND / Harris / Bland alone would not touch ACOPP118 (no ties).
- **(iii)**, exact equality steps: necessary, but as a CONSEQUENCE of D2 (mu = 0 on certified-independent
  sets). Alone, measured insufficient (2.4).
- **The root fix is neither (i) nor (iii) as posed:** it is the independence invariant, D2.
- **(ii)**, multi-change steps: NOT now. Part 1 shows the change count is not binding (2.7). Kept as a
  conditional step 4 (5.5).

### 5.5 Step 4 (conditional): gradient projection for bound-dominated marches

Only if, after D1-D3, the harness still shows marches like STEENBRB's (hundreds of changes, ties of
100+). Consider a projected-search identification step:

- in the free variables of the null space of the mandatory rows: a projected gradient on the box,
  with the projection as an EQP-free operation when the rows are absent (STEENBRB has me = 96, mi = 0,
  so the projection needs the rows);
- or a single SSN/PDAS iteration as an identification proposal, accepted only if f decreases (a
  safeguard), followed by the walk.

Cost: one EQP per proposal. Its guarantee rests on the walk that follows. Not designed further here.

### 5.6 Order, yield, and the measurement plan

| step | change | expected yield (inferred from Part 1) | judged by |
|---|---|---|---|
| 1 | D1 (progress-keyed memory, working-set history, budgeted cycle stop) | ACOPP118: about 30,000 fewer minors (7 capped QPs stop at about 200-400 each); NET3 restoration: 13,325 -> about 2,000 minors. Verdicts unchanged (kIterationLimit, honest). | crawlers' minors and factorizations; harness base rates unchanged in class (no new false optima, no new failures beyond capped -> early-stopped); NLP: TRAIN 547 movers; serial wall time on ACOPP118, ACOPR118, NET3, STEENBRB (one `box-lane --exclusive` hold per cell) |
| 2 | D2 (certified independence; mu = 0 on independent sets; drop guard) | ACOPP118's cycles removed at the source: dependent drops (82%) cannot occur. Expected: the 7 QPs solve in about 100-300 minors (the walk's own path) and the SQP's majors drop toward the fixed-pattern trajectory's 5. NET3's undecidable loop removed. | harness all three corpora: correct optima vs m8 base 2090 / 2531 / 68 (A default 2965, A sqp-qn 3560, MM 113), false optima vs 9 / 13 / 0 (must not rise), honest failures; `dep_*` counters (undecided exchanges, refused mu = 0 factors); crawlers; TRAIN 547; serial wall time as above |
| 3 | D3 (QPD-P default on), on top of 2 | STEENBRB-type marches certify (2 of 2 crawlers at QP level here) | harness as above; the QPD R1 bands as alternative arms |
| 4 | conditional GP / PDAS identification | only if marches remain | as above |

**Pre-registered checks for step 1:**

- ACOPP118: each of the 7 capped QPs stops at a cycle event (counter `cycle_events`) at no more than
  one period plus its entry minor.
- No QP of the three corpora changes class except capped -> early stop.
- Zero new FALSE_OPTIMAL.

**Pre-registered checks for step 2 (the decisive ones):**

- On ACOPP118's 7: `dep.py` reads zero dependent drops.
- `defic.py` reads deficiency 0 at every minor.
- No ascent on a moving step beyond phi.
- Correct optimum on at least the 2 that SSN solves.
- Corpus false optima not above base.

The harness tables, the crawlers' counters and the serial timings go into the note for the ruling.

## 6. Verified vs inferred

**Verified (run or read):**

- the cycles and their periods; the non-monotone objective; ties = 1 on ACOPP118;
- zero-motion classification; re-entry rates;
- rank 227/236 and the singular values at m5 cycle iterates;
- 82% / 78% dependent drops;
- deficiency onset by ordinary adds (m5);
- NET3's period-4 loop and its counters; STEENBRB's march and its tie counts;
- QPD arms inert on ACOPP118;
- harness classes for seven arms on the ten;
- active-set distances to the oracle optima;
- the start-face zero-curvature eigenvalue.

**Inferred:**

- that the fixed-pattern trajectory escaped by avoiding or rounding the dependent choices (no trace of
  it was taken);
- that cr m10's rank-independent drops sit on the sigma ~ 3.75e-5 direction;
- the angle invariance as the start face's flat direction;
- every yield in 5.6.

## 7. Not done; registered

- No implementation (per the brief). No serial timing taken: none was needed for the diagnosis, and
  counters are the currency.
- HiGHS QP iteration counts on the convex three: the script's capture did not run. Only status and
  objective were read.
- No fixed-pattern trace (the coordinator's item 2 is explained by mechanism, not by a trace of that
  trajectory).
- `dep.py` / `defic.py` ignore working inequality rows (complete on ACOPP118 and STEENBRB, approximate
  on NET3).
- **Trace-seam gap:** the deferred-add re-check removal pass records `QpWalkAction::kUnset` (2,958
  records on NET3), which the seam's contract calls a bug. A one-line fix, for the next seam change.
- ACOPR118 was not traced. Its LA profile (qp-la-cost) has the same latch-free eliminated-path shape;
  whether it is the same dependent-pin cycle is open.

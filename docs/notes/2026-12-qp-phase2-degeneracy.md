# The walk's crawl at feasible points: diagnosis and design (2026-12)

Branch `qp-degen` from m8 5aded0a55 (m8 0fb83b5e9 merged in). STATUS: diagnosis and design ruled; D1 implemented
and measured (section 8, which replaces the inferred D1 yields of 5.1 and 5.6); the NLP losses D1
exposed closed in two driver rounds on top of it (section 9; m8 adc90f02a merged); design D2 not
started. (Section 9's "round 2" and "round 3" are implementation rounds of this branch; code
comments label them "qp-degen D2" and "qp-degen D3". They are not the designs D2 and D3 of 5.2 and
5.3.)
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

## 8. D1 implemented and measured (qp-degen, 2026-12-10)

Code: `src/qp/walk/walk_engine.cpp` (`run()`: the level, the history hook after `price`, the
progress-keyed memory at every moving-step site, the budgeted stop; `drop_worst`: the least-index
drop), `walk_engine.h` (THE CYCLE-PROOF MEMORY, section 4; `kCycleObjectiveTol`,
`kCycleEventBudget`), `degeneracy_band.h` (`PerturbState` owns its exact rows and bounds, so QPD-P
can be armed on the walk's own effective problem mid-solve), `walk_trace.h` (`kDependencyRemoval`,
`kCycleStop`), `solver_counters.h` (`cycle_events`, `cycle_stops`, `point_memory_holds`). Tests:
`tests/qp/seam/test_qp_cycle_proof.cpp`, fixtures `tests/qp/fixtures/qp-degen/`. Scratch:
`$HVB_DATA/tmp/qp-degen/d1/` (scripts, `runs/qpdegen-*` harness passes, `sweep-*` TRAIN sweeps,
`timing/`, the variant sources `src-varA`, `src-varC`). Every run: `box-lane`, co-run one process
per physical core, `MKL_NUM_THREADS=1`, counters and statuses only, except section 8.6.

### 8.1 What runs (and where it departs from 5.1)

- **The level.** An iterate's level is `(rho, f)`: `rho` its row level (the largest equality-row
  residual, working-row residual, or violation of any other inequality row, in units of that row's
  `row_tolerance`; on its rows when `rho <= kInfeasibilityMarginFactor` = 10, THE EQUALITY DRIFT's
  structural margin) and `f` the objective, with rounding floor
  `phi = 1e-12 max(1, |g'x| + |x'Hx|/2)`. A level progresses over a reference when `rho` halved
  while off the rows (9.5: any fall beyond its rounding floor; and the history reads its levels
  under the working set they belong to, multiplier-free, at the feasibility floor), or `rho` did not rise (on the rows, or no higher than the reference's) and
  `f` fell by more than `phi`. On the rows this is 5.1's objective test. DEPARTURE 1: off the rows
  5.1 has no measure; the first build used "on the rows or nothing" and missed ACOPP118 m3 and m10,
  whose whole crawl sits 1.2e-5 off the equality rows, past 1x and inside 10x of `row_tolerance`
  (the 1x test saw them off the rows; the 10x margin with the row level catches them). Shifted
  inequality rows are in `rho` because without them the walk's feasibility progress on an
  infeasible QP read as a cycle (DEMBO7 sqp-qn m2, below).
- **Working-set history** as 5.1, keyed by two independent 64-bit signatures (a stand-in for the
  collision check against the stored set, which would cost O(n) memory per entry). DEPARTURE 2: a
  re-entry with no motion since the working set was last left is not an event (it is the point
  memory's, bounded by the cap): without this exclusion every zero-step drop/re-entry pair the
  memory already handles would be an event (simulated on the base traces: events at minors 55-280
  on all seven ACOPP118 QPs, from ordinary drop/re-add pairs).
- **The budget.** The solve's first event arms QPD-P and the least-index drop (the eligible
  candidate of smallest index, rows before bounds, replaces Dantzig's pick: Bland's choice, not just
  a tie-break) and restarts the history; `kCycleEventBudget` = 2 events with no progress of the best
  level between them end the walk `kIterationLimit` at the best iterate any pass started from (its
  working set and that pass's multipliers). The best is read at every pass: read only at
  working-set changes (the first build, `d1c`), NET3's optimum was never seen, because the pass that
  starts there follows a removal pass that undid the previous pass's add before any price, and the
  stop returned f = -302.5610052 instead of the optimum -302.5610336. DEPARTURE 3: "two events" became "two events with
  no progress of the best level between them, the second from the armed walk's own history"; the
  plain count ended walks the m8 walk solves (STEENBRC default m42: optimal in 1251 minors, stopped
  at 477; DEMBO7 sqp-qn m2: infeasibility certified in 15 minors, stopped at 13). Termination is
  unchanged in kind: a best-level progress chain is finite.
- **Progress-keyed point memory.** DEPARTURE 4 (the substantive one): 5.1's rule ("a move that does
  not decrease ... exemptions persist") was built as ruled (arm `d1a` below) and lost correct optima.
  What runs keeps only the memory's COUNT of releases and re-entries across non-progressing moving
  steps (so THE ZERO-MOTION CAP is per level, not per point) and clears the per-point marks
  (exemptions, the exchange restriction "not exchanged out by a step that does not move", the
  known-dependent mark) on every moving step, as m8 does. The measurement (A default, base arm):

  | arm | rule 1 | correct optima (m8 2090) | lost / gained | minors (m8 218,980) |
  |---|---|---|---|---|
  | d1a | as ruled: count and every mark persist | 2086 | 18 / 14 | 121,234 |
  | varA | count, released and exempt marks persist | 2083 | 10 / 3 | 125,865 |
  | varC | no rule 1 (m8's memory), history only | 2091 | 2 / 3 | 128,070 |
  | **d1c (landed)** | count persists, marks per point | **2093** | **1 / 4** | **128,979** |

  The losses under d1a are the persistent marks firing on non-cycling walks: kept exemptions end the
  walk at THE ZERO-MOTION EXHAUSTION TEST (CRESC50, DECONVC, MESH, five SPANHYD QPs), kept
  "entered here" marks and known-dependent marks leave a dependent blocker with no admissible
  exchange (`dep_blocker_terminations`: ACOPR57 x6, DALLASM, SPANHYD, YORKNET, traced in
  `d1/diag1/`). On MM the as-ruled arm lost 4 of 68 correct optima (on-arm 77 -> 71). With the
  history in place the persistent marks add no termination guarantee (8.1 termination), so the
  landed rule keeps only the count. Ruling requested on this departure.
- **Trace-seam gap fixed**: the dependency detector's removal pass records `kDependencyRemoval`
  (NET3: 2958 kUnset records before, 0 after).

### 8.2 Crawlers (QP level, base arm, the ten QPs of section 2)

| QP | status | minors | factorizations | cycle_events |
|---|---|---|---|---|
| ACOPP118 m3 | kIterationLimit -> kIterationLimit | 4710 -> 332 | 4617 -> 239 | 3 |
| ACOPP118 m5 | kIterationLimit -> kIterationLimit | 4710 -> 217 | 4622 -> 129 | 2 |
| ACOPP118 m7 | kIterationLimit -> kIterationLimit | 4710 -> 267 | 4627 -> 184 | 3 |
| ACOPP118 m8 | kIterationLimit -> kIterationLimit | 4710 -> 578 | 4663 -> 531 | 2 |
| ACOPP118 m9 | kIterationLimit -> kIterationLimit | 4710 -> 274 | 4654 -> 218 | 2 |
| ACOPP118 m10 | kIterationLimit -> kIterationLimit | 4710 -> 160 | 4652 -> 102 | 2 |
| ACOPP118 m11 | kIterationLimit -> kIterationLimit | 4710 -> 176 | 4654 -> 120 | 3 |
| NET3 rest m0 | kIterationLimit -> kIterationLimit | 13325 -> 1506 | 13198 -> 1379 | 2 |
| STEENBRB m4 | kNumericalError -> kNumericalError | 1212 -> 1212 | 1239 -> 1239 | 0 |
| STEENBRB m5 | kNumericalError -> kNumericalError | 919 -> 919 | 1120 -> 1120 | 0 |

All seven ACOPP118 QPs end at a cycle stop (32,970 -> 2,004 minors, -94%); NET3's loop ends at
1506 minors (f -302.5610052 against the optimum -302.5610336: the walk's best point on its rows
when the loop began, 9e-8 relative); STEENBRB is bit-identical (its march has no recurrence). The
walk-level `symbolic_analyses` is 1 (2 on NET3) before and after. Pre-registered check 1 (5.6:
"each stops at a cycle event at no more than one period plus its entry minor") holds in kind: the
stops fall at minors 160-578, inside 5.6's predicted 200-400 except m8 (578); the entry minor is
not separately measured. 5.6's "NET3 stops near minor 2000" was 1506.

### 8.3 QP oracle harness: class transitions, m8 0fb83b5e9 vs D1

Passes `runs/qpdegen-{Ad,Aq,B}-{before,d1c,d1d}` (before = this branch's merge base, identical code
to m8 0fb83b5e9; d1d = the committed code, d1c the same without the every-pass best reading of 8.1:
the two are identical QP by QP in class, status, minors and factorizations on all three corpora). **The before passes reproduce section 4's m8 base rates exactly**: base 2090 / 9 / 358,
2531 / 13 (+11 band) / 280, 68 / 0 / 45; on 2221 / 4 / 184, 2601 / 5 / 200, 77 / 0 / 36.

| corpus, arm | correct optima | FALSE OPT | correct infeas | FALSE INFEAS | honest failures (solvable) | changes in / out of correct | minors |
|---|---|---|---|---|---|---|---|
| A default, base | 2090 -> **2093** | 9 -> 9 | 501 -> 501 | 0 -> 0 | 358 -> 355 (268 -> 266) | +4 / -1 | 218,980 -> 128,979 |
| A sqp-qn, base | 2531 -> **2532** | 13 -> 13 | 724 -> 724 | 0 -> 0 | 280 -> 279 (213 -> 212) | +1 / 0 | 202,670 -> 79,476 |
| MM, base | 68 -> **67** | 0 -> 0 | 0 | 0 | 45 -> 46 (44 -> 44) | 0 / -1 | 85,405 -> 73,865 |
| A default, on | 2221 -> 2219 | 4 -> 4 | 547 -> 547 | 0 -> 0 | 184 -> 186 (158 -> 159) | +1 / -3 | 239,033 -> 147,616 |
| A sqp-qn, on | 2601 -> 2602 | 5 -> 5 | 742 -> 742 | 0 -> 0 | 200 -> 200 (158 -> 159) | +2 / -1, band -1 | 202,967 -> 98,210 |
| MM, on | 77 -> 75 | 0 -> 0 | 0 | 0 | 36 -> 38 (35 -> 36) | 0 / -2 | 127,217 -> 110,466 |

**No new false optimum and no new false infeasibility on any corpus or arm** (the FALSE_OPTIMAL and
FALSE_INFEASIBLE sets are unchanged QP by QP). Every QP that changes class (status, minors,
factorizations, D1 counters):

| corpus, arm | QP | before | after | why |
|---|---|---|---|---|
| Ad base | ACOPR118 m1 main (convex, optimal) | correct, 3008 minors | kIterationLimit at a cycle stop, 407 minors, 2 events | the m8 walk re-enters working sets at no lower level and leaves the near-cycle after ~3000 minors on below-resolution noise; D1 ends it. LOST. Also lost on the on-arm (2021 -> 1328 minors). |
| Ad base | BRITGAS m2 main (local) | kIterationLimit, 4500 | correct, 426, 1 event | the first event's least-index drop leaves the cycle |
| Ad base | BRITGAS m11 rung0 (unknown, KKT) | kIterationLimit, 7800 | correct, 1786, 1 event | same |
| Ad base | SPANHYD m17 rung0 (local) | kIterationLimit, 1290 | correct, 149, 1 event | same |
| Ad base | SPANHYD m41 main (local) | kNumericalError, 77 | correct, 93, 1 event | same |
| Aq base | YORKNET d1 m38 (convex, optimal) | kIterationLimit, 7680 | correct, 148, 1 event | same (also on the on-arm) |
| MM base | STADAT1 (truth unknown; judged KKT) | correct, 2609 | kIterationLimit at a cycle stop, 2053, 3 events | a near-cycle the m8 walk leaves late, as ACOPR118 m1. LOST. |
| Ad on | BRITGAS m22 main (unknown, KKT) | correct, 599 | kNumericalError (zero-motion exhaustion), 747, 1 event | the armed walk (least-index drop) takes another path that ends at the exhaustion test. LOST (option-on arm). |
| Ad on | MSS1 rest m8 (convex, optimal) | correct, 403 | cycle stop, 61, 2 events | an early re-entry at no lower level under exact face steps. LOST (option-on arm). |
| Aq on | ACOPR118 m150 (unknown, KKT) | kIterationLimit, 5300 | correct, 263, 1 event | the least-index drop leaves the cycle |
| Aq on | SAWPATH rest m2 (convex) | tolerance band, 902 | cycle stop, 803, 4 events | LOST (band answer, option-on arm) |
| Aq on | STEENBRD m178 (convex, optimal) | correct, 339 | kIterationLimit by the stagnation reading, 435, 1 event | the armed walk stagnates; LOST (option-on arm) |
| MM on | STADAT1, STADAT2 (STADAT2 convex optimal) | correct, 4920 / 4749 | kNumericalError 4364 / cycle stop 2087 | STADAT1: no event in the adopted walk's counters (the one-step fallback keeps only its own walk's), STADAT2 a late-escaping near-cycle. LOST (option-on arm). |

Net on the default path (base arm): +5 correct, -2 lost (ACOPR118 m1, STADAT1), no new false
verdict; pre-registered check 2 ("no QP changes class except capped -> early stop") does NOT hold
strictly: 2 QPs that the m8 walk solved after a long near-cycle are now ended by it, and 5 failures
are solved. Event-free QPs are bit-identical on the base arms of both A corpora (0 of the 82 status /
minor / factorization changes is on a QP without a cycle event); on MM two event-free failures
(Q25FV47, QSCFXM1) now end at the zero-motion cap (failure to failure, 14,090 -> 3,445 and
1,551 -> 1,233 minors): the per-level count. Total minors fall 41% / 61% / 14%.

### 8.4 NLP: TRAIN 547 (ainf-fix-v3b procedure), m8 0fb83b5e9 vs D1

`d1/sweep-before`, `d1/sweep-d1d` (lane source `ainf-fix-v2/lanesrc`, 141 TRAIN problems x 4
labels minus `deadline17.txt`, one lane co-run, 600 s per cell; every cell rc 0 in both).
`d1/tools/cmp_train.py`: **494 of 547 cells identical** (timing keys aside); 28 same status with
moved majors; 17 differ in other columns only; **8 status changes**:

| label | problem | status | majors | QP minors | cause |
|---|---|---|---|---|---|
| default | NET3 | optimal -> numerical_error | 13 -> 14 | 29,924 -> 18,087 | major 11's main QP (corpus `d0_m11_main`, feasible) was a kNumericalError dead end (62 minors) and is now a cycle stop, kIterationLimit (24 minors): the SQP accepts the capped step (f 5859390.13, infeasibility 1.1e-6) where m8 opened the elastic ladder and restoration at once. Major 12's QP is again a cycle stop (16 minors) and its step is rejected; major 13 opens the ladder (exhausted) and restoration, which converges (one major, 1002 minors) to a point at feasibility 5.1e-10 and f = 5859393.7023161, the m8 optimum's objective to 3e-13 relative. At major 14 the Lagrangian Hessian evaluated there is non-finite (`stop_reason=non_finite_iterate`, "non-finite Lagrangian Hessian entry at major 14"; stationarity and complementarity export NaN). NET3's pressure-drop element has second derivative ~ \|FLOW\|^(A0FLEX-2) = \|FLOW\|^-0.146, infinite at FLOW = 0, so the restoration exit very probably sits with a pipe flow exactly at 0 (inferred: the trace does not name the entry). LOST, at the right point, by a model singularity the SQP does not guard |
| sqp-ipm | NET3 | optimal -> numerical_error | 13 -> 14 | same | the same walk subproblems (identical rows) |
| sqp-ssn | NET3 | optimal -> numerical_error | 13 -> 14 | same | the same |
| sqp-qn | SAWPATH | optimal -> numerical_error | 36 -> 17 | 47,704 -> 8,476 | restoration major 1: m8's QP crawled to its 17,425-minor cap and the step was rejected; D1 stops it at a cycle after 149 minors and the step is accepted. The restoration then takes another path and ends kNumericalError (as m8's restoration also did, at major 74, f_rec 0.00938) at major 45 with f_rec 0.00703; the outer walk resumes there, major 16's QP and elastic rung escape, the ladder is exhausted and a second restoration is refused (`restoration_refused`, entry rule: the entry cap spent), so the solve ends numerical_error at f = 21863.87. m8 resumed from its restoration's point and converged (f = 750.459). LOST |
| sqp-qn | ACOPR57 | max_iter -> optimal | 300 -> 193 | 8,312 -> 1,410 | GAINED |
| sqp-qn | YORKNET | numerical_error -> optimal | 1 -> 152 | 19,108 -> 19,628 | GAINED |
| sqp-qn | ACOPR118 | stalled -> max_iter | 154 -> 300 | 32,959 -> 8,782 | failure to failure |
| sqp-ipm | YORKNET | numerical_error -> stalled | 102 -> 91 | 44,231 -> 21,411 | failure to failure |

Net: 2 problems lost (NET3 on three labels, SAWPATH sqp-qn), 2 gained (ACOPR57 and YORKNET
sqp-qn). Both losses are the SQP routing a cycle stop's `kIterationLimit` (a usable, judged step)
where m8's walk returned a dead end or a crawl that routed elsewhere; neither is a QP verdict that
became wrong. NET3 is lost at the optimum's point by a non-finite model Hessian there (an SQP
evaluation guard question, registered in 8.10); SAWPATH by a different restoration path ending
where the entry cap forbids a second restoration. ACOPP118 default keeps its optimum in 10 majors
instead of 14 (QP minors 33,922 -> 2,108). Solved (status optimal) 482 -> 480 of 547. Every D1 loss
cell reproduces alone, byte for byte (8.6).

Movers with the status unchanged (28): on the 21 solved cells, 14 take fewer majors and 7 more
(BRITGAS default/ipm/ssn, STEENBRB default/ssn, DEMBO7 ipm, STEENBRC ipm); the 7 failure-to-failure
cells (MSS1 x2, SPANHYD x3, YORKNET x2) all stop earlier. Three solved cells land on a different
local optimum: STEENBRD default and ssn 9074.194 -> 9030.082 (lower), STEENBRB ipm 9075.855 ->
9119.968 (higher). Over the 478 cells solved in both sweeps: majors 10,376 -> 10,299, QP minors
886,838 -> 721,994 (-19%).

### 8.5 NLP crawler cells (counters; `d1/sweep-before`, `d1/sweep-d1d`, `d1/crawl-d1d-cyc`)

`cycle_events` / `cycle_stops` are ledger sums over the primary engine's QP solves, from a scratch
copy of the lane patched to print them (`d1/lanesrc-cyc`, never committed; its rows are otherwise
identical to the unpatched sweep's). Symbolic analyses: the backend's (`backend_symbolic_analyses`).

| problem | label | status | majors | QP minors | factorizations | symbolic analyses | cycle events / stops |
|---|---|---|---|---|---|---|---|
| ACOPP118 | default | optimal -> optimal | 14 -> 10 | 33,922 -> 2,108 | 34,235 -> 2,719 | 4,221 -> 1,608 | 7 / 3 |
| ACOPR118 | default | optimal -> optimal | 22 -> 17 | 13,085 -> 14,468 | 14,874 -> 14,508 | 10,266 -> 10,676 | 2 / 1 |
| NET3 | default | optimal -> numerical_error | 13 -> 14 | 29,924 -> 18,087 | 30,607 -> 18,705 | 17,651 -> 17,715 | 9 / 3 |
| STEENBRB | default | optimal -> optimal | 81 -> 91 | 22,871 -> 23,520 | 29,827 -> 30,691 | 28,288 -> 28,940 | 4 / 0 |
| ACOPP118 | sqp-qn | optimal -> optimal | 119 -> 119 | 679 -> 679 | 106 -> 106 | 89 -> 89 | 0 / 0 |
| ACOPR118 | sqp-qn | stalled -> max_iter | 154 -> 300 | 32,959 -> 8,782 | 5,463 -> 3,553 | 227 -> 1,620 | 25 / 10 |
| NET3 | sqp-qn | numerical_error -> numerical_error | 4 -> 4 | 10,976 -> 10,973 | 10,929 -> 10,930 | 9,487 -> 9,492 | 1 / 0 |
| STEENBRB | sqp-qn | numerical_error -> numerical_error | 64 -> 64 | 17,418 -> 17,418 | 18,355 -> 18,355 | 17,345 -> 17,345 | 0 / 0 |

ACOPP118 default: the same optimum in 10 majors, QP minors -94%, factorizations -92%. ACOPR118
default reaches its optimum in fewer majors at slightly more minors (its QPs were not crawlers).
STEENBRB default takes another SQP path to the same optimum (+10 majors). NET3 is 8.4's loss.

### 8.6 Serial wall time and the losses re-run alone

One `box-lane --exclusive` hold per cell, `taskset -c 2`, `MKL_NUM_THREADS=1`, the d1/sweep lane
binaries, wall clock of the process (`d1/timing/results.txt`; AMD Ryzen 7 5800X3D, clang++ 22.1.8,
Release -O3, sequential MKL, 2026-12-10). Wall clock is a reading, not the currency (counters
are); a single timing per cell.

| cell | m8 base | D1 | note |
|---|---|---|---|
| default ACOPP118 | 28.60 s optimal | 7.04 s optimal | -75% |
| default ACOPR118 | 49.25 s optimal | 41.70 s optimal | -15% |
| default STEENBRB | 24.96 s optimal | 25.47 s optimal | +2%, another path to the same optimum (8.5) |
| default NET3 | 78.06 s optimal | 68.00 s numerical_error | loss, alone |
| sqp-ipm NET3 | 78.24 s optimal | 68.00 s numerical_error | loss, alone |
| sqp-ssn NET3 | 78.28 s optimal | 68.12 s numerical_error | loss, alone |
| sqp-qn SAWPATH | 166.51 s optimal | 95.96 s numerical_error | loss, alone |

The same procedure for the later rounds (section 9; `d2r/timing/results.txt`,
`d3/timing/results.txt`, 2026-12-10/11; `m8c` = m8 c28a08271, `d2f` = round 2 on it, `m8a` = m8
adc90f02a, `d3m` = the merge of m8a before round 3, `d3b` = round 3's driver change):

| cell | m8c | d2f | m8a | d3m | d3b |
|---|---|---|---|---|---|
| default NET3 | 78.88 s optimal | 68.70 s numerical_error | 115.31 s optimal | 87.75 s numerical_error | 93.58 s optimal |
| sqp-ipm NET3 | 77.99 s optimal | 68.44 s numerical_error | 114.94 s optimal | 87.68 s numerical_error | (TRAIN: optimal) |
| sqp-ssn NET3 | 78.15 s optimal | 68.62 s numerical_error | 115.41 s optimal | 88.08 s numerical_error | (TRAIN: optimal) |
| sqp-qn SAWPATH | 166.06 s optimal | 96.54 s numerical_error | 165.86 s optimal | 95.96 s numerical_error | 116.55 s optimal |
| sqp-qn ACOPR57 | 9.74 s max_iter | 1.92 s optimal | 9.73 s max_iter | 1.93 s optimal | (TRAIN: optimal) |
| sqp-qn YORKNET | 113.19 s numerical_error | 168.76 s optimal | 113.25 s numerical_error | 180.77 s optimal | (TRAIN: optimal) |

In the d2f column the ACOPR57 and YORKNET entries are serial holds of `d2m`, round 2's
measurement build, not of `d2f`. On the final head every loss of the TRAIN comparison was to be re-run alone;
there were none (9.4).

**The losses re-run alone.** All four D1 loss cells (NET3 default, sqp-ipm, sqp-ssn; SAWPATH sqp-qn)
were re-run alone under the serial rule and end numerical_error; each alone `.out` equals its
co-run row in every non-timing key (status, majors, minors, factorizations, objective, residuals),
as do the alone rows of ACOPP118 (both builds) and ACOPR118 (m8 base). The losses are therefore
confirmed, not co-run candidates. The m8 side of the four (optimal in the co-run, in section 4's
base and in `ainf-fix-v3b`) were re-run alone by `d1/timing2.sh` and are optimal (the m8 base
column above).

### 8.7 Tests

- New: `tests/qp/seam/test_qp_cycle_proof.cpp`. ACOPP118 m9 and m10 (a cycle detected and ended far
  inside the cap, an honest status, a cycle stop recorded as the last pass and leaving the point
  within 1e-4 of its rows; the exact route pinned on the reference build), NET3's restoration QP (no
  verdict the oracle contradicts, ended far inside its cap, every pass labelled), STEENBRB m5 (no
  cycle event on a march), a small degenerate vertex (certified, no event). FAILING FIRST: the same
  file against the merge base with the new counters read as 0 fails the three crawler tests on
  their minor bounds (4710 > 1500, 4710 > 1500, 13325 > 6000) and NET3 on 2958 unlabelled passes
  (`d1/failing_first_before.log`).
- Declared re-pin: `QpRdvRankRepair.SawpathQp1Border/Refactorize`, Debug only. Debug's two-pass cycle
  on SAWPATH qp1 was left by a stagnation drop; it is now a cycle event whose least-index drop leaves
  it first (one event, the same point f = -376.163994774, 44 minors). The assertion becomes
  `stagnation_drops + cycle_events >= 1`; YORKNET qp5 still takes the stagnation drop.
- `tests/qp/qpd_mutations.py`: three mutation texts follow `PerturbState`'s exact copies.
- Full ctest at the D1 code (on m8 0fb83b5e9): Release 4600 / 4600, Debug 4600 / 4600.
  After merging m8 605befac8 (farkas-unbounded, qp-terminal-cert): Release 4641 / 4641, Debug
  4641 / 4641; the crawler traces and `QpCycleProof` are identical to the pre-merge build.
- CI on 7e12b6a25 (PR #37, run 48570748273): linux-clang-release and windows-clang-release pass;
  macos-clang-release never ran (both attempts cancelled: "job was not acquired by Runner of type
  hosted", macOS arm64 capacity). No Accelerate evidence exists for D1 yet.

### 8.8 What the data says about D3 (QPD-P on by default; not in scope, not changed)

The `pt` arm on top of D1 (`runs/qpdegen-*-d1d`, arm pt, against D1's base arm): A default 2126
correct (+33), 9 false optima (= base), 4 tolerance-band answers (base 0); A sqp-qn 2551 (+19), 729
correct infeasibility verdicts (+5), 13 false optima (= base); MM 78 correct (+11), 0 false optima. D1 arming QPD-P at a
cycle event did not make the option's own false optima appear on the base arm (no class change into
FALSE_OPTIMAL anywhere). STEENBRB's two march QPs, which no D1 rule touches, are solved by `pt` at
QP level (section 2.3). The data continue to favour D3 as a separate round on the full SQP after D2;
the four band answers on A default are its cost to read.

### 8.9 Verified vs inferred (D1)

Verified by running: every number in 8.1-8.4 and 8.7 (harness passes, traces, sweeps, ctest);
the failing-first run; the before passes reproducing section 4's base rates; the variant arms
(d1a as ruled, varA, varC) on A default and A sqp-qn; the NET3 best-point bug and its fix (the
removal pass hid the optimum from a WS-change-only reading; the NET3 QP now returns f =
-302.5610336352, the oracle's optimum, d1c returned -302.5610051864); the causes named for the TRAIN
losses (trace diffs of the cells, the corpus QP at NET3 major 11). Inferred: that the late escapes
of ACOPR118 m1 and STADAT1 under m8 are below-resolution noise rather than structure (not traced
past the stop); that NET3's non-finite Hessian entry is a pipe flow at exactly 0 (the element's
formula makes it the only candidate seen; the entry was not read); that D2 removes the cycles' cause so the stop fires rarely (D2 not built).

### 8.10 Open, registered

- Ruling on DEPARTURE 4 (persistent marks) and DEPARTURE 3 (budget form).
- The SQP routes a cycle stop as any `kIterationLimit` (accepts a judged step, may retry with a
  doubled cap). The two TRAIN losses are this routing; whether a cycle stop should be routed like
  the stagnation stop (no retry) or like a dead end (elastic ladder) is an SQP question, not
  changed here (`sqp_solver.cpp` untouched).
- The Lean termination model (`proofs/lean/QpdProofs/Termination.lean`) is not updated: D1 adds a
  budgeted stop and a per-level count; the statement "moving steps descend" is still its premise.
- `cycle_events` was not folded into `SqpCounters` here; round 2 folded the three cycle-proof
  counters into `SqpCounters::qpd` (section 9.1). The NLP-level counts in 8.5 still come from the
  scratch lane patch (primary solves only, a lower bound).
- NET3's loss at a non-finite Lagrangian Hessian (8.4): superseded. Section 9 gives what it turned
  into after the m8 merge, and the fix.
- The cost of copying the caller's QP on every default-path walk solve (so QPD-P can be armed
  mid-solve): measured in round 2, negligible (9.3).
- The serial timings of 8.6: complete.
- macOS CI (8.7).

## 9. The NLP losses after D1: rounds 2 and 3 (2026-12-10/11)

D1 lost four solved TRAIN cells against its base (8.4): NET3 under default, sqp-ipm and sqp-ssn,
and SAWPATH under sqp-qn. It gained ACOPR57 and YORKNET under sqp-qn. Two driver rounds and one
merge of m8 later, the head loses none (9.4). The procedure is 8.4's, and every timing follows 8.6.

### 9.1 Round 2 (f851694bd, on m8 c28a08271)

- **The first-order test at a non-finite Hessian** (`SqpSolverImpl::hessian_free_certificate`;
  counters `hessian_free_kkt_tests`, `hessian_free_certifications`). Where only the Lagrangian
  Hessian is non-finite (a |t|^p term with 1 < p < 2 at t = 0, or an `eval_hess` that throws)
  and f, c, the gradient and the Jacobian are finite, prices are estimated by least squares
  without second derivatives. The convergence test measures them, and they end the solve kOptimal
  only when that test passes. They only propose; the test certifies.
  - It is correct and it stays. It does not certify NET3: at the restoration exit the objective
    matches the optimum's, but the least-squares prices leave stationarity at 4.9e-3, so the point
    is not a KKT point.
  - In round 2 the solve then died "non-finite Lagrangian Hessian entry at major 14". Four pipe
    flows sit at exactly 0, where H(FLOW, FLOW) ~ |FLOW|^-0.146 is infinite (`d2r/dbg/NET3.err`).
- **The cycle stop re-seats a perturbed best.** A best iterate swapped in at a cycle stop can
  carry QPD-P shifts that a later restore cleared. When the perturbation was ever armed, its pins
  are re-seated on the exact bounds.
- **The cycle-proof counters folded** into `SqpCounters::qpd` (`cycle_events`, `cycle_stops`,
  `point_memory_holds`).
- **Round 2's TRAIN reading against m8 c28a08271** (`d2r/cmp_train.txt`): the same four losses and
  two gains. One more different local optimum appeared: sqp-ipm STEENBRB at 9203.80 against
  9075.86, after 2 cycle stops (11 events) took it onto another QP path. It is gone at the final
  head (9.4).

### 9.2 The m8 merge (adc90f02a: the restoration-trigger change, the QP terminal-certificate contract)

- **The merge itself.** The conflicts were in `walk_engine.cpp`, the counters, the trace schema,
  the size and field-count pins, and the trace v1 golden. The golden was regenerated by its
  documented route; it differs from m8's only by the five keys of D1 and round 2.
- **How a cycle stop is labelled under the contract.** A cycle stop stays `kIterationLimit` and
  its certificate is never read. The walk reads its terminal certificate, and can return
  `kInexact`, only at the kOptimal exit site. The cycle stop leaves the loop before that site with
  the default `TerminalCertificate{}`. The driver's acceptance rule (`qp_inexact_acceptance.h`)
  applies to `kInexact` alone. m8 did not change how either the walk or the driver consumes
  `kIterationLimit`. So the walk's best iterate is never accepted as an inexact answer by
  accident.
- **The six movers re-run alone, merged tree (`d3m`) against m8a:** the picture is unchanged.
  NET3 default, sqp-ipm and sqp-ssn and SAWPATH sqp-qn go from optimal to numerical_error; ACOPR57
  sqp-qn goes from max_iter to optimal; YORKNET sqp-qn goes from numerical_error to optimal.
- **NET3's mechanism did change.**
  - The solve no longer dies at the non-finite Hessian. It meets it three times
    (`hessian_free_kkt_tests` 3, certifications 0) and rolls each step back
    (`nonfinite_step_rollbacks` 6, `nonfinite_subproblems` 0).
  - It goes on to major 54. There the main QP ends numerical_error through an E2 termination at an
    iterate that is feasible in the max-norm (9.35e-7 <= feas_tol) but not in l1 (2.8e-6).
  - The elastic ladder's first rung fails numerically too, so the ladder is exhausted with 0 rungs.
    G2 (no restoration for a solver failure at a feasible point;
    `2026-12-restoration-invariant.md`) then ends the solve "the QP subproblem failed and its retry
    budget was spent", with every retry rung unused.
- **SAWPATH sqp-qn keeps round 2's mechanism.** Restoration resumes at major 15. At major 16 the
  main QP and the first elastic rung both end kNumericalError, and the ladder is exhausted with 0
  rungs. A second restoration is refused by the entry rule (`restoration_entry_admissible`: no
  step has been accepted since the resume).

### 9.3 Round 3 (aafb11fdd): rungs before a terminal exit after an exhausted ladder

**Why the rungs did not run.** It was a scoping choice, not a guard. RF-1 design 4.3 made an
exhausted ladder a routed failure first (a rung left at the iterate before the refused nested
request) inside the restoration sub-driver only. In the main driver an exhausted ladder went
straight to restoration (KLV's trigger) or, since m8, to the G2 exit.

**The change.** The main driver now applies the same rule wherever the exit after an exhausted
ladder would end the solve:
- G2 applies, or
- the restoration entry rule would refuse the request, or
- restoration is not allowed.

A request restoration would service keeps its place. The other conditions of 4.3 are kept: the QP
is walk-owned, the solve is not on the curvature-switch run, the failures in a row are below the
cap, and the iterate is finite. The change is bounded by the four rungs (each used at most once
per iterate) and by `max_consecutive_qp_failures`. It is counted in `qp_retry_rung_*`
(`docs/counters.md`).

Prior art, from the restoration-invariant note's survey: at a QP failure at a feasible point,
shrink, then a terminal "cannot be improved" exit (IPOPT refuses restoration at an almost-feasible
point; Uno enters restoration only on an infeasible subproblem). G2 kept the terminal exit and
dropped the shrink after an exhausted ladder; round 3 restores it.

**Results.**
- Alone: NET3 default ends optimal at f = 5859393.70232 (m8: .70231) in 61 majors, after 3 cold
  rungs and 1 shrink rung. SAWPATH sqp-qn ends optimal at f = 750.458947, the same as m8.
- Tests: `SqpLadderSeam.D3AnExhaustedLadderAtAFeasiblePointTakesARungBeforeTheG2Exit` and
  `SqpLadderSeam.D3AnExhaustedLadderTakesARungOnlyWhereRestorationWouldBeRefused`. The second
  checks that with a cap of 0 a rung is taken, and that with a cap of 1 restoration is entered and
  no rung is taken. Both fail first without the main-driver extension (numerical_error, 0 rungs;
  `d3/logs/failing_first.log`).
- **Declared re-pins** (`tests/sqp/test_hs_sweeps.cpp`). HS15's warm chain at p = 1 is exactly
  this exit: an exhausted ladder at a feasible iterate. It now takes the rungs left there first,
  then ends with the same kNumericalError at the same stop.
  - `HsSweepCorpus.Corpus`: HS15 warm goes 21 / 28 -> 23 / 30 (full-step majors / majors);
    corpus minors go 3343 -> 3355 in Release and 3341 -> 3353 in Debug. Both measured.
  - `HsSweepCorpus.Hs15WarmKdOffWithTheFailedSubproblemStep`: held-off majors go 28 -> 30.
  - Nothing else in the corpus moves.
  - Off the reference build the D3 column is unobserved: there the corpus pin asserts only the
    invariant majors - full-step majors = 7 and records the route, and the HS15 test asserts only
    that the step arm equals the held-off arm. No macOS or Windows value is claimed.

**Substituted curvature, not built.** The ruling built for round 3 was this: at an iterate where
the Hessian is the only non-finite block and the Hessian-free test did not certify, build that one
subproblem with the last finite exact Hessian (or sigma I), with no radius growth on such a step
and a small cap on consecutive substitutions. Its premise, a solve that dies at the non-finite
Hessian, no longer holds on the merged tree (9.2), and no TRAIN cell motivates it now. It is
parked as future work. Prior art (read, not copied): Uno keeps the previous Hessian when an
evaluation fails; IPOPT aborts (INVALID_NUMBER_DETECTED).

**Copy cost (round 2's measurement, `d2r/copycost/results.txt`).** The default-path walk copies
the caller's QP so QPD-P can be armed mid-solve. Over 173 corpus QPs (A default, including
BIGBANK, n = 2230) the copies total 113.6 us against 28.8 s of solving, a ratio of 3.9e-6. The
largest single copy is 4.2 us; per QP the median copy/solve ratio is 1.5e-4 and the worst
1.8e-3. It is negligible.

### 9.4 Evidence on the final head (aafb11fdd + test re-pins) against m8 adc90f02a

- **ctest.** Full Release and Debug runs on aafb11fdd: 4690 / 4692 in both. The two failures are
  the HS15 pins above. After the re-pin, `HsSweepCorpus.*` passes 2 / 2 in Release and in Debug.
- **QP oracle harness, three corpora, both arms** (`d3/runs/qpdegen-*`). There are no false
  optima and no false infeasibility verdicts on either build, so none is new.

| corpus, arm | correct optima, m8a -> head | correct infeasible | class transitions | minors |
|---|---|---|---|---|
| A default, base | 2079 -> 2082 | 501 = | 4 failures solved, 1 lost (ACOPR118 m1, cycle stop) | 219,079 -> 128,994 (-41%) |
| A default, on | 2204 -> 2203 | 547 = | 2 solved, 3 lost (ACOPR118 m1, BRITGAS m22, MSS1 d1 m8) | 240,031 -> 148,631 (-38%) |
| A sqp-qn, base | 2524 -> 2525 | 724 = | 1 solved (YORKNET d1 m38) | 202,673 -> 79,479 (-61%) |
| A sqp-qn, on | 2597 -> 2598 | 742 = | 2 solved; STEENBRD m178 lost; SAWPATH d1 m2 tolerance_band -> honest failure | 203,098 -> 98,347 (-52%) |
| MM, base | 67 -> 66 | - | STADAT1 lost | 85,418 -> 73,878 (-14%) |
| MM, on | 76 -> 74 | - | STADAT1, STADAT2 lost | 127,230 -> 110,479 (-13%) |

  Every QP lost ends at an honest status (`iteration_limit`, or `numerical_error` for BRITGAS m22
  and STADAT1 on), never at a wrong answer.
- **TRAIN 547** (co-run, `d3/cmp_train.txt`): 488 cells identical, 6 status changes, 35 with the
  same status and moved majors. Solved: m8a 487, head 489. By label, default 126 = 126, sqp-qn
  114 -> 116, sqp-ssn 123 = 123, sqp-ipm 124 = 124.
  - Gains: sqp-qn ACOPR57 (max_iter -> optimal) and sqp-qn YORKNET (numerical_error -> optimal).
  - Failure-to-failure movers: sqp-ipm YORKNET (numerical_error -> stalled), sqp-qn ACOPR118
    (stalled -> max_iter), sqp-qn NET3 (numerical_error -> max_iter), sqp-ssn YORKNET (max_iter ->
    numerical_error).
  - Losses: none (`d3/losses.txt` is empty, so there was nothing to re-run alone). NET3 under
    default, sqp-ipm and sqp-ssn and SAWPATH under sqp-qn are optimal.
- **Different local optima.** Four cells are optimal on both builds at a different objective, each
  LOWER on the head. Each had cycle events, and with them the QPD-P perturbation and the
  least-index rule, but no cycle stop.

| cell | m8a | head | cycle events / stops | perturbation activations |
|---|---|---|---|---|
| default STEENBRD | 9074.19427 | 9030.08187 | 5 / 0 | 392 |
| sqp-ssn STEENBRD | 9074.19427 | 9030.08187 | 5 / 0 | 392 |
| default STEENBRE | 27464.97096 | 27459.16331 | 2 / 0 | 166 |
| sqp-ssn STEENBRE | 27464.97099 | 27459.16335 | 2 / 0 | 166 |

  Round 2's worse optimum on sqp-ipm STEENBRB (9.1) is gone: the head reaches 9075.855375534 like
  m8, with 4 cycle events and no stop.
- **Verified vs inferred.** Everything above was run. Inferred: that HS15's two extra majors are
  rungs (the change between the green merged tree and the head is this one rule, and the corpus
  control holds, but the rung counters were not read per cell); and that off-reference builds
  move the same way (not observed).

### 9.5 The review fix round (PR #37 review, 2026-12-11)

An independent review found no blocker and five should-fix items. Scratch:
`$HVB_DATA/tmp/qp-degen/d4/`.

**Finding 1: the history compared levels that were not the same function.** The level stored for
a working set was read under the CURRENT working set (the one entered), and a QPD-P activation
moved the walk's rows and bounds without touching the history. What runs now
(`detail::CycleHistory`, `walk_engine.h` section 4):

- **Invariant (i): one function per working set.** A working set's leave level and its re-entry
  level are both L(x, S) = (rho(x, S), f(x)): its working rows count their absolute residual, every
  other inequality row its violation, each in units of `feasibility_tol x row_scale`. No pass's
  multipliers enter it. S is recorded as left at the lower of L at the point where the walk first
  runs on another set (S was left there after an add) and the lowest L(., S) a pass started from
  while S was current (S was left there by a drop; the step then ran on the smaller set, off S's
  dropped row, so the leave point alone would hide a drop cycle).
- **Invariant (ii): one data epoch.** A QPD-P activation clears the history (levels on different
  data are not comparable); the restore sites already restarted it.
- **The progress order off the rows.** Any fall of rho beyond `kCycleObjectiveTol` relative is
  progress there, whatever f does (the halving rule of 8.1 is gone).

**What the trace said about ACOPR118 m1** (default major 1, convex, optimal -2399.0337851; the
reviewer's evidence, `d4/tap/`). Before the fix, at every leave the level read under the set left
equalled the level read under the current set bit for bit (the deciding row was a non-working
violated row, 6e8 row tolerances off), and the perturbation-activation count was the same at leave
and re-entry for both events. Neither reviewed mechanism caused its stop. The cause was the
progress order: a feasibility phase whose row level falls by parts in 1e8 per step while f rises
(636817861.94 -> 636817846.82, f +8e-4) is no progress under the halving rule, and two such
re-entries stopped the walk at 407 minors. Now it is optimal in 3008 minors (2021 on the option-on
arm), as on m8, with no event.

**Why the tolerance is the FLOOR, not the cap** (ruling on the first chain's STOP). The first build
took each row's tolerance at the largest value `row_tolerance` can grant (the footprint at its
1e-6 cap). The chain lost NET3 (default, sqp-ipm, sqp-ssn) and SAWPATH sqp-qn against m8. A
bisect (one change reverted at a time, then pairs, on lane binaries alone and on the dumped QPs)
found the owner: invariant (i)'s two parts together, the leave level under the set left and the
cap. NET3 default major 42's main QP (dumped on that head, fixture `Ad_NET3_m42_main.txt`) crosses a
near-feasible stretch, rows about 6e-8 x row scale off, trading objective for rows. At the cap those
points read as ON the rows, where only f is compared: a working set re-entered with its rows 8%
lower and f 1.2e-2 higher was a cycle event. QPD-P was armed, the infeasibility certificate was
reached on perturbed data and dropped, and the walk ended kNumericalError after 98 minors, where
d3f returns the verified kInfeasible after 94; the SQP then took the failed subproblem's step
instead of the elastic tier and ended at the 300-major cap (81 main + 219 restoration majors).
With findings 2-4 kept and the detector reverted, both cells match d3f exactly (61 and 52
majors, the same objectives), so findings 2-4 are inert there. At the floor, genuine row progress
off the rows is progress: the major-42 QP returns kInfeasible after 94 minors with no event,
ACOPR118 m1 stays solved, and the seven ACOPP118 cap-runners still stop early (QP level).

Not taken (recorded): (c) only above a feasibility margin plus a cap on tiny-progress re-entries
(it would not have touched the major-42 loss, which is on the rows); reverting invariant (i)
(leaves the reviewed mismatch); storing each entry's multipliers (O(m) memory per entry).

**Termination with the floor.** Each progress strictly lowers (max(rho, 10), f) lexicographically,
so no progress chain returns to a level it left. Within one data epoch and between restarts a
working set is re-entered after motion only at a level that progresses over the lowest it was left
at, and there are finitely many working sets; motion-free runs are bounded by the zero-motion cap;
cycle events are budgeted between progresses of the best level. A solve has at most 2 + mi + 2n
epochs: an arming, one per member relaxed (each at most once), and a restore, which disables
activation for the rest of the solve. The tolerance's value does not enter the argument (any fixed
positive function of (x, S) gives a strict order); a zero `feasibility_tol` reads a met row as 0.

**Finding 2: the exit re-price.** A kIterationLimit exit whose QPD-P pins were re-seated on the
exact data (a cycle stop's best iterate, or any exit with a shift in force) moved x after its pass
priced it. Every pinned column's z is now re-priced at the exported x by the terminal certificate's
step 0. Row prices are the best pass's own, as on every kIterationLimit exit (the multipliers the
last pass priced; re-solving them is a factorization). Test on NET3 major 11 (a cycle stop after 2
activations): before the fix z missed the re-priced value by up to 5e4 x the rounding floor.

**Finding 3.** The one-step fallback sums every QPD counter of the walk not kept (fixtures SPANHYD
m43, adopted, and CRESC50 m207, kept). **Finding 4.** The rung-first exit after an exhausted ladder
is counted (`qp_maxiter_exits` / `qp_numerical_exits`) and traced (`subproblem_failure`) like
every other failed subproblem. **Nit.** `docs/counters.md`: QpdCounters 17 fields, SqpCounters
2256 bytes (measured).

**Tests made portable** (CI on 636d79f22 failed off this box). ACOPP118 m9/m10 are certified
optimal on macOS (2 minors) and m10 on the Linux runner (56): the cycle tests accept any honest
outcome with no false verdict and pin exact counts on the reference build in Release only. The
fallback-sum test's premise is Release-only (Debug certifies SPANHYD's primary, so no fallback
runs); the sum invariant holds on every build. `QpE2WorkingSet...SteenbrbRestorationQp3` (green on
m8's CI) ended kInexact (second_order_unverified) on the Linux runner on this branch: the
cycle-proof memory's walk reaches the untrusted nonconvex face there (here it ends kOptimal). It
takes qp5/qp6's treatment: certified kOptimal or kInexact for an unverified second order on every
backend, kOptimal pinned on the reference route.

**Open (registered, not fixed).** At the major-42 QP the cap variant reached the infeasibility
certificate on PERTURBED data, restored the exact data, resumed and ended kNumericalError: a
certificate reached under perturbation is dropped rather than re-verified on the exact data. The
floor removes that trigger at this QP, but the path remains wherever a cycle event (or the option)
arms QPD-P before a certificate is reached. Re-verifying the certificate on the exact data at the
restore is the candidate. Also open: the remaining QP-level losses (BRITGAS m22, MSS1 d1 m8,
STEENBRD m178, STADAT1/2) are re-entries ON the rows at a higher objective (real ascents; MSS1's
at f ~ 1e-10 next to an optimum of -3.5e-12, where the 1e-12 objective floor may be too tight).

**Evidence on the final head (889d00869) against m8 adc90f02a (m8a) and the previous head (d3f).**
`d4/chain2.log`; procedure as 9.4 (box lanes, co-run statuses and counters, losses alone).

- **ctest.** Release 4699 / 4699, Debug 4699 / 4699 (`d4/logs/ct-{Release,Debug}-2.log`).
- **QP oracle harness** (`d4/runs/qpdegen-*-d4g`, `d4/cmp_harness_d4g.txt`). No FALSE_OPTIMAL and
  no FALSE_INFEASIBLE on any corpus or arm, on any of the three builds.

| corpus, arm | correct optima m8a / d3f / head | minors m8a -> head |
|---|---|---|
| A default, base | 2079 / 2082 / 2081 | 219,079 -> 133,628 (-39%) |
| A default, on | 2204 / 2203 / 2204 | 240,031 -> 150,019 (-38%) |
| A sqp-qn, base | 2524 / 2525 / 2525 | 202,673 -> 81,599 (-60%) |
| A sqp-qn, on | 2597 / 2598 / 2598 | 203,098 -> 98,956 (-51%) |
| MM, base | 67 / 66 / 66 | 85,418 -> 73,901 (-13%) |
| MM, on | 76 / 74 / 74 | 127,230 -> 112,854 (-11%) |

  Class changes against m8a: A default base +3 / -1 (BRITGAS m2, BRITGAS m11 rung0 and SPANHYD m17
  rung0 solved; BRITGAS m27 main lost, kIterationLimit after 386 minors); A default on +2 / -2
  (BRITGAS m2, SPANHYD m69 solved; BRITGAS m22 and MSS1 d1 m8 lost); A sqp-qn base +1 (YORKNET d1
  m38); A sqp-qn on +2 / -1 (ACOPR118 m150, YORKNET d1 m38 solved; STEENBRD m178 lost); MM base -1
  (STADAT1), MM on -2 (STADAT1, STADAT2). Against d3f: ACOPR118 m1 recovered on both A default arms;
  SPANHYD m69 (on) solved; BRITGAS m27 (base) and SPANHYD m41 (both arms; m8a fails it on both, so it
  is not a loss against m8) lost; SAWPATH d1 m2 (A sqp-qn, on) goes from a failure to the tolerance-band answer m8a
  also returns (optimal after 902 minors, objective gap 9.1e-6 relative; the same row on m8a).
  Every QP lost ends at an honest status (kIterationLimit, kNumericalError or kInexact).
- **TRAIN 547** (`d4/sweep-d4g`, `d4/cmp_train_m8a_d4g.txt`): 488 cells identical to m8a, 6 status
  changes, no solved cell lost (`d4/losses_d4g.txt` is empty: nothing to re-run alone). Solved: m8a
  487, head 489. Gained: sqp-qn ACOPR57 (max_iter -> optimal) and sqp-qn YORKNET (numerical_error ->
  optimal). Failure to failure: default YORKNET (numerical_error -> max_iter), sqp-qn ACOPR118
  (stalled -> max_iter), sqp-qn NET3 (numerical_error -> max_iter), sqp-ssn YORKNET (max_iter ->
  numerical_error). NET3 under default, sqp-ipm and sqp-ssn (61 majors, f = 5859393.70232) and
  SAWPATH sqp-qn are optimal. Against d3f: 324 identical, 2 status changes (default YORKNET
  numerical_error -> max_iter, sqp-ipm YORKNET stalled -> numerical_error), both failure to failure.
- **The first chain** (e117ecbca, the cap tolerance; `d4/chain.log`) lost NET3 x3 and SAWPATH sqp-qn,
  confirmed alone; the bisect and the floor above closed both.
- **Verified vs inferred.** Everything above was run. Inferred: what moves `QpE2WorkingSet...Qp3`
  on the Linux runner (not observable here, where it ends kOptimal); and that off-reference builds
  move as this one does.

## 10. D2 spike (stage 1, 2026-12-11)

Branch `qp-indep` from m8 4e4100ac7. A throwaway, environment-gated prototype
(`HVEN_QPINDEP`; `qp_indep_spike.h` lists the modes and the log format). Unset, the walk runs the
production code. Scratch: `$HVB_DATA/tmp/qp-indep/` (`runs/<tag>/<qp>/<arm>/`, `tools/`,
`qpset.txt`). No TRAIN run and no corpus pass (10.6 says why).

### 10.1 The answer

**D2 as written in 5.2 does not work on this backend, but its diagnosis holds.**

- **The diagnosis holds (Q1).** On the m8 trajectory the add site admits pins that are EXACTLY
  dependent in the metric-free sense: 456 of 6,651 admissions on the 21 QPs. 421 of them are on
  ACOPP118, where they are 30-50% of each QP's admissions. Every rise in the working set's dense
  deficiency follows such an admission, or an exchange that kept the set dependent.
- **The ACOPP118 cure is the bound-ELIMINATED path, not D2.** The control arm `elim` forces that
  path and changes nothing else. It solves all seven ACOPP118 cap-runners to the oracle's optimum
  on both arms (9-102 minors; m8: 7 of 7 fail). On that path the add site never admits a dependent
  pin: the metric-free gate (`orc`) never fires, and its trajectory is `elim`'s, digit for digit.
  The dependent admissions are a Schur-border artefact, the swamped-C class of the E2 header.
- **The mu = 0 machinery 5.2 relies on fails on Pardiso as configured (Q3).**
  - Pardiso statically perturbs the zero (2,2) block, so the mu = 0 factor reports PERTURBED PIVOTS
    on essentially every pass. That includes full-rank sets: ACOPP118 m5's seed has rank 236 of 236
    and 130 perturbed pivots.
  - So the strict rule ("a perturbed pivot is a non-certificate") falls back on about 100% of
    passes. Its arm (`strict`) ends every QP of the set kNumericalError within 2-21 minors.
  - Relaxed (inertia COUNTS plus the EQP residual check, else the mu > 0 factor's verdict), the
    refined mu = 0 solve often does not converge for a candidate right-hand side (residual
    1e-4..1e16). The exact test then reads UNDECIDED for candidates the dense oracle calls
    independent, and those are refused.
- **The metric problem is real.** The H-metric Schur pivot certified a row with metric-free
  distance 2.3e-8 (NET3 m42). This agrees with prior art: qpOASES and HiGHS test Z'a on the
  constraint geometry, not in the H metric.

**Net, on the 16 corpus QPs x 2 arms (oracle-judged; 0 false optima, 0 false infeasible on every
arm):**

| arm | correct optima |
|---|---|
| m8 | 6 |
| `elim` | 19 |
| `orc` (metric-free gate on the eliminated path) | 19 |
| `on` (the 5.2 prototype) | 16 |

`on` turns many m8 successes into honest kNumericalError ends (10.3).

### 10.2 What the prototype does (modes)

- `shadow`: the m8 trajectory, verified identical on 42 of 42 (QP, arm) results. At the add site
  every candidate is also read by:
  - the exact test (5.2) on a local mu = 0 factor; and
  - a DENSE ORACLE: the working rows over their 2-norms, restricted to the free columns, SVD rank at
    1e-9 relative, and the candidate's distance d from their row space. The classes are D (d <= 1e-9),
    N (1e-9 < d < 1e-6) and I (d >= 1e-6).
- `elim`: the eliminated path on every pass; nothing else changes.
- `on`: the eliminated path. Each pass is factored at mu = 0. When that factor is refused, one rank
  reading (`rank_repair`) is taken, then the pass falls back to mu > 0.
  - On a certified pass, a candidate the production test does not decide dependent is admitted only
    on an exact 'I'. A 'D' goes to the exchange path with the exact coefficients. A 'U' is refused
    (pass-over, then the refused-blocker exchange, then an honest end).
  - Uncertified passes keep the production rule.
  - Exact test: refined (up to 5 steps) solve of `[H_F+dI, A_W'; A_W, 0][u; v] = [a; 0]` on the
    mu = 0 factor; `shat = a'u ||H_F+dI||_inf / ||a||^2` (scaled as qpOASES scales its test);
    'D' iff rho + floor + band <= 1e-6; 'I' iff shat >= 1e-10, residual <= 1e-6 and
    rho - band > 1e-6; the band is sqrt(dim) x the refined residual.
- `strict`: `on`, with a perturbed pivot refusing the pass (5.2 as written).
- `orc`: the invariant decided by the dense oracle (metric-free), with production solves on the
  eliminated path. This measures the invariant itself; it is not a design.

### 10.3 Measurements (QP set: ACOPP118 m3/5/7/8/9/10/11, NET3 m11 / m42 / d1 m0, BRITGAS m22/m27, MSS1 d1 m8 x2, STEENBRD m178, STADAT1/2, SAWPATH d1 m2, YORKNET qp5/qp26, ACOPR118 m1; arms base and on)

**Q1, admissions on the m8 path (`shadow3O`, base arm).**

The table counts the candidates the production test lets in (A admitted, S stall-admitted, U
deferred). It gives the dense class of each, and the mu = 0 exact test's verdict (Uf: the local
mu = 0 factor was refused).

| QP | admitted | oracle D | oracle N | exact I / D / Uf / U |
|---|---|---|---|---|
| ACOPP118 m3 | 80 | 29 | 0 | 18 / 1 / 61 / 0 |
| m5 | 125 | 77 | 1 | 12 / 0 / 113 / 0 |
| m7 | 157 | 89 | 2 | 18 / 1 / 138 / 0 |
| m8 | 292 | 129 | 4 | 31 / 0 / 261 / 0 |
| m9 | 102 | 38 | 9 | 31 / 0 / 71 / 0 |
| m10 | 84 | 27 | 0 | 42 / 1 / 41 / 0 |
| m11 | 98 | 32 | 2 | 42 / 1 / 55 / 0 |
| NET3 m11 / m42 / d1 m0 | 5 / 13 / 955 | 0 / 1 / 0 | 5 / 2 / 0 | - |
| STEENBRD m178 | 31 | 30 | 0 | 0 / 1 / 30 / 0 |
| SAWPATH d1 m2 | 114 | 1 | 9 | 52 / 0 / 44 / 18 |
| BRITGAS m27, MSS1 d1 m8a | 90, 47 | 1, 2 | 0 | - |
| the other 8 | 5,520 | 0 | 0 | - |

- Every deficiency RISE on ACOPP118 (31-131 per QP) follows an admission the oracle calls D, or a
  dependent verdict whose exchange or pass-over kept the set dependent (`tools/defic_src.py`).
- The other direction, a production "dependent" verdict on a candidate the oracle calls I, is the
  larger error on ACOPR118 m1 (1,904 of 2,933) and YORKNET qp5 (293 of 418).
- On the m8 path the mu = 0 exact test is mostly UNDECIDED, because the working set is already
  dependent. That is by design: it cannot certify on a dependent set.

**Q2, status / minors / cycle events, base arm (on arm in `tools/summ.py` output).**

| QP | m8 | elim | on | orc |
|---|---|---|---|---|
| ACOPP118 x7 | ITL 164-603, 2-4 events | OPT 18-102 | OPT 2-51 | OPT 18-102 |
| NET3 m11 | ITL 28 | ITL 28 | OPT 2 | NUM 4 |
| NET3 m42 | INF 94 | INF 94 | NUM 31 | NUM 66 |
| NET3 d1 m0 | ITL 1506 | ITL 1506 | NUM 399 | **OPT 1493** |
| BRITGAS m27 | ITL 386 | ITL 386 | NUM 198 | ITL 614 |
| MSS1 d1 m8a | NUM 345 | NUM 345 | NUM 17 | NUM 200 |
| STEENBRD m178 | ITL 204 | ITL 204 | ITL 52 | ITL 4740 (8,617 exchanges) |
| STADAT2 | OPT 2506 | ITL 6413 | NUM 1967 | ITL 6413 |
| YORKNET qp26 | INX 23 | INX 23 | NUM 14 | INX 11 |
| ACOPR118 m1 | OPT 3008 | OPT 3008 | NUM 158 | OPT 3008 |

- Ordinary solves under `on`: the seven ACOPP118 QPs (also solved by `elim`) and NET3 m11 base.
- Worse under `on`: NET3 m42 and d1 m0, BRITGAS m27 (on arm), MSS1 d1 m8a (on arm), SAWPATH (on
  arm), STADAT2, YORKNET qp26 and ACOPR118 m1. All end kNumericalError. The causes:
  1. A refused undecided candidate with no admissible exchange: MSS1 d1 m8b (rho 3.9e-6, shat
     1.6e-11), STADAT, NET3 d1 m0 (21,250 "S U I" readings: the oracle says independent, but the
     mu = 0 solve did not converge).
  2. A set the H-metric test certified that is metric-free near-singular (NET3 m42: smin 7.8e-9
     relative at the end).
  3. Mandatory-row dependence. ACOPR118 m1 runs with a dependent working set on 2,336 of 2,791
     passes in EVERY mode, and the rank reading finds no optional member to release (kFullRank or
     kStuck, 29 readings). This is 5.2's mandatory-row case, and it is real.
- `elim` loses STADAT2 (OPT -> ITL): the trajectory lottery of 2.6, on the other side.

**Q3, the fallback rate and the cost.**

- Perturbed pivots > 0 on almost every mu = 0 factorization: 5,789 of 5,872 first attempts on the
  base arm, and 16,516 of 16,783 on both arms. Strict 5.2 therefore refuses essentially every pass.
- Relaxed certification: ACOPP118 93-100%, NET3 100%, STADAT 62-66%, YORKNET qp5 59%, ACOPR118 82%,
  BRITGAS 0-6%.
- The inertia re-read (one extra factorization at mu > 0) ran on 180 of 399 NET3 d1 m0 passes and
  on about 1,000 of 1,968 STADAT passes.
- The exact test costs 2.0-5.7 backend solves per candidate. A pass whose mu = 0 factor is refused
  costs 1-2 extra factorizations (the refused one, the inertia re-read) on top of the fallback.
- The drop guard (5.2), measured, not enforced: drops followed by a non-descent or non-leaving
  step occurred on certified passes too (ACOPP118 m5: 5 of 16), so the guard would fire.

**Q4, gray rows.** On this set m8 has 3 gray terminal readings: NET3 m11 base, NET3 m42 both
arms (`gate_row_gray`), and YORKNET qp26 kInexact. Under `on`, NET3 m11 base becomes a certified
kOptimal (gray 0); the others become kNumericalError. The 156-of-219 TRAIN hypothesis is not
testable on this set.

### 10.4 What must change in the design

1. **Decide independence metric-free, on the constraint geometry, not through the KKT factor.**
   - The candidate test should read Z'a: a rank-revealing factorization of the working rows on the
     free columns, as qpOASES's TQ and HiGHS's basis factor do.
   - That factorization is updated per add and drop. The rank repair's Gram reading is the existing
     non-incremental version.
   - The KKT solve's H-metric pivot is a conditioning statement, not an independence certificate.
2. **Use the eliminated path as the default for the independence test, at least.** On ACOPP118 the
   dependent admissions are a border-path artefact.
   - Cheapest production candidate: on the border path, re-read an admitted candidate on the
     eliminated factor when the Schur test is grey. Or retreat earlier (the existing border retreat
     fires only at a dead end).
   - The `elim` arm's TRAIN and corpus effect is unmeasured, and its one loss here (STADAT2) shows
     it is not free.
3. **Do not equate a perturbed pivot with dependence.** For mu = 0 solves, exactness must come from
   refinement against a regularized factor, with an iteration cap and a backward-error gate, or from
   a factorization that does not statically pivot (an `iparm` question; not touched here). "mu = 0
   on certified sets" stays a goal, but the certificate is the refined residual, not the pivot
   count.
4. **Undecided => refused needs an exit.** Prior art agrees that undecided means dependent
   (qpOASES; HiGHS stops). But the refused-blocker path then ends the solve too often. DAQP's
   "implied, drop it" test and an exchange guarded by the qpOASES-style epsDen / maxDualJump on the
   coefficients are the candidates.
5. **Mandatory-row dependence needs its own once-per-solve treatment** (presolve-style removal of
   consistent dependent equality rows). ACOPR118 m1 shows it is not hypothetical.

### 10.5 What production would touch

- `ws_independence.{h,cpp}`: a metric-free test on an incremental factor of A_W restricted to F.
- `walk_engine.cpp`: the add site, the ride add, the exchange (re-test the exchanged set), the entry
  reading, and the border/eliminated selection for the test.
- The pass solve, for the mu = 0 refinement.
- `QpCounters` for the new readings.
- No `iparm` change.

### 10.6 Staged plan, with acceptance criteria (pre-registered)

**S1. Border-path admissions re-read on the eliminated factor** (smallest change; tests the
attribution above).

Accept only if all of these hold:
- the ACOPP118 seven correct on both arms;
- the harness's three corpora have zero new FALSE_OPTIMAL / FALSE_INFEASIBLE;
- correct optima are >= m8's on every (corpus, arm), and no class change outside the
  failure -> optimum direction is unexplained;
- TRAIN 547 loses no solved cell.

**S2. Metric-free incremental independence (Z'a on the row factor), replacing the H-metric
gray band.**

Accept on all of these:
- the dense oracle (kept as a test-only seam) agrees on 100% of decided readings on the 21-QP set;
- deficiency 0 at every pass where the mandatory rows are independent;
- the S1 harness and TRAIN criteria.

**S3. Mandatory-row reduction, once per solve.** Accept if ACOPR118 m1 has deficiency 0 and is
still solved, plus the S1 criteria.

**S4. mu = 0 by refinement on certified sets, with a backward-error gate.**

Accept on all of these:
- the fallback rate is measured, and is < 10% of passes on the set;
- no new honest failures on the set against S3;
- the S1 criteria.

The QP set of 10.3 is the regression list for every stage. The 5.6 checks on dependent drops and
deficiency stay.

**Q5 not run.** The corpus pass was conditional on Q1-Q4 looking good. Under `on` they do not.
`orc` is not a production design: it uses a dense SVD per pass.

### 10.7 Verified vs inferred

Run:
- every table above;
- the default-identity check: the switch unset reproduces m8 on all 42 (QP, arm) results except
  `wall_s`;
- the walk/cycle/QP ctest subset (`-R 'Qp|Walk|Cycle|Degen|Hs'`) on the final prototype.

Inferred:
- that ACOPP118's dependent admissions come from the Schur test's swamping. `elim` and `orc` agree
  on it, but the border path's own readings were not traced.
- that a non-static-pivoting factorization would make the mu = 0 path viable (not tried; `iparm`
  out of scope).

### 10.8 S1 follow-up (ruling of 2026-12-11): the border/eliminated selection, the ACOPP118 trace, the re-read prototype

**What selects the path today.**
- `QpOptions::working_set_algebra` defaults to `kSchurBorder`. With `kRefactorize`, every pass is
  bound-eliminated. On the border path, K0 holds only the working ROWS; the pins are borders, and
  their Schur complement C is updated per add and drop.
- A pass leaves the border for the eliminated path (`border_solve_or_fall_back`,
  `latch_still_holds`) in five cases:
  1. `SchurComplement::needs_refactorization()` holds. That means one of:
     - K0 has a rebuild pending;
     - C's evidence is unusable;
     - C is nearly singular (smallest block |eig| < `kSchurSingularEigFrac` = 1e-12 x max(1, largest));
     - `dim(C) > max_schur_border_dimension` (128);
     - `cond_estimate(C) > schur_condition_max` (1e9).

     When a rebuild of K0 cannot help, a latch is taken: a cap latch when pins > 128, else a
     conditioning latch. It is held while the same rows and culprit pins stay. It is released when
     a culprit pin frees, when a mild latch's set changes, or after `kLatchChangedEntries` = 16
     changed entries.
  2. A K0 rebuild on a K0 whose last factorization had perturbed pivots, an unobserved inertia, or
     a natively observed zero eigenvalue (`k0_untrusted`), followed by C needing refactorization.
  3. The bordered EQP's residual refusal, a platform retake, or a refused retake or shifted solve.
  4. THE BORDER RETREAT (`eliminated_only` for the rest of the solve, once): an undecidable test on
     the border path, or a would-be end (kTerminate / kRejected / kToleranced) there.
  5. A latched set whose pin count exceeds the cap.
- On m8 ACOPP118 m5, 92 of the 183 passes with an add-site reading were on the border path
  (533 Schur updates, 183 factorizations, 2 conditioning latches, no retreat).

**The trace (ACOPP118 m5, base arm, m8 trajectory, `shadow` with the oracle).** The deficiency first
rises after minor 13 (0 -> 1 at minor 14, then +1 per minor to 8 by minor 25). At minor 13 the add
site meets pin 24, on the border path. The three readings of the same candidate on the same working
set:

| reading | rho | verdict |
|---|---|---|
| border (Schur) test, mu = 1e-8 | 0.344, refinement STALLED | stall-admit (S) |
| bound-eliminated factor of the same set, same mu | 4.58e-3, converged | independent (A; grey band, the R-E re-read does not certify) |
| mu = 0 exact test (5.2) | 4.41e-3, shat 4.1e-4 | 'I' |
| dense SVD (metric-free) | d = 9.1e-15 | EXACTLY dependent |

Minors 14 and 15 repeat it: pins 20 and 10, with d = 2.9e-15 and 4.3e-15, border S, eliminated A.
Over the whole m8 run, 25 border-path admissions are dense-dependent or near-dependent (S/A at the
border). The eliminated factor reads 21 of them as independent and 4 as dependent.

**So the inferred mechanism is refined.**
- The border reading IS swamped: rho 0.34 against 4.6e-3 eliminated.
- But swamping is not why the pin enters. The eliminated factor admits it too, because its rho is
  the H-metric residual (H + delta I) u. That is >= d, but here it is 1e-12 times larger than d.
- The cause is the metric, on any factor. This is 10.4 point 1.
- `elim` solves ACOPP118 because its trajectory never meets these pins (a different path from minor
  1), not because the eliminated test is sound.

**The re-read prototype (`bre`, E2): border solves, every border admission re-read on the eliminated
factor.** On the 21-QP set it reproduces m8 everywhere except ACOPP118. There it fixes nothing: 0 of
7 solved, ITL or NUM. STADAT2 is kept (`elim` loses it). The corpus pass (E2) measures its cost and
side effects, but on this evidence S1-as-"re-read on the eliminated factor" is refuted. S1 must be
the metric-free test (S2 of 10.6) or the narrowing of where the border path is used (E1's corpus
reading decides that).

# SQP WHAT-IF probe results — restoration-resume / failed-QP-step / warm-full-step arms

Ranking evidence for the 2026-12 SQP design-departure audit (entries 31, 11, 21).
**Nothing here changes any default or any shared branch.** Evidence only; no
recommendation is made.

- **Branch:** `mac/sqp-probes`, cut from `3a7e14fbf`, worktree
  `/Users/granthec/Source/hven-sqp-probes`. Not pushed.
- **Provenance:** Apple M1 Pro, macOS 27.2.0, AppleClang (clang-2100.4.1.1),
  CMake preset `macos-clang-release` with `-DHVEN_SIMD_ARCH=apple-m1`
  (Accelerate backend), 2026-12-12. Commits: instrumentation `3c9254fff`;
  arm1 `46975cca9`; arm2 `a2799f6eb`; arm3 `024204953`; arm4 `a67ddebd4`;
  arm5 `d39d0aca8`; arm6 `e0dd0ab65`; arm7 `238777fd2`. One build dir per arm
  (`build-arm0` … `build-arm7`), each built at its arm's commit.
- **Protocol (CLAUDE.md §7):** counters and statuses are the asserted
  currency. Every battery run was sequential, one process at a time, with
  `VECLIB_MAXIMUM_THREADS=1` and `common.threads = 1`. No wall-clock number
  below is asserted; the quoted ones are labeled informational.
- **Raw per-solve CSVs:**
  `/private/tmp/claude-501/s/795374336164/scratchpad/sqp-probes/arm{0..7}.csv`
  (plus `calib-cap{2,3,4,6,12}.csv`, the starved-cap calibration).

## THE CAVEAT THAT GOVERNS EVERYTHING BELOW

**The SPANHYD/DALLASM-class CUTEst cells this trade-off is really about are
NOT on this machine.** The audit's entry-11 evidence (477 off-row accepted
failure steps, SPANHYD's h 1e-12 → 0.08–2.6 excursions, the G1 gate's
DALLASM loss) lives on the CUTEst corpus, which is external data and excluded
here. These runs tell the Linux side which variants are SAFE TO CARRY to the
full-corpus legs there — a variant that loses nothing on this battery earns a
ticket, not a verdict; a variant that breaks something this small is out
before the expensive leg. Nothing below ranks the arms on the problems that
motivated them.

## Headline

**No wrong answer was observed anywhere: 0 gate violations in 1312 solves
(8 arms × 164), baseline included.** Every point any arm claimed kOptimal
passed the repo's own model-level KKT gate at the corpus rule, and every
kAcceptable claim passed the acceptable tier. The shipped defaults — the
unclamped resume re-base, the failure-step offer, warm full-step — produced
no accepted-but-wrong point on this battery, and neither did any variant.
The ranking below is therefore about robustness cost (what each variant
loses or spends), not correctness: on THIS battery the audited departures
are not producing wrong answers. That statement does not transfer to the
CUTEst cells (see the governing caveat).

## Battery inventory (what exists in-repo and runs with no external data)

| Source | Problems | Used | Notes |
|---|---|---|---|
| `tests/model/support/hs_problems.h` (HS battery) | 27 | yes (legs `hs`, `hswp`, `hslc3`, `hslc2`) | SQP-native `NlpModel`s, published starts, cited f*; solved cold at library defaults, warm-restarted with negated multipliers (tests/warmstart/test_warm_start.cpp's poison recipe), and cold under starved QP minor caps 3 and 2 (the declared mechanism-exercising vehicle) |
| `tests/model/support/hs_sweeps.h` (nonconvex parametric corpus) | 6 chains / 34 solves | yes (leg `sweep`) | HS10/15/26/33/40/77 re-posed along one parameter — the corpus built precisely to adjudicate `warm_full_step` and globalization levers; run as warm-chained continuations over each spec's pinned grid |
| `tests/sqp/test_sqp_restoration.cpp` fixtures + funnel.h's pinned counterexample | 5 | yes (leg `fx`, transcribed) | InfeasibleCircleLine, StalledValley, BoxBlockedEquality, CircleInequality, and min x s.t. x²=1 from 0.01 — restoration/elastic/infeasibility exercisers |
| `bench/corpus_cells.h` F7 collocation census | 17 of 57 (n_nodes ≤ 1000) | yes (leg `f7`) | all five start taxonomies incl. the warm/corrupted/crossover hops; census tolerances (1e-8) and budgets, PROBE LEVERS at library defaults (declared deviation from `corpus_options()`, which pins `warm_full_step` and `adaptive_dual_regularization`); 40 cells excluded only by the node cap (identical cap in every arm) |
| `tests/golden_rig` | — | no | KKT matrix traces, not solves; OLD-SEAM arms need external checkouts |
| CUTEst TRAIN/holdout | — | no | external dataset, excluded by brief |

**Battery size verdict: SMALL.** 164 solves per arm across 65 distinct
problems, all small-to-medium. This is a smoke check, not a corpus. The
probed mechanisms are NATURALLY ALMOST SILENT at defaults on problems this
clean (see the baseline counters) — the starved-cap legs exist because
without them the S1/S2 arms would have had nothing to act on at all. Every
ranking statement below carries that caveat.

Driver: `bench/sqp_probe_battery.cpp` (`hven_sqp_probe_battery`, in the
shared instrumentation commit, identical across arms). Per solve it records
status, stop reason, resolved start level, the major/step/restoration/
elastic/SOC counters, the four probe counters, returned f vs cited f*
(relative 1e-6, floor 1), and an independent model-level KKT self-check at
the returned point (`tests/sqp/support/nlp_kkt_check.h`, the repo's own
check) under the corpus gate rule (stationarity and complementarity ≤
1e-6·max(1, dual_scale), primal ≤ 1e-6·max(1, x_scale), applied to kOptimal
claims; kAcceptable claims scored against the acceptable tier's own
1e-2/1e-3/1e-3/1e-3 absolute thresholds).

## Shared instrumentation (one commit, present in every arm)

- `sqp.restoration_resumes_above_width` (experimental counter, id 27,
  unowned, SQP layer): restoration resumes adopting a point with h_r >
  current funnel width, read before the Eq. (13) re-base (counter (a)).
- `sqp.failure_steps_accepted_off_rows` (id 28): accepted failure steps
  standing off the solved subproblem's own linearized rows beyond
  qp.feasibility_tol, inf-norm over the equality residual and violated
  inequality rows; QN-lift solves excluded (spaces differ) (counter (c)).
- `sqp.resume_rewidenings` (id 29): resumes where width after the Eq. (13)
  re-base > width before — entry 31's reachable-expansion event (counter (d)).
- Counter (b), accepted failure steps: **reused** the existing core
  diagnostics counter `qp_failure_steps_accepted` (with
  `qp_failure_steps_judged` beside it); no duplicate added — the same reuse
  rule the IPM probe applied to `nonfinite_step_rollbacks`.
- Increment sites: the restoration resume (`sqp_solver.cpp`, the
  `resume_from_restoration` call) and the failure-step accept arm. Identical
  stores in every arm.

## The arms

| Arm | Patch (on top of the shared instrumentation) | Commit |
|---|---|---|
| arm0 BASELINE | none | `3c9254fff` |
| arm1 S1a | restoration-resume Eq. (13) re-base CLAMPED by the current width — the watchdog caller's own clamp form (`resume_from_restoration(min(h_r, width))`) reused; admission untouched | `46975cca9` |
| arm2 S1b | KLV Alg. 2's own exit test as the reduction-arm condition: resume only when h_r ≤ β·min(τ, h_entry) (β = 0.99); the adopted point passes Eq. (12)'s h-type acceptance by construction, so Eq. (13) is contractive by construction | `a2799f6eb` |
| arm3 S1c | Fletcher–Leyffer envelope cut at the resume: width ← max(h_r, width/10) (FL02 §3.4's u ← max(h, u/10)) in place of the Eq. (13) blend; watchdog/warm-ingest callers keep Eq. (13) | `024204953` |
| arm4 S2-off | `qp_failure_step` default false — every failed QP routed per the existing non-failure path | `a67ddebd4` |
| arm5 S2a | relative row gate on the failure-step OFFER: linearized-row residual ≤ qp.feasibility_tol · max(1, ‖p‖∞), else routed | `d39d0aca8` |
| arm6 S2b | f-type failure steps refused when h_trial > 10·max(h_current, feas_tol); the violation-halving arm untouched | `e0dd0ab65` |
| arm7 S3 | `warm_full_step` default false, alone | `238777fd2` |

Each arm commit replaces the previous arm's patch, so every arm's tree is
instrumentation + exactly its own patch; each was built in its own build dir
at its own commit and run alone.

### Theory status of the S1 family (Linux Lean work — verdicts WITHDRAWN pending review)

The Lean convergence verdicts on the S1 variants that were relayed during
this run (branch `lean-filter-linesearch`) were subsequently WITHDRAWN
pending review (relayed 2026-12-12; two blockers: the Lean resume relation
compares against the rejected trial where hven compares against the
requesting iterate, and an infinitely-many-resumes hypothesis that a shipped
solve's restoration-entry cap makes unreachable). **All three S1 variants are
therefore presented below neutrally, as measurements**; none carries a
"theory-backed fix" designation here. The one Lean result citable for S1 is
the exact widening amount of the unclamped Eq. (13) re-base
[lean `rebase_widens`, proved; the surrounding convergence verdicts are
under review].

## Baseline: how often the probed mechanisms actually fire at defaults

On the NATURAL legs (hs, hswp, sweep, fx, f7 — library defaults, real
starts): **failure steps judged 0, accepted 0, off-rows 0; restoration
entries 2 (both infeasibility fixtures, neither resumes); reduction resumes
0; resumes-above-width 0; re-widenings 0; watchdog restores 1 (hs040/hswp).**
At defaults on clean problems the three audited mechanisms are dormant.

On the STARVED legs (hslc3/hslc2, qp.max_iterations = 3/2): failure steps
judged 32/252, accepted 29/235, off-rows 3/76; restoration entries 6/15;
reduction resumes 0/1 (hs010/hslc2); resumes-above-width 0; re-widenings 0.
Entry 31's widening event — the Eq. (13) re-base expanding the funnel — was
NEVER observed in any arm0 solve, starved legs included: on this battery it
is a theoretically reachable event (audit Appendix B F1) with zero measured
occurrences.

Baseline per-leg counters (arm0; the four probe counters plus their context):

| leg | n | optimal | majors | fs judged | fs accepted | fs off-rows | resto entries | resto iters | red. resumes | resumes>width | re-widenings | watchdog |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| hs | 27 | 27 | 227 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| hswp | 27 | 27 | 75 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 1 |
| hslc3 | 27 | 25 | 182 | 32 | 29 | 3 | 6 | 43 | 0 | 0 | 0 | 0 |
| hslc2 | 27 | 22 | 369 | 252 | 235 | 76 | 15 | 97 | 1 | 0 | 0 | 0 |
| sweep | 34 | 33 | 161 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| fx | 5 | 2 | 120 | 0 | 0 | 0 | 2 | 7 | 0 | 0 | 0 | 0 |
| f7 | 17 | 17 | 39 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| **total** | **164** | **153** | **1173** | **284** | **264** | **79** | **23** | **147** | **1** | **0** | **0** | **1** |

The four audit counters at baseline: (a) resumes with h_r above the current
width **0**; (b) accepted failure steps **264** (of 284 judged — all on the
starved legs); (c) accepted failure steps off their own linearized rows
**79** (30% of acceptances, all starved); (d) resume re-widenings **0**.
The 11 non-optimal baseline rows: hs027+hs038/hslc3 (stalled),
hs010/hslc2 (numerical_error, restoration refused), hs027+hs038+hs039/hslc2
(stalled), hs043/hslc2 (max_iter), hs15sweep@p1.00 (numerical_error,
subproblem failure — the corpus's known failing cell), fx_infeasible_circle_line
(infeasible, correctly), fx_stalled_valley (max_iter),
fx_box_blocked_equality (infeasible, correctly).

## Results

Per-arm totals (164 solves each; gate-wrong is 0 in every row):

| arm | optimal | stalled | max_iter | infeas | num_err | majors | fs judged | fs acc | fs off-rows | resto entr | resto iters | red. res | res>width | re-widen | watchdog | SOC |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| arm0 baseline | 153 | 5 | 2 | 2 | 2 | 1173 | 284 | 264 | 79 | 23 | 147 | 1 | 0 | 0 | 1 | 20 |
| arm1 S1a clamp | 153 | 5 | 2 | 2 | 2 | 1173 | 284 | 264 | 79 | 23 | 147 | 1 | 0 | 0 | 1 | 20 |
| arm2 S1b KLV test | 153 | 5 | 2 | 2 | 2 | 1173 | 284 | 264 | 79 | 23 | 147 | 1 | 0 | 0 | 1 | 20 |
| arm3 S1c FL cut | 153 | 5 | 2 | 2 | 2 | 1149 | 269 | 248 | 79 | 22 | 143 | 1 | 0 | 0 | 1 | 20 |
| arm4 S2-off | 132 | 19 | 1 | 2 | 10 | 893 | 0 | 0 | 0 | 17 | 110 | 0 | 0 | 0 | 1 | 20 |
| arm5 S2a row gate | 149 | 6 | 1 | 2 | 6 | 1022 | 139 | 125 | 0 | 15 | 98 | 0 | 0 | 0 | 1 | 20 |
| arm6 S2b h-cap | 147 | 10 | 1 | 2 | 4 | 973 | 112 | 97 | 20 | 13 | 106 | 1 | 0 | 0 | 1 | 20 |
| arm7 S3 warm-full-step off | 152 | 6 | 2 | 2 | 2 | 1242 | 285 | 264 | 79 | 23 | 147 | 1 | 0 | 0 | 0 | 133 |

Every status change, by name (vs arm0; there are no others):

- **arm1 (S1a clamp): none.** Bit-identical CSV to baseline — statuses,
  every counter, every f. The clamp never binds because no baseline solve
  ever resumes with h_r above the current width (counter (a) = 0).
- **arm2 (S1b KLV exit test): none.** Also bit-identical to baseline. The
  one baseline reduction resume (hs010/hslc2, h_r ≤ 0.1·h_entry) already
  satisfies β·min(τ, h_entry), so the stricter condition refused nothing.
  On this battery the KLV-faithful resume condition is FREE.
- **arm3 (S1c FL envelope cut): none.** One trajectory moved:
  hs027/hslc2 (stalled in both) reaches its trust-region floor in 27 majors
  instead of 51 (fewer failure steps, one fewer restoration entry, stall
  point f 0.0400 → 0.0453). The narrower post-resume funnel shortens the
  death of an already-dying starved solve; no natural-leg solve resumes,
  so none is touched.
- **arm4 (S2-off): 24 changes, all on the starved legs; 21 losses.**
  optimal → stalled: hs001, hs003, hs005, hs006, hs012, hs024, hs026,
  hs028, hs033, hs035, hs045, hs076 (hslc2); hs024, hs033, hs043 (hslc3);
  hs043/hslc2 was max_iter → stalled. optimal → numerical_error: hs007,
  hs011, hs015, hs022, hs077 (hslc2); hs039/hslc3. stalled →
  numerical_error: hs027, hs039 (hslc2). The failure step is carrying 21
  starved solves at baseline; with it off they stall or die in restoration.
  No natural-leg row changed status (natural legs never judge a failure
  step). hs010/hslc2 stays numerical_error but lands at f −19.7 instead of
  −6.3, and hs038's starved rows collapse to f 1.9e4 — different endpoints
  of already-failed solves.
- **arm5 (S2a relative row gate): 7 changes, all starved; 4 losses.**
  optimal → stalled: hs024/hslc2, hs033/hslc2. optimal → numerical_error:
  hs007/hslc2, hs039/hslc3. Sideways: hs027/hslc2 and hs039/hslc2
  stalled → numerical_error, hs043/hslc2 max_iter → stalled. Off-row
  acceptances go 79 → 0, exactly as designed, and restoration load drops
  (entries 23 → 15, iters 147 → 98). hs043/hslc3 keeps kOptimal while its
  one off-row acceptance is refused; hs010/hslc2 keeps only the 5 on-row
  steps of its 17 and no longer needs its reduction resume.
- **arm6 (S2b h-cap): 8 changes, all starved; 6 losses.** optimal →
  stalled: hs012, hs024, hs026, hs033 (hslc2); hs043/hslc3. optimal →
  numerical_error: hs015/hslc2. Sideways: hs039/hslc2 stalled →
  numerical_error, hs043/hslc2 max_iter → stalled. Off-rows only drop
  79 → 20: the h-cap is blind to steps that stand off their rows without
  raising h past 10×. More losses than S2a and a weaker guarantee.
- **arm7 (S3 warm-full-step off): 1 change.** hs027/hswp optimal →
  stalled — the one warm-poisoned solve that full-step mode was saving.
  The other poisoned solves still converge but pay for it: rejected steps
  114 → 228 and SOC 20 → 133 battery-wide, majors 1173 → 1242 (hs015/hswp
  5 → 22 majors, hs040/hswp trades its watchdog restore — now impossible —
  for 19 rejections+SOCs). The sweep, fx, f7 and cold legs are untouched
  (f7 unchanged because at ≤1000 nodes its warm hops never needed
  full-step acceptance). Entry 21's mode is pulling real weight exactly on
  the poisoned-multiplier starts it was built for, at zero observed
  correctness cost in either direction.

## Arm one-line summaries

- **arm1 S1a (clamp):** free on this battery — bit-identical to baseline
  because the clamp's trigger (resume with h_r > width) never occurs here;
  this measures cost (none observed), not adequacy. SAFE TO CARRY.
- **arm2 S1b (KLV exit test):** free on this battery — bit-identical to
  baseline; the only reduction resume observed already satisfies the KLV
  bound. SAFE TO CARRY.
- **arm3 S1c (FL envelope cut):** free on every solve that matters — zero
  status changes; its only footprint is a shorter stall on one already-stalled
  starved solve. SAFE TO CARRY.
- **arm4 S2-off:** the failure step is load-bearing under QP starvation —
  21 starved-leg losses with it off; natural legs indifferent. Expensive to
  carry as a default; carries fine as a comparison arm.
- **arm5 S2a (relative row gate):** eliminates off-row acceptances
  completely (79 → 0) for 4 starved-leg losses and a lighter restoration
  load; the cheapest of the S2 restrictions. SAFE TO CARRY (natural legs
  untouched).
- **arm6 S2b (h-cap):** strictly worse trade than S2a here — 6 losses and
  only 79 → 20 off-rows. Carries, but dominated by S2a on this battery.
- **arm7 S3 (warm-full-step off):** costs one warm-poisoned solve
  (hs027/hswp) and roughly doubles rejected steps while sextupling SOC
  work on the poisoned leg; everything else indifferent. The mode is doing
  exactly its advertised job on this battery's poisoned starts.

All seven arms are safe-to-carry in the correctness sense (no gate-wrong
anywhere); arm4's 21 starved losses and arm6's domination by arm5 are the
robustness findings the Linux side should weigh before spending CUTEst
cycles on those two.

## Caveats

1. **Smoke scale, and the governing caveat above.** 164 solves, 65 problems,
   nearly all solved by the baseline. A battery with almost no failures
   ranks safety-to-carry, not the trade the audit's ruling needs.
2. **Platform.** macOS / Accelerate only. The CUTEst legs and MKL-side
   behavior are unmeasured here.
3. The starved-cap legs (`hslc3`, `hslc2`) are a declared mechanism-exercise
   vehicle, not a product configuration: their failures are manufactured by
   the cap, and an arm's behavior there measures its handling of QP failure
   traffic, not solver quality on those problems.
4. The f7 leg deviates from `corpus_options()` by leaving the probe levers at
   library defaults (so default-flip arms act on it); its rows are therefore
   NOT census-comparable.
5. f*-misses are the same set in every arm — hs015 (local min 360.4 vs
   global 306.5), hs025 (the documented excused stationary-start case),
   hs033 (local −4 vs global −4.586), fx_squared_equality (x=+1 local
   stationary vs x=−1 global), across their legs (11 rows at baseline) —
   except where an arm's row left kOptimal entirely and so is no longer
   scored (arm4: 9 rows; arm5/arm6: 10). No arm created a NEW miss. All
   misses pass the KKT gate; local outcomes, not wrong answers.
6. Wall clock: one full battery ≈ 4–6 min (informational; sequential,
   single-threaded, alone). No wall number is asserted or compared.

## Reproduction

```
# at the arm's commit, in the worktree
cmake --preset macos-clang-release -DHVEN_SIMD_ARCH=apple-m1 -B build-armN
cmake --build build-armN --target hven_sqp_probe_battery -j 8
VECLIB_MAXIMUM_THREADS=1 ./build-armN/bench/hven_sqp_probe_battery \
    --out armN.csv --max-nodes 1000
```

This file is evidence for ranking, not a decision: no default change is
proposed here.

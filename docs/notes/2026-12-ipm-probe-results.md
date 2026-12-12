# IPM WHAT-IF probe results — line-search / predicted-reduction / refinement arms

Ranking evidence for the 2026-12 design-departure audit (entries 29, 30, 21).
**Nothing here changes any default or any shared branch.** Evidence only; no
recommendation is made.

- **Branch:** `mac/ipm-probes`, cut from `3a7e14fbf`, worktree
  `/Users/granthec/Source/hven-ipm-probes`. Not pushed.
- **Provenance:** Apple M1 Pro, macOS 27.2.1, AppleClang 21.0.0
  (clang-2100.4.1.1), CMake preset `macos-clang-release` with
  `-DHVEN_SIMD_ARCH=apple-m1` (Accelerate backend), 2026-12-12.
  Commits: instrumentation `c80916f89`; arm1 `759a2c28b`; arm2 `c1f54ec81`;
  arm3 `d8eef4cc9`; arm4 `d3ec6821d`. One build dir per arm
  (`build-arm0` … `build-arm4`), each built at its arm's commit.
- **Protocol (CLAUDE.md §7):** counters and statuses are the asserted
  currency. Every battery run was sequential, one process at a time, with
  `VECLIB_MAXIMUM_THREADS=1` and `common.threads = 1`. No wall-clock number
  below is asserted; the single quoted one is labeled informational.
- **Raw per-cell CSVs:** `/private/tmp/claude-501/s/795374336164/scratchpad/probes/arm{0..4}-{filter,funnel}.csv`,
  `arm5-refinement-probe.csv`, `dirderiv-debug.txt` (arm3 verification dump).

## Headline

**No wrong answer was observed in any arm, baseline included.** Every point
any arm accepted as kOptimal passes the repository's own independent
model-level KKT gate (the corpus rule: stationarity and complementarity
≤ 1e-6·max(1, dual_scale), primal ≤ 1e-6·max(1, x_scale), recomputed from the
model at the returned point, never from the engine's own residuals). No
kAcceptable exits occurred, so the acceptable-tier check never applied. The
one f* miss (hs025, f = 32.835 vs cited global f* = 0) is identical in every
arm and both strategies, passes the KKT gate, and is the SQP battery's own
documented excused case O-7 (the published start point is a numerically exact
stationary point) — a local/stationary outcome, not a wrong answer.

## Battery inventory (what exists in-repo and runs with no external data)

| Source | Problems | Used | Notes |
|---|---|---|---|
| `tests/model/support/hs_problems.h` (HS battery models) | 27 | yes | SQP-shape `NlpModel`s; driven through the IPM via `bench/crossover_legs.h`'s `ModelAsNlpProblem` adapter, published starts, cited f* |
| `bench/corpus_cells.h` census, dual-bindable F7 cells | 24 of 57 | yes | F7 collocation chains, n_nodes 750–20000 (bound-arc and path-interface windows, neutral/physics starts); the other 33 cells need SQP warm-start currency and cannot cold-start the IPM (`crossover_legs.h:380` states each refusal) |
| `bench/ipm_corpus_leg` (`hven_sqp_corpus --engine interior`) | same cells + hs071_fixed + 2 infeasible fixtures | no (as vehicle) | existing instrument; not used as the arm vehicle because its internal assertions (applied-rung checks, warm-start export requirements) are not robust to arm-changed statuses; its F7 problems are covered above |
| `tests/golden_rig` | — | no | KKT matrix traces, not solves; the two OLD-SEAM arms additionally need external checkouts |
| CUTEst TRAIN/holdout | — | no | external dataset, excluded by brief |

**Battery size verdict: SMALL.** 51 problems total (27 HS + 24 F7), all
solved by the baseline in ~8 s (informational, sequential single-thread run of
the whole battery). This is a smoke check, not a corpus: the full-corpus legs
(CUTEst etc.) must run elsewhere later. Every ranking statement below carries
that caveat.

Driver: `bench/ipm_probe_battery.cpp` (`hven_ipm_probe_battery`, in the shared
instrumentation commit, identical across arms). Per problem it records solver
status and stop reason, iterations, factorizations, inertia corrections,
line-search trials, committed-rejected steps, never-commit terminations,
non-finite rollbacks, SOC steps, restoration entries, adapter-counted model
evaluations (f, g, grad, jac, hess), returned f vs cited f* (relative 1e-6,
floor 1), and the independent KKT self-check + gate above. Options per solve:
library defaults plus `threads=1`, `max_iterations=500`,
`acceptance_mode ∈ {kFilter (default), kFunnel}`.

## Shared instrumentation (one commit, present in every arm)

- `ipm.committed_rejected_steps` (experimental counter, id 27, unowned, IPM
  layer): incremented at the one iterate-commit site when `alpha > 0` and the
  iterate is un-accepted — exactly the accept-as-is committed-rejected event.
- `ipm.line_search_trials` (id 28): trial evaluations attempted, read off
  `IpmIterate::ls_iters` at the iterate record (`accepted ? ls_iters+1 :
  ls_iters`); kNone line-search mode excluded.
- `ipm.never_commit_terminations` (id 29): written only by arm2's patched
  code; exists in every arm so the counter stores stay identical.
- Non-finite rollbacks: **reused** the existing core counter
  `IpmCounters::nonfinite_step_rollbacks` (M8 B5); no duplicate added.
- Checked first for existing carriers: `recovery_depth_histogram[kRecoveryDepthUnresolved]`
  counts unresolved rejections but mixes in the alpha=0 abort paths, so it is
  not the committed-rejected count; no existing counter carries line-search
  trials.

## The arms

| Arm | Patch (on top of the shared instrumentation) | Commit |
|---|---|---|
| arm0 BASELINE | none | `c80916f89` |
| arm1 P1a | `max_line_search_backtracks` default 2 → 20, nothing else | `759a2c28b` |
| arm2 P1b | never commit a rejected trial: the would-be accept-as-is commit is discarded and the phase exits through the stage-stall door (kStageStalled → **kStalled**, which nothing else produces at defaults — countable); deliberately no alpha_min/restoration fallback | `c1f54ec81` |
| arm3 P2 | switching/Armijo predicted reduction = barrier-model directional derivative ∇φ_μᵀd: the Lagrangian dot product is corrected by adding back α_p(λeᵀc_e + λiᵀr_i) from the residual blocks already in the KKT vector (audit Appendix A.2); scoped to the switching-skeleton (filter/funnel) path | `d8eef4cc9` |
| arm4 P2+P1a | arm3 + backtracks 20 | `d3ec6821d` |
| arm5 P3 | **not runnable as specified on this platform** — see below; no patch commit | — |

Each arm commit replaces the previous arm's patch, so every arm's tree is
instrumentation + exactly its own patch; each was built in its own build dir
at its own commit. Per the owner's mid-run scope update, arms 0–4 each ran
TWICE — once per acceptance strategy (`advanced.acceptance_mode`,
`ipm_options.h:170`, default `kFilter`; `kFunnel` is selectable and its
monitored-governor guard is satisfied by the default governor) — and the two
strategies are reported separately, never pooled. Arm5 stays single-strategy
(default).

## Results — filter strategy (51 problems)

| arm | optimal | acceptable | stalled | other | gate-wrong | iters | factorizations | ls trials | committed-rejected | never-commit terms | nonfinite rollbacks | evals f | evals jac |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| arm0 | 51 | 0 | 0 | 0 | **0** | 528 | 602 | 493 | 9 | 0 | 0 | 1072 | 483 |
| arm1 | 51 | 0 | 0 | 0 | **0** | 531 | 605 | 514 | 0 | 0 | 0 | 1096 | 483 |
| arm2 | 46 | 0 | 5 | 0 | **0** | 449 | 523 | 412 | 0 | 5 | 0 | 912 | 451 |
| arm3 | 51 | 0 | 0 | 0 | **0** | 528 | 602 | 493 | 9 | 0 | 0 | 1072 | 483 |
| arm4 | 51 | 0 | 0 | 0 | **0** | 531 | 605 | 514 | 0 | 0 | 0 | 1096 | 483 |

Baseline committed-rejected cells (filter): hs001 (3), hs007 (1), hs015 (1),
hs027 (1), hs038 (3).

Status changes vs arm0 (filter) — all of them:

- arm1: none. Per-cell deltas confined to the 5 committed-rejected cells:
  hs001 +3 trials, hs007 +1, hs015 +1, hs027 +1, hs038 37→40 iters / 40→55
  trials. All still kOptimal, gate ok.
- arm2: hs001, hs007, hs015, hs027, hs038 — optimal → **stalled** (1
  never-commit termination each; exactly the baseline's committed-rejected
  cells, each terminating at its first event).
- arm3: none — bit-identical per-cell counters and statuses to arm0 (see
  arm3 note below).
- arm4: identical per-cell to arm1 (excl. wall clock).

## Results — funnel strategy (51 problems)

| arm | optimal | acceptable | stalled | other | gate-wrong | iters | factorizations | ls trials | committed-rejected | never-commit terms | nonfinite rollbacks | evals f | evals jac |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| arm0 | 51 | 0 | 0 | 0 | **0** | 546 | 610 | 534 | 32 | 0 | 0 | 1131 | 501 |
| arm1 | 51 | 0 | 0 | 0 | **0** | 538 | 609 | 556 | 0 | 0 | 0 | 1145 | 490 |
| arm2 | 44 | 0 | 7 | 0 | **0** | 429 | 493 | 395 | 0 | 7 | 0 | 875 | 431 |
| arm3 | 51 | 0 | 0 | 0 | **0** | 546 | 610 | 534 | 32 | 0 | 0 | 1131 | 501 |
| arm4 | 51 | 0 | 0 | 0 | **0** | 538 | 609 | 556 | 0 | 0 | 0 | 1145 | 490 |

Baseline committed-rejected cells (funnel): hs001 (3), hs006 (2), **hs012
(21)**, hs026 (1), hs038 (3), hs039 (1), hs043 (1). The funnel hits the hole
on more cells and far harder than the filter (32 vs 9 committed-rejected
steps), consistent with the funnel header's own disclosure that recovery may
accept a strategy-rejected trial lying outside the funnel
(`funnel_acceptance.h:60-68`).

Status changes vs arm0 (funnel) — all of them:

- arm1: none. Per-cell deltas: hs001 +3 trials; hs006 6→12 iters / 7→40
  trials (slower, but commits no rejected step); **hs012 27→10 iters / 47→15
  trials** (deeper backtracking outright fixes the funnel's worst
  committed-rejected cell); hs026 +1 trial; hs038 37→40 iters / 40→55 trials;
  hs039 +1; hs043 +1. All kOptimal, gate ok; only hs012's f moved, by 5e-10
  (within tolerance).
- arm2: hs001, hs006, hs012, hs026, hs038, hs039, hs043 — optimal →
  **stalled** (1 never-commit termination each; again exactly the baseline's
  committed-rejected cells).
- arm3: none — bit-identical to arm0.
- arm4: identical per-cell to arm1.

## Arm one-line summaries

- **arm0:** the entry-29 hole is real and hit at defaults — 5/51 cells
  (filter, 9 untested committed steps) and 7/51 cells (funnel, 32 steps,
  hs012 alone 21) — yet every solve still ends kOptimal and passes the
  independent gate on this battery.
- **arm1 (P1a):** 20 backtracks eliminates committed-rejected steps entirely
  under both strategies, at a cost of +3 total iterations (filter) and a net
  −8 (funnel, where it fixes hs012); no status changes.
- **arm2 (P1b):** the never-commit rule converts exactly the baseline's
  committed-rejected cells into kStalled terminations (filter 46/51, funnel
  44/51 solved): at 2 backtracks the committed-rejected path is load-bearing
  for those solves, and (per arm1) deeper backtracking is a complete
  substitute for it on this battery.
- **arm3 (P2):** the ∇φ_μᵀd correction changes the measured quantity — the
  verification dump (`dirderiv-debug.txt`) shows nonzero correction terms,
  including sign flips of the directional derivative at individual trials —
  but flips no acceptance verdict anywhere: per-cell counters and statuses
  are bit-identical to arm0 under both strategies. On this battery the
  defect-candidate term is measurable but behaviorally inert.
- **arm4 (P2+P1a):** per-cell identical to arm1 under both strategies — the
  P2 correction adds nothing on top of P1a here; the combined arm's whole
  effect is P1a's.
- **arm5 (P3): not runnable as specified on this platform.** The option
  exists (`linear.max_refinement_steps`, `ipm_options.h:74`, default 0), but
  this Mac's backend is Apple Accelerate and the engine rejects any nonzero
  cap by design (`src/ipm/ipm_solver.cpp`, `set_qp_params`, the
  `USE_ACCELERATE_SPARSE` branch: "the sparse linear surface performs no
  iterative refinement on this backend, so a nonzero cap would be inert" —
  thrown as std::invalid_argument). Demonstrated: all 27 HS solves with
  `--refinement 1` throw that exact message (`arm5-refinement-probe.csv`).
  The audit's entry-21 flip is an MKL-only probe and must run on a Linux/MKL
  box. No refinement was implemented here, per the brief.

## Caveats

1. **Smoke scale.** 51 small-to-medium problems, every one solved by the
   baseline. A battery with no failures cannot rank robustness arms; it can
   only measure how often mechanisms fire and what they cost. The
   full-corpus legs run elsewhere later.
2. **Platform.** macOS / Accelerate only. MKL-side behavior (and arm5
   entirely) is unmeasured here. Apple-vs-MKL numerics differ; nothing here
   is an Apple/Accelerate "value" claim beyond what ran.
3. `ipm.line_search_trials` counts via the backtracking `ls_iters`
   convention at the iterate record; a recovery link's internal re-trials
   (SOC, extended — all off at defaults) would not be double-counted but
   also not separately visible. The classic-merit path's convention was not
   exercised (no arm runs it).
4. arm3's α_p recovery (`probe_primal_fraction_`) is inexact on a
   post-rollback capped step (cap applied after the scaling); zero such
   steps occurred (nonfinite rollbacks = 0 everywhere).
5. arm2's distinct status reuses the stage-stall door (kStalled). At
   defaults nothing else produces kStalled (the feasibility-stall detector
   needs a restoration mode configured), and no other kStalled row appeared
   in any run; `ipm.never_commit_terminations` is the unambiguous counter.
6. hs025's f* miss is the documented excused O-7 outcome and appears
   identically in every arm and strategy.
7. Wall clock: a full 51-problem battery run took ~8 s (informational;
   sequential, single-threaded, alone on the machine). No wall-clock number
   is asserted or compared.
8. The funnel runs use the default monitored governor (the funnel's
   validate() guard requires it); no other option differs between the two
   strategy legs.

## Reproduction

```
cmake --preset macos-clang-release -DHVEN_SIMD_ARCH=apple-m1 -B build-armN   # at the arm's commit
cmake --build build-armN --target hven_ipm_probe_battery -j 8
VECLIB_MAXIMUM_THREADS=1 ./build-armN/bench/hven_ipm_probe_battery \
    --out armN-<strategy>.csv --max-nodes 20000 --acceptance <filter|funnel>
```

This file is evidence for ranking, not a decision: no default change is
proposed here.

## Addendum (2026-12-12, follow-up): strategy-invariant violations observed on real solves

The Lean work proved the committed-rejected hole makes invariant violations
REACHABLE; this addendum turns reachable into observed-or-not-observed on the
same 51-problem battery.

**Instrumentation extension** (commit on top of the results commit; shared
instrumentation, identical semantics in every arm): at the TOP of every IPM
iteration the committed point is checked against the active strategy's
invariant, with exactly the measures the line search uses as its current point
(θ = L1 of the residual blocks, φ = prim_obj + barr_obj at the step μ) and
against the strategy state the search will consult (after the μ-event filter
reset). Filter mode: `Filter`-membership over the stored margined pairs
(via the class's public diagnostics accessors) AND the θ_max ceiling
(`theta_max() == 0` = lazy init not yet run = no invariant to violate). Funnel
mode: θ ≤ current funnel width (`funnel_width()`, +inf sentinel before init
holds trivially). Classic/merit paths carry no such invariant and read −1/not
applicable. Two new unowned IPM-layer experimental counters:
`ipm.invariant_violations` (iteration tops where the check fails) and
`ipm.invariant_violations_after_commit` (the subset whose point was reached by
a committed-rejected step, tracked by a flag set at the
`ipm.committed_rejected_steps` commit site; an α = 0 iteration moves no point
and leaves the flag unchanged). Counters only; no control flow reads the
check.

**Runs:** baseline arm0 only, both strategies, same battery, same protocol
(sequential, `VECLIB_MAXIMUM_THREADS=1`, threads=1). The rerun's shared
columns (status, iters, factorizations, trials, committed-rejected, f) are
identical to the original arm0 CSVs — the extension is trajectory-neutral.
CSVs: `arm0-{filter,funnel}-invariant.csv` beside the earlier artifacts.
**Arms 1–4 were not rerun; their builds and CSVs predate the two new counters
(those CSVs carry no invariant columns).**

| strategy | invariant violations | violations after commit | cells with any violation | violations WITHOUT a preceding committed-rejected step |
|---|---|---|---|---|
| filter | 0 | 0 | — | none |
| funnel | 23 | 23 | hs006 (2), hs012 (21) | none |

Readings:

- **Every observed violation follows a committed-rejected step** — none
  occurred without one, in either strategy. No new finding beyond the
  committed-rejected mechanism.
- **Funnel:** 23 of the baseline's 32 committed-rejected steps left the
  committed point OUTSIDE the funnel (θ > τ), concentrated on hs006 (2 of 2)
  and hs012 (21 of 21). The other five committed-rejected cells (hs001,
  hs026, hs038, hs039, hs043) committed points that happened to stay inside
  the width. This is the funnel header's disclosed edge
  (`funnel_acceptance.h:60-68`) observed live on real solves, 21 consecutive
  times on one cell.
- **Filter:** zero violations despite 9 committed-rejected steps — on this
  battery every filter-mode committed-rejected point was still
  filter-acceptable (membership + ceiling), i.e. those rejections came from
  the current-iterate comparison (H-type margins) or the Armijo test, not
  from filter membership. The filter's invariant was never observed violated
  here; the funnel's was, repeatedly.

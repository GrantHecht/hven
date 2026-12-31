# Contract sheet: the [EMPIRICAL] hypotheses of the v0.2.1 IPM driver statements

Code pin `907091f84` (re-anchored 2026-12-17 from `d1b883faf`; the IPM code differs only as the README's IPM section records). Status: added 2026-12-17 (review fix round of the v0.2.1 statements (a)–(c));
REVIEWED 2026-12-17. Abbreviations are those of `../notes/ipm-driver-v021-statements.md` (IS, IG, BM, MG,
REG, OCC, IMPL, CTX) and of `README.md` (IPM section).

## Scope

This sheet is not an oracle sheet. It lists the hypotheses that the Lean statements of
`../notes/ipm-driver-v021-statements.md` take about the code, and that no theorem proves: the code
transcriptions H-A-SCHED (statement (a), `GlobalizationProofs/IpmV021Barrier.lean`), H-B-WRITES
((b), `IpmV021Positivity.lean`) and H-C-PATHS ((c), `IpmV021Conform.lean`), and the run-level
hypotheses H-RELAX-FIN, H-MU-FIN and H-TAIL-LADDER that the tail schemas of (c) read. Each row
says whether it can be asserted, and how. The column meanings and the assertability shapes are
those of the IPM sheets (`README.md`).

A row marked NOT ASSERTABLE is a claim about an infinite run (an existence of a last event). No
finite check decides it; the counters named are evidence, not a check.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| H-A-SCHED | **Every write of μ is accounted for.** Under the covered settings of (a) (`ipm.monotone_barrier` resolving true), every write of the solver's μ in `alg_impl` is one of: a governor update that holds μ or lowers it to `fiacco_mccormick_mu(μ)` (a `SchedStep`); a phase start `μ := barrier_initial`; a nested entry `μ := max(μ, ‖h‖∞, ‖g+s‖∞)`; a nested return restoring the stashed value exactly; or the terminal stop-return. [R, completeness by grep of `mu =` over IS, IMPL and the globalization headers] | IS:3704, 1761-1762, 1904-1906 (returns IS:2042, 4442, 6561), 4887, 5162; IG:2924-2935, 3109-3134 | yes: **ASSERT @ IS:5162**: `new == mu`, or `new < mu && new == fiacco_mccormick_mu(mu, …)`; **TRACE @ IS:1762 and IS:3704**: a reset and the value written; **ASSERT @ IS:1905**: the restored μ equals the stash bit for bit. A per-solve test then asserts `reductions ≤ N(M)·(resets + 1)` with `M` the largest reset value. | `sched_count_le_kappa`, `sched_count_le_theta`, `sched_count_resets` read as a statement about the code |
| H-B-WRITES | **Every write of `s`, `λ_I`, `z`, `d` is a `PStep`.** Under the covered settings of (b) (`ipm.slack_reset_rule = 2`), B1–B3 of the statements note list every write of the stored slack, the slack multipliers, the bound multipliers and the bound distances, and each is an instance of a `PStep` constructor (`stepNC` when `ipm.slack_multiplier_clamp` is off), or a return to an earlier committed state (the non-finite rollback, the watchdog revert, the watchdog cancel; `prun_inv_revert`). [R, completeness by grep of the slack segment over IS and IG] | IS:6401-6412, 6447-6453, 6480-6496, 1786-1811, 1926-2043, 3953-3957, 8662; IG:972-1055, 1997-2004, 2024-2026 | yes: **ASSERT @ IS:6497** (test build): every `s_i`, `λ_i`, `z_k` and bound distance is positive; **static census** of the writes per re-pin | `pstep_inv`, `prun_inv`, `prun_inv_upto`, `prun_inv_revert` read as a statement about the code |
| H-C-PATHS | **The paths to the commit and the reads of the measures.** C4's table is every path from the test to the commit under the covered settings of (c), and C1 is every read of the measures. On a ladder accept the verdicts are read at the tested vector `XSL2` (IG:823), and the committed point is `post` of the stepped vector at the SAME rung; between the verdict and the commit nothing writes `DXSL`, `alpha`, `alphap`, `alphad` except the recovery dispatch. **Evaluability:** the plain row (`CodeLadder`, read by the plain `Commit`/`LRun` forms: `tail_lrun`, `tail_no_cycle`, `tail_theorem1`, `tail_theta_tendsto`) has no evaluability test, so a rung the code rejects as un-evaluable but the merged test would accept violates (iii); the A-7 and stricter rows (`CodeLadderK`) read evaluability through `AccG`. **Round-off slack:** the default code relaxes (18) and (20) (WB06 §3.10); at a step for which one of these tests holds only through the slack (iii) does not hold, and the tail schemas say nothing about a tail with infinitely many such steps. **Undamped key:** both rows require `pre = stepped …`, which hard-codes `ipm.undamped_bound_multiplier_step` on (the default). [R, grep of IS:5619-6401] | IG:811-891, 823, 1186-1291; IS:6401-6412, 6450-6496 | yes: **TRACE @ IG:823** (the accepted rung's hash of `(x, s, r)`) and **TRACE @ IS:6496** (the committed `(x, s, r)`): equal on a commit at which no relaxation fired; **static census** of IS:5619-6401 per re-pin | `commit_conform` read as a statement about the code; the tail schemas' `hpath` (`CodeLadder`, `CodeLadderK`): (iii) of `tail_lrun`, `tail_lrunA7`, `tail_lrunGated` and every schema applied to them |
| H-RELAX-FIN | **Finitely many relaxations in the final phase.** From the start `a` of the final barrier phase, only finitely many commits run `relax_tiny_slacks`. The code enforces no bound: no counter, no cap. [EMPIRICAL] | IS:6480-6496; BM:100-125 | NOT ASSERTABLE: an existence claim over an infinite run. Evidence: a **TRACE @ IS:6494** counting the relaxations per phase (registered for v0.2.4 with the relaxation counter) | `RelaxFin`, `relaxFin_hlast`, `tail_clamp_only_of_relaxFin`, `tail_ladder_is_trial_of_relaxFin`; `hlast` of every tail schema |
| H-MU-FIN | **One μ from some iterate on.** There is a `K` from which the barrier parameter that the code tests and commits at (`step_mu`) does not change: finitely many μ-events and finitely many nested entries and returns in the solve. (a) bounds the μ-events per phase and per nested episode, but not the number of returning episodes, which only the iteration budget limits under `ipm.line_search_alpha_min` (A7 of the statements note), so (a) does not give it. `RelaxFin` presupposes it. [EMPIRICAL] | IS:1761-1762, 1904-1906, 5162, 5224; IG:3129-3130 | NOT ASSERTABLE: an existence claim over an infinite run. Evidence: the μ-event count (`ipm-barrier-governor.md` BG-10's TRACE) and a count of nested entries and returns | `hμfix` of every tail schema (`tail_lrun`, `tail_lrunA7`, `tail_lrunGated` and the schemas applied to them) |
| H-TAIL-LADDER | **Only ladder accepts from `K` on.** Every commit from `K` on is a ladder accept: no SOC accept, tiny step, watchdog relaxed step, revert or cancel, soft step, non-finite rollback, nested entry or nested return. It packs, for the tail, H-TINY, H-WD-FIN and H-SOFT-FIN of the merged statements, and their SOC and nested analogues. [EMPIRICAL] | IG:1186-1291 (ladder), 1263-1271 (tiny), 1318-1329 (SOC), 1951-2026 (watchdog); IS:6049-6072, 2229-2318 (soft), 3953-3957 (rollback), 1761-2043 (nested) | NOT ASSERTABLE: a claim about every commit of an infinite tail. Evidence: the per-iteration commit label (`ipm-driver-conformance-labels.md`) and the count of non-ladder labels per phase | the shape of `hpath` (`CodeLadder`, `CodeLadderK`): (ii) of every tail schema |

**Counts: 6 rows (3 assertable, 3 not assertable).**

## NOT promised

- **That relaxations stop**, that μ settles, or that the tail is ladder-only. These are the three
  NOT ASSERTABLE rows; every tail schema is conditional on them.
- **That a solve converges.** The tail schemas are conditional schemas (PROCESS rule 3).
- **That the stored filter is re-measured at a relaxation.** It is not (finding F5); the run
  statements are applied on the tail after the last relaxation only.
- **That tested and committed measures are equal on a relaxed commit.** Only θ is equal; φ_μ is
  at most the tested value (`commit_conform`).
- **That a commit from a restored point keeps `r`.** At `907091f84` it restores `r` (finding
  F3: a defect at `d1b883faf`, fixed at `62980eda2` for the rollback and `15df022b0` for the
  watchdog revert and cancel), and so ends a stretch when a relaxation fired since the snapshot.

# CONTRACT SHEET — filter line-search termination (absolute units, first-trial SOC)

STATUS: every result named below is proved in Lean; statements APPROVED 2026-12-16 with decisions
(a)–(g) (decided 2026-12-16; the statements note's (a)–(g)); **reviewed 2026-12-17** (PROCESS rule 2). There is NO code pin: no file, line or constant of hven
is cited, and this sheet claims nothing about any code. It maps each hypothesis or conclusion to
the shape of the assert or test an implementation would carry, or marks it not code-assertable.
Statements: `proofs/lean/notes/ipm-ls-termination-statements.md`. Modules:
`GlobalizationProofs/IpmLineSearchTermination.lean`, `GlobalizationProofs/IpmLineSearchConsistency.lean`.
Exact reals throughout (rule 7): every comparison below is exact in Lean and rounded in C++; each
assert shape must say which tolerance it uses. In particular `Jmin` is a real-arithmetic count,
and the code computes the rungs `α_max·r^j` by repeated multiplication, so a count assert needs a
rule for the boundary rung (compute the bound with the same loop, or allow one rung of slack).

| Hypothesis / conclusion | Assert or test shape | Assertable? |
|---|---|---|
| `ls_terminates_flooredRule`: points ≤ `1 + p_max + Jmin(floor)`; `ls_capped_floored` (rung cap `N ≥ 1`): rungs ≤ `min(1 + Jmin(floor), N)`, points ≤ `p_max + min(1 + Jmin(floor), N)` | per line search, count the LADDER RUNGS evaluated (the first trial included, SOC points not counted, eval-error rejections counted) and assert ≤ `1 + J` and ≤ the cap `N`, `J` the number of rungs `j ≥ 1` with `α_max·r^j ≥ floor`; count every evaluated point (rungs and SOC points) and assert ≤ `p_max + min(1 + J, N)` | yes (counter; boundary-rung rounding as above) |
| `ls_cap_dead`, `ls_cap_dead_default`: `1 + Jmin(floor) ≤ N` ⟹ the cap never fires | a configuration check: with `r = 1/2`, `α_max ≤ 1` and the floor `10⁻¹²`, `J ≤ 39`, so a rung cap `N ≥ 40` (e.g. `100`) never fires; a test asserting no cap exit under that configuration | yes (configuration check / test) |
| `LSOut.restore`: restore only after the α_min test | a restoration request from the line search is preceded by: the first trial rejected, every SOC trial rejected (or SOC skipped by the gate), every evaluated rung rejected, and the next rung STRICTLY below `α_min`, which is NOT evaluated; the first trial `α_max` is never compared with `α_min` | yes (trace of the line search) |
| `lsOut_restore_hrej` (bridge to `Commit.restore` `hrej`) | same trace check: every rung `≥ α_min`, and the first trial, were rejected | yes |
| `lsOut_restore_theta_pos` (UN-FLOORED (18)/(23) only) vs `floored_restore_at_feasible` | for the FLOORED rule, `θ > 0` at a restoration request is NOT implied: no assert `θ > 0` may be placed on a floored restore request; consumers of the request must handle `θ = 0` (or the floor must be bypassed at `θ = 0`). A regression test: smooth data with `θ = 0`, a descent slope, and an Armijo window below the floor reaches restoration | test (the countermodel is RULE-LEVEL, not a code path) |
| SOC rule (`SocReached`, decision (a), and the SOC-vocabulary decision, both 2026-12-16) | SOC only at the first trial (`l = 0`), only when `θ(x(α_max)) ≥ θ(x)`, at most `p_max` corrections, none at `p_max = 0`; each continuation needs the previous corrected point rejected (for ANY reason, the filter test included — hven's behaviour as stated on 2026-12-16, not read from code for this sheet) and `θ ≤ κ_soc·θ_old` | yes |
| `soc_one_trial_htype_A57` | ONLY under the stricter A-5.7 rule (a filter rejection of a corrected point aborts SOC): when the switching condition fails at `α_max` and `κ_soc ≤ 1 − γ_θ`, at most one SOC trial. Under the main rule this does NOT hold (`soc_two_trials_htype_main`), so no such assert for a loop that continues after a filter rejection | yes, A-5.7 rule only |
| eval error (decision (c), 2026-12-16) | an un-evaluable trial is counted as a rejected rung and the search continues with the next rung | yes (trace) |
| `hαtop` (`0 < α_max`) | the first trial is positive | yes |
| `hfl`, `hfloor` (`0 < floor ≤ α_min`) | the floor is positive and `α_min ≥ floor` at every test | yes |
| rule 8: `α_min` on the absolute slope | `α_min` is computed from the same absolute slope `gᵀd` the switching test and the Armijo model read, and compared with the ABSOLUTE rung `α_max·r^j` | yes (recompute and compare) |
| `hwin` (the window), `window_at_feasible`'s IL7 rows and margin | every step in `(0, ᾱ]` is acceptable | NOT assertable (a property of the problem near the iterate); conditional schemas only |
| `lsOut_ladder_commit` | a first-trial or rung accept is a `Commit.ladderF/H` step (the reviewed sheet `ipm-v021-targets.md` rows apply); an SOC accept is NOT covered here; it is a `CommitS.socF/socH` commit (`SocCommit.lsOut_commitS`; rows in `ipm-v021-targets.md` (c)) | as in `ipm-v021-targets.md` |
| cap modelling (`LSOutCap`, rung semantics, corrected 2026-12-16) | when the cap fires at rung `N ≥ 1`, exactly `N` rungs (`0..N−1`) were evaluated, plus the SOC points at rung `0`; at the same rung the `α_min` test runs BEFORE the cap test, so a rung below `α_min` at index `N` ends in restoration, not in the cap | yes (counter / trace) |

Not covered (from the statements note): the watchdog, the tiny step, soft restoration, μ updates
and the filter reset, the `α_max` computation, filter augmentation after the search, which α A-7
reads after an SOC accept, the restoration phase itself, the floor's and the cap's values.

## Repair round 2026-12-17 (reviewed 2026-12-17; code pin `a0a8f9b14`)

Module `GlobalizationProofs/IpmV021Gate.lean` cites code; rows for its hypotheses and for the
F3 evaluability clauses. Exact reals; the code's comparisons are floating point (rule 7).

| Hypothesis / conclusion | Assert or test shape | Assertable? |
|---|---|---|
| the gate (`gswitching (some θmin)`; `accPt_gated_iff`, `acceptable_gated_iff`) | an f-type accept (first trial, rung or corrected point) happens only with `θ(x_k) ≤ θ_min` at the CURRENT iterate and (19) true; above θ_min every accept is by (18) (`ipm_solver_globalization.cpp:2219-2224`, `:2298-2315`). [Repair round 2: the clause "and augments the filter" was wrong (A-7 is a separate test) and is struck; see the repair-round-2 section and `ipm-v021-targets.md` (d).] | yes (trace: record `θ_k`, θ_min and the accept type) |
| `0 < θmin`, one constant per barrier subproblem | `θ_min > 0` when the switching test reads it, and unchanged between two reads in one phase under `ipm.line_search_alpha_min` (μ events and restoration returns keep it: `ipm_solver.cpp:1250`, `:1256-1258`; `ipm_solver_globalization.cpp:2170-2176`, `:2260-2264`) | yes (debug assert / test) |
| (23) reads the same θ_min (`lsOut_restore_theta_pos23_gated`, `alphaMin23_of_le`) | the α_min third term is present iff `θ ≤ θ_min` with the switching test's θ_min (`:2516`) | yes (recompute and compare) |
| F3: `SocReached` first-trial evaluability (`no_soc_after_eval_error`, `commitS_eval_error`) | after an evaluation error at the first trial, no correction is attempted (SOC step counter unchanged) and the ladder continues at rung 1 (`:1242-1256`; `soc.h:49-55`) | yes (test with an injected evaluation error) |
| F3: corrected point evaluability (`LSOut.soc`'s `hacc.1`, `CommitS.socF/socH` `hev`) | an un-evaluable corrected point is never accepted and no further correction follows it (`:1807-1811`, `:1819-1825`, `:1747-1748`; `soc.h:72-77`) | yes (test with an injected evaluation error at the corrected point) |
| ~~hypotheses of `v021SG_*` / `v021G_theorem2` other than the gate~~ (theorems REMOVED in repair round 2; their successors are `IpmV021A7`'s, rows in `ipm-v021-targets.md` (d); the stricter update's, `ipm.filter_augment_above_theta_min` (experimental key 27, off by default), are `IpmV021Gated`'s, rows in `ipm-v021-targets.md` (e), pinned at code commit `b9d121bbd`: `src/ipm/ipm_solver.cpp:1269-1278` selects the rule, `src/ipm/ipm_solver_globalization.cpp:2304-2341` and `:2707-2711` are the accept and augment logic) | — | — |

## Repair round 2 2026-12-17 (reviewed 2026-12-17; code pin `f17626a06`)

| Hypothesis / conclusion | Assert or test shape | Assertable? |
|---|---|---|
| N1: `AccE` (an un-evaluable trial is a rejected trial; every `LSOut` acceptance is `AccE`) | an `EvaluationError` at a ladder trial is never followed by an accept of that trial (`ipm_solver_globalization.cpp:1245-1255` @ `f17626a06`) | yes (test with an injected evaluation error at a rung) |
| N3: `socθold` at `p = 1` is θ of the FIRST TRIAL (WB06 A-5.5 prints `θ(x_k)`) | the first `κ_soc` test compares the first correction's θ with `theta_at_first_rejection` (`:1834`, `soc.h`; Ipopt `TrySecondOrderCorrection`) | yes (trace) |
| `lsOut_ladder_commit`, `lsOut_commitS`: coherence `hcoh` (an acceptable trial is evaluable) | a trial the test would accept was evaluable — it quantifies over untried steps, so it is NOT assertable (the test of a tried step reads its measures, so the tried steps satisfy it; the model's acceptance is a predicate on a total measure, which makes it a hypothesis, not a model fact) | NOT assertable as stated (as `contracts/ipm-v021-targets.md` (d) says of `hcoh`) |

# Contract sheet: `Soc`, the IPM second-order-correction procedure

Code pin `907091f84` (re-anchored 2026-12-17 from `d1b883faf`, itself re-pinned from `f651ed1f8`; per-row triage below; the re-anchor is recorded in `README.md`, IPM section). Status: P0,
REVIEWED 2026-12-17 (with P1). Abbreviations are in `README.md` (IPM section); the paths are
unchanged at `907091f84`.

**Covered settings at `907091f84`.** As in `ipm-trial-evaluation.md`, with
`max_second_order_corrections > 0` (its default is now 4, OPT:243). Row ids carry their class;
OBSOLETE and SUPERSEDED rows are one line each, after the table.

**What moved.** Under `ipm.line_search_alpha_min` the correction procedure
(`SocRecovery::correct_first_trial`) runs **inside the main ladder**, right after a rejected first
trial (IG:1313-1330; wired at IS:3754-3757), not as a recovery-chain link after the whole ladder:
the chain's SOC link returns `kAcceptAsIs` at once (IG:1632-1633). Each corrected point is tested
once, at its own fraction-to-boundary step, against the original first step and slope. The rule
itself (trigger, continuation, the corrected point's tests, its evaluability) is covered by merged,
reviewed results: `SocReached` and `CommitS.socF` / `socH` (`IpmV021Soc`, rows in
`ipm-v021-targets.md` (c)), the SOC rows of `ipm-ls-termination-targets.md`, and its repair-round
rows `no_soc_after_eval_error`, `commitS_eval_error`. This sheet keeps only the code facts those do
not state.

## Scope

`SocRecovery::correct_first_trial` (IG:1639-1849) and its policy helpers (ISOC:49-123), as the
main ladder runs them. The loop and its tests are **transcribed** (`socLink`, `socGo` in the P1
statements, to be re-done); the oracle part is the per-correction answer: whether the back-solve
gave a finite direction (KD-9), the corrected trial's answer (TE rows), and whether the
accumulation evaluation succeeded (TE-9).

## Lean signature (text; transcription in the P1 scratch, to be re-done)

```lean
inductive SocCorr
  | nonfiniteDir                                        -- IG:1748-1749
  | dir (trial : Rung) (accumOk : Bool)                 -- the one corrected trial; IG:1821-1827

-- socOracle constrains one answer per correction; the loop itself is a function of the answers:
def socLink (cfg : Cfg) (i : ChainIn) (a : ChainAns) (A : AccS) : SubRes   -- IG:1639-1849
def socGo   (cfg : Cfg) (cur : Meas) (ans : ℕ → SocCorr) : ℕ → ℕ → ℝ → SubRes → SubRes
def socOracle (i : SocIn) (a : SocCorr) : Prop := SC_3 i a ∧ SC_4 i a ∧ SC_6 i a
```

## C++ anchors (verified at `d1b883faf`, re-anchored to `907091f84`)

- Construction: IS:1339-1350 (built iff `max_second_order_corrections > 0`, IS:1342;
  `soc_link_` IS:1344); early wiring IS:3754-3757; the ladder's call IG:1313-1330; the chain link
  IG:1623-1637 (`kAcceptAsIs` under the key, IG:1632-1633); `ChainedRecovery` IG:2048-2074.
- Procedure: IG:1639-1849 (narrowing `const int max_soc` IG:1645; nested refusal IG:1654-1655;
  trigger IG:1668-1673; snapshot IG:1678-1686; seed IG:1696-1717; reference step and slope
  IG:1723-1736; correction lambda IG:1738-1830; loop IG:1834-1835; restore IG:1837-1847).
- Policy: `soc_should_trigger` ISOC:49-56; `soc_should_continue` ISOC:72-77; `soc_run_loop`
  ISOC:108-123; constant `kSocViolationDecrease = 0.99` ISOC:21.
- Commit helper: IG:1572-1580.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| SC-1 · CHANGED | **Presence and place.** The procedure exists iff `max_second_order_corrections > 0`. Under the key it runs only from the main ladder in `compute_step`, after rung 0 was judged and rejected, when `!single_trial_` and no watchdog window is open (IG:1313-1314; `ctx.in_watchdog_` IS:5564); never on a capped iteration (KD-8) and never inside a nested phase (IG:1654-1655). Its `kRetry` ends the ladder with that step accepted; its `kAcceptAsIs` resumes the ladder at rung 1. In the recovery chain the SOC link returns `kAcceptAsIs` without acting (IG:1632-1633), so `ChainedRecovery` passes to the extended link (inert, IG:1867-1868) and resolves nothing. [R] | IS:1339-1350, 3754-3757, 5564; IG:1106-1112, 1313-1330, 1632-1633, 1654-1655, 1867-1868, 2048-2074 | yes: **UNIT** on `ChainedRecovery` with the key set (no link resolves); **TRACE @ IG:1318** | `chainShape`; `chainRun` (`.chained`); `ladderGo` (a new SOC arm at rung 0); `StepIn.wf`'s SOC clause (`LadderIn.socOn` only with `soc > 0`, outside a nested phase, no watchdog window open, off the capped path; completed 2026-12-17) |
| SC-3 · CHANGED | **Seed.** One evaluation of the constraints at `XSL + DXSL` (the first trial's point, on the FTB-scaled direction; the cap never applies, SC-1). Un-evaluable → `kAcceptAsIs`, one log entry, no correction, `α`/`DXSL` untouched. Under the key the seed is `c_soc = α_{k,0}·c_k + c(x_k + α_{k,0} d_k)` with `α_{k,0} = primal_step_fraction(alphap, alphad)` (IG:1713-1715; Waechter-Biegler 2006 (27)). [R] | IG:1696-1717 | yes: **TRACE @ IG:1700** | `ChainAns.socSeedOk`; TE-12 |
| SC-4 · RE-ANCHORED | **Correction direction.** Correction `k` back-solves the live factorization with the constraint block replaced by `c_soc` (opaque); a non-finite `dsoc` ends the loop (`(false, +∞)`, and `+∞ ≤ 0.99·prev` is false). [R] | IG:1741-1749; ISOC:72-77 | yes: **TRACE @ IG:1748** | `SocCorr.nonfiniteDir` |
| SC-5 · CHANGED | **Re-scaling.** `dsoc` gets the far-slack recovery, the bound-multiplier direction recomputed from its own unscaled `dx` (this **writes `dz`**), and the FTB re-scale at the iteration's τ under the guard `ic > 0 ∨ bounds` (no nested case arises); this **mutates `alphap`/`alphad`**. [R] | IG:1750-1780 | yes: **TRACE**: `alphap`, `alphad`, `dz` hash per correction | design correction 6 (obsolete under the key: no correction runs on a capped iteration) |
| SC-6 · CHANGED | **The corrected trial is tested once.** Each correction calls `run_acceptance_backtrack` on `dsoc` with a fresh `IpmIterate` and `single_trial_` set: one trial at α = 1 on the FTB-scaled `dsoc` (`α^soc` = its primal fraction), tested with the step length `α_{k,0}` and the original slope per unit step (`soc_reference_step_`, `soc_reference_slope_`, IG:1723-1736, 1792-1801; IG:1204-1210). Its acceptance test mutates the threaded acceptance state and an un-evaluable corrected point logs one eval error, exactly as a main rung does. [R] | IG:1204-1210, 1223-1226, 1723-1736, 1792-1801 | yes: **TRACE**: the corrected trial carries the context tag `SOC/k` (labels file) | `socGo` (`absorb`); `chain_trace`; IF-1 (SOC tests are `AccEv.test` events); the merged `CommitS.socF` / `socH` (`hm`, `hsw`, `harm`) |
| SC-7 · CHANGED | **Accept.** An accepted corrected trial commits `DXSL := dsoc`, `α := α_soc` (1 under the key), `Citer.accepted := true`, copying `ls_iters`/`merit_val` (IG:1803-1805, 1572-1580); `alphap`/`alphad` and `dz` stay the corrected step's. The main ladder then sets `Citer.soc := true` and returns accepted (IG:1324-1328). The step is a ladder accept, so the dispatch calls `notify_step_accepted` (IS:6127-6135), unlike the `f651ed1f8` chain path. [R] | IG:1324-1328, 1572-1580, 1803-1805; IS:6127-6135 | yes: **TRACE @ IG:1804**: `(k, α_soc)` | `socAccept`; `notify_iff_plain_accept`; `rescue_fed_not_notified` (no longer a rescue) |
| SC-10 · CHANGED | **Frame on failure.** On any return other than `kRetry`, `DXSL` and the ladder's `α` are exactly as rung 0 left them; `alphap`/`alphad` and, with bounds, `dz_lower`/`dz_upper` are restored from the snapshot (IG:1678-1686, 1837-1847). The ladder then tests rung 1 on the original direction. [R] | IG:1572-1580 (the only writer of `DXSL`/`α`), 1678-1686, 1837-1847; IG:1316, 1324-1325 | yes: **ASSERT @ IG:1848**: `alphap`, `alphad`, `DXSL` and `dz` hashes unchanged on non-`kRetry` | `ladderGo` (rung 1 after a failed correction) |
| SC-11 · RE-ANCHORED | **Totality.** For every correction the back-solve and the evaluations return some answer, or the solve throws (out of the model). [I] | IG:1738-1830 | **NOT ASSERTABLE** (as TE-11, KD-12) | rule 5 consistency model |

- **SC-2 · SUPERSEDED** by `SocReached` (SOC only after a rejected first trial with
  `θ(x(α_max)) ≥ θ(x)`; the SOC rule row of `ipm-ls-termination-targets.md`) and
  `no_soc_after_eval_error` (its repair-round rows: an un-evaluable first trial runs no correction).
  The code is unchanged: ISOC:49-56, IG:1668-1673, 1250-1257.
- **SC-8 · SUPERSEDED** by `SocReached`'s continuation rule (a rejected corrected point, for any
  reason, and `θ ≤ κ_soc·θ_old`) and the N3 row (`θ_old` at `p = 1` is the first trial's θ) of
  `ipm-ls-termination-targets.md`; `commitS_eval_error` covers an un-evaluable corrected point.
  Code: IG:1808-1829, ISOC:72-77, 108-123. The accumulation `c_soc := α^soc·c_soc + c(x_soc)` at
  the tested point (IG:1821-1828) feeds only the opaque direction (SC-4).
- **SC-9 · SUPERSEDED** by `SocReached` (at most `p_max` corrections) and `ls_terminates_flooredRule`
  (points ≤ `1 + p_max + Jmin`). Code: ISOC:108-123 (`soc_steps` +1 per correction attempted).

**Counts: 11 ids. Live rows 8 (7 assertable, 1 not assertable). By class: 0 unchanged,
2 re-anchored, 6 changed, 0 obsolete, 3 superseded.**

## NOT promised (condition 4)

- **That a correction reduces the violation**, is accepted, or that the procedure ever returns
  `kRetry`.
- **A finite `dsoc`**, or any relation between `dsoc` and `DXSL`.
- **That the corrected trial points differ from the main ladder's.** The model tags them
  `DirTag.soc k`; it never claims they are distinct points.
- **Anything about SOC under the classic path** (`drives_classic_path`, squared-ℓ2 θ, IG:1669-1671):
  out of P1.
- **Anything about SOC with the key off** (the chain-link order of the `f651ed1f8` sheet).
- Dropped at this re-pin: "that `c_soc` is the corrected constraint block in nested mode" (no
  correction runs inside a nested phase, IG:1654-1655) and "that the SOC commit respects the
  post-rollback step cap" (no correction runs on a capped iteration, SC-1).

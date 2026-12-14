# Contract sheet: `Soc`, the IPM second-order-correction link

Code pin `f651ed1f8`. UNREVIEWED (P0). Abbreviations are in `README.md` (IPM section).

## Scope

`SocRecovery::on_step_rejected` (IG:1384-1531) and its policy helpers (ISOC:49-104), as consumed
by the recovery chain. The loop and its tests are **transcribed** (`socLink`, `socGo` in the P1
statements); the oracle part is the per-correction answer: whether the back-solve gave a finite
direction (KD-9), that direction's `dd`, the inner ladder's rung answers (TE rows), and whether the
accumulation evaluation succeeded (TE-9).

## Lean signature (text; transcription in the P1 scratch)

```lean
inductive SocCorr
  | nonfiniteDir                                        -- IG:1452-1453
  | dir (dd : ℝ) (inner : ℕ → Rung) (accumOk : Bool)    -- dsoc's dirderiv; inner rungs; IG:1510-1514

-- socOracle constrains one answer per correction; the loop itself is a function of the answers:
def socLink (cfg : Cfg) (i : ChainIn) (a : ChainAns) (A : AccS) : SubRes   -- IG:1384-1531
def socGo   (cfg : Cfg) (cur : Meas) (ans : ℕ → SocCorr) : ℕ → ℕ → ℝ → SubRes → SubRes
def socOracle (i : SocIn) (a : SocCorr) : Prop := SC_3 i a ∧ SC_4 i a ∧ SC_6 i a ∧ SC_8 i a
```

## C++ anchors (verified at `f651ed1f8`)

- Construction: IS:1256-1266 (built iff `max_second_order_corrections > 0`); first link of
  `ChainedRecovery` (IG:1674-1676).
- Link body: IG:1384-1531 (narrowing `const int max_soc` IG:1391; trigger IG:1409-1413; seed
  IG:1429-1440; correction lambda IG:1442-1518; loop IG:1520-1521; restore IG:1523-1529).
- Policy: `soc_should_trigger` ISOC:49-56; `soc_should_continue` ISOC:62-67; `soc_run_loop`
  ISOC:91-104; constant `kSocViolationDecrease = 0.99` ISOC:21.
- Commit helper: IG:1324-1332.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| SC-1 | **Presence and order.** The link exists iff `max_second_order_corrections > 0` and is tried before extended backtracking inside `ChainedRecovery`; a link answer other than `kAcceptAsIs` ends the chained walk with depth `kRecoveryDepthSoc`. [R] | IS:1256-1266; IG:1674-1687 | yes: **UNIT** on `ChainedRecovery` with scripted links | `chainShape`; `chainRun` (`.chained`) |
| SC-2 | **Trigger (transcribed).** SOC runs only if `first_rejection_iter = 0 ∧ θ_first ≥ 0 ∧ θ_first ≥ θ_c`, with `θ_c = ‖RHS.tail(ncons)‖₁` on the generic path. `θ_first` is written only by a judged rejection (TE-3), so an un-evaluable rung 0 disables SOC. [R] | IG:1409-1413; ISOC:49-56; IG:1058-1065, 1088-1091 | yes: **UNIT** on `soc_should_trigger` (θ = −1, θ = θ_c, θ < θ_c) | `socLink`; `soc_needs_judged_rung0` |
| SC-3 | **Seed.** One evaluation of the constraints at `XSL + DXSL` (α = 1 on the FTB-scaled, capped direction). Un-evaluable → `kAcceptAsIs`, one log entry, no correction, `α`/`DXSL` untouched. [R] | IG:1429-1440 | yes: **TRACE @ IG:1433** | `ChainAns.socSeedOk`; TE-12 |
| SC-4 | **Correction direction.** Correction `k` back-solves the live factorization with the constraint block replaced by `c_soc` (opaque); a non-finite `dsoc` ends the loop (`(false, +∞)`, and `+∞ ≤ 0.99·prev` is false). [R] | IG:1444-1453; ISOC:62-67 | yes: **TRACE @ IG:1452** | `SocCorr.nonfiniteDir` |
| SC-5 | **Re-scaling.** `dsoc` gets the far-slack recovery and the FTB re-scale under the same guard as `compute_step`; this **mutates `alphap`/`alphad`**. The post-rollback `step_cap` is not applied. [R] | IG:1456-1478 | yes: **TRACE**: `step_cap` and `‖α·dsoc‖∞` vs the capped main step | design correction 6 (none in P1 theorems) |
| SC-6 | **The inner ladder is the real ladder.** Each correction re-runs `run_acceptance_backtrack` on `dsoc` with a fresh `IpmIterate`: its acceptance tests mutate the (threaded) acceptance state and its un-evaluable rungs log eval errors, exactly as main rungs do. [R] | IG:1489-1492; IG:999-1095 | yes: **TRACE**: the inner rungs carry the context tag `SOC/k` (labels file) | `socGo` (`absorb`); `chain_trace`; IF-1 (SOC tests are `AccEv.test` events) |
| SC-7 | **Accept.** An accepted inner ladder commits `DXSL := dsoc`, `α := α_soc`, `Citer.accepted := true`, copying `ls_iters`/`merit_val`, and returns `kRetry`. No `notify_step_accepted` follows (IS:4955 is the else-branch). [R] | IG:1494-1496, 1324-1332; IS:4887-4890, 4955 | yes: **TRACE @ IG:1495**: `(k, α_soc)` | `socAccept`; `notify_iff_plain_accept`; `rescue_fed_not_notified` |
| SC-8 | **Reject and continue (transcribed).** After a rejected correction: `θ := trial_iter.theta_at_first_rejection`; `θ < 0` ends the loop; the accumulation evaluation at `α_soc` on `dsoc` ends it if un-evaluable (one log entry); otherwise `c_soc := α_soc·c_soc + c(·)` and the loop continues iff `k + 1 < max_soc ∧ θ ≤ 0.99·prev`, with `prev := θ`. [R] | IG:1499-1517; ISOC:62-67, 91-104 | yes: **UNIT** on `soc_run_loop` with a scripted primitive | `socGo` |
| SC-9 | **Bound.** At most `max_soc` corrections; `soc_steps` +1 per correction attempted (accepted or not). [R] | ISOC:91-104 | yes: **ASSERT @ IG:1521**: `soc_steps` delta ≤ `max_soc` | `socGo` fuel |
| SC-10 | **Frame on failure.** On any return other than `kRetry`, `DXSL` and `α` are exactly as the main ladder left them; `alphap`/`alphad` are restored from the snapshot. [R] | IG:1418-1419, 1523-1529; IG:1324-1332 (the only writer of `DXSL`/`α`) | yes: **ASSERT @ IG:1530**: `α`, `DXSL` hash unchanged on non-`kRetry` | `exhaust_commit_*` (SOC never changes the fallback α) |
| SC-11 | **Totality.** For every correction the back-solve and the evaluations return some answer, or the solve throws (out of the model). [I] | IG:1442-1518 | **NOT ASSERTABLE** (as TE-11, KD-12) | rule 5 consistency model |

**Counts: 11 rows. 10 assertable, 1 not assertable.**

## NOT promised (condition 4)

- **That a correction reduces the violation**, is accepted, or that SOC ever returns `kRetry`.
- **A finite `dsoc`**, or any relation between `dsoc` and `DXSL`.
- **That the corrected trial points differ from the main ladder's.** The model tags them
  `DirTag.soc k`; it never claims they are distinct points.
- **That `c_soc` is the WB06 corrected constraint block in nested mode.** `eval_trial_constraints`
  skips the elastic shift (TE-9) while `RHS.tail` carries `r̃`; the accumulation mixes the two.
- **That the SOC commit respects the post-rollback step cap** (SC-5).
- **Anything about SOC under the classic path** (`drives_classic_path`, squared-ℓ2 θ, IG:1409-1411):
  out of P1.

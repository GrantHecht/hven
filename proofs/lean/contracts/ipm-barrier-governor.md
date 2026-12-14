# Contract sheet: `Gov`, the barrier governor's μ and μ-event bit (O-4)

Code pin `f651ed1f8`. UNREVIEWED (P0). Abbreviations are in `README.md` (IPM section).

## Scope

As far as μ-events feed the filter-reset epochs and μ feeds the ladder and the watchdog: the
per-iteration governor call (IS:4336-4456), the monitored governor's `decide` (IG:2367-2416) and
`update_barrier` (IG:2429-2462), the classic free governor (IG:1218-1268), and the nested-phase
monotone route (IG:1278-1316). The μ values themselves are oracle outputs; only their **event
discipline** and **placement** are contract.

## Lean signature (text)

```lean
structure GovOut where
  μ'     : ℝ        -- the governor's new μ (or the old one when no update ran)
  event  : Bool     -- mu_event
  aux    : ℝ        -- barr_obj (+ bound barrier) written for the current point

inductive GovMode | none | tailOnly | update   -- no barrier term / no numerics / a real update

def govOracle (i : GovIn) (o : GovOut) : Prop := BG_1 i o ∧ … ∧ BG_10 i o

-- P1 consumes only:  event = true  ↦  one AccEv.muReset placed before every AccEv.test of the
-- same iteration;  and  ChainIn.μ := step_mu.
```

## C++ anchors (verified at `f651ed1f8`)

- Call site and guards: IS:4354 (`mu_event := false`), 4370-4384, 4395-4428, 4442-4445; reset
  IS:4447-4456.
- Monitored: `decide` IG:2367-2416 (advance IG:2384-2391, handoff IG:2401-2409, re-entry
  IG:2376-2380); `update_barrier` IG:2429-2462; helpers IG:2312-2365; reset IG:2464-2473;
  constants MG:26-31.
- Classic free: IG:1218-1268 (flag ignored IG:1222; clamp IG:1263-1264).
- Nested monotone route: IG:1278-1316 (event IG:1293-1300).
- Validation: OCI:199-203.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| BG-1 | **At most one governor call per iteration.** With `noNum` as known at IS:4395 (the inertia ladder's verdict; the dense guard can set it later, KD-4): if `¬noNum ∧ (ic > 0 ∨ bounds)`, exactly one of the nested monotone route (`force_monotone_barrier`) or `update_barrier`; if `noNum ∧ (ic > 0 ∨ bounds)`, the barrier tail at the current μ only (no update, no event); otherwise nothing. [R] | IS:4383-4428 | yes: **TRACE @ IS:4428**: which arm ran | `nMu ≤ #iterations` (IF-1 finite-phase reading) |
| BG-2 | **Event sources (transcribed).** `event = true` only from: the monitored monotone advance with `new_mu < monotone_mu_` (IG:2384-2391); the monitored free→monotone handoff, unconditionally, with no θ gate (IG:2401-2409); the nested monotone advance with `new_mu < mu_in` (IG:1293-1300). The classic free governor never writes the flag (IG:1222); the monitored free branch routes its delegate's flag to a local (IG:2459-2461); monotone→free re-entry raises none (IG:2376-2380). [R] | IG:1222, 1293-1300, 2376-2409, 2459-2461 | yes: **UNIT** on `MonitoredBarrierGovernor::decide` and `update_barrier_monotone` | the provenance of `AccEv.muReset` |
| BG-3 | **Event placement.** `mu_event` is false at the start of each iteration and is acted on once, at IS:4454-4456 (`acceptance_->reset()`), after the governor call and **before** the main ladder (IS:4616-4643) and the chain (IS:4780). So every acceptance test of an iteration with an event sees the reset state. [R] | IS:4354, 4454-4456, 4616-4643, 4780 | yes: **TRACE @ IS:4455**: label `ACC_RESET/MU` | the order of `StepIn.events` after an `AccEv.muReset`; IF-1 |
| BG-4 | **μ bounds.** After every update μ' ∈ `[barrier_min, barrier_max]`: the free clamp (IG:1263-1264), the handoff clamp (IG:2340-2341), the Fiacco–McCormick clamp (IG:2332-2333); a monotone hold returns `monotone_mu_`, which only those set. Validation: `0 < barrier_min ≤ barrier_max`, finite. [R; I for the hold] | IG:1263-1264, 2332-2341, 2393; OCI:199-203 | yes: **ASSERT @ IS:4428**: `barrier_min <= mu && mu <= barrier_max` | none in P1 |
| BG-5 | **The ladder's and the watchdog's μ.** The ladder, SOC and the extended re-drives all run at `step_mu = nested_active ? eval_mu : μ'`; the chain is handed `step_mu` and the watchdog compares exactly that value. [R] | IS:4370, 4445, 4640, 4782; IG:1593 | yes: **TRACE @ IS:4445** | `ChainIn.μ`; `WdStub.step` |
| BG-6 | **The current point's auxiliary measure.** The governor writes `barr_obj` (and the dual gradient) at μ'; the bound barrier is added once after it (IS:4442-4443). The ladder's `cur.aux` is that value. [R] | IG:1265, 1313, 2451; IS:4442-4443; IG:1038 | yes: **TRACE @ IG:1038** | TE-6 (`cur`) |
| BG-7 | **Other resets of the acceptance state are not μ-events.** `acceptance_->reset()` is called only at IS:4455 (μ-event) and IS:7004 (phase); the two `notify_switch_to_feasibility` bodies call `reset()` internally (IG:2004, IG:2253). None of these sets `mu_event`. [R grep] | IS:4455, 7004; IG:2004, 2253 | yes: **static census** (grep per re-pin) | the completeness of the `AccEv` alphabet |
| BG-8 | **Governor resets** (phase IS:7006; nested entry IS:1559; a resume restoring the stashed μ IS:1672) clear monotone mode and the reference window; a governor reset raises no event and does not reset the acceptance state. [R] | IS:1559, 1672, 7006; IG:2464-2473 | yes: **TRACE**: monotone flag per iteration | none in P1 (F-4/F9, HELD) |
| BG-9 | **μ moves without an event in free mode.** Free μ = clamp(σ·avgcomp) changes whenever the complementarity aggregates do, with no event and no acceptance reset (design F-4). Recorded so that no theorem assumes "no event ⇒ μ fixed". [R] | IG:1166-1171, 1252-1264, 2456-2461 | yes: **TRACE**: μ per row (F-4's reproduction) | none in P1 (design (g), HELD) |
| BG-10 | **Event count.** From BG-1 and BG-3: at most one `AccEv.muReset` per iteration, so `E_μ ≤` the number of iterations with a governor call in the phase. [I, from R] | IS:4395-4456 | yes: **TRACE**: count of `ACC_RESET/MU` ≤ iteration count | IF-1's finite-phase reading |

**Counts: 10 rows. 10 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **That μ decreases**, converges, or reaches `barrier_min`.
- **That a μ-event ever occurs.** A monitored phase may stay free forever; `E_μ` is then 0 and
  the IF-1 bound is `5·(1 + Mr) + R`.
- **That an event changes μ.** The handoff event is unconditional (BG-2); its μ may equal the old one.
- **That monotone mode persists**, or any bound on the number of free↔monotone switches other
  than the iteration count.
- **That the watchdog's μ equality is meaningful across free-mode iterations.** It is exact
  `!=` on doubles (IFP-9).
- **Any relation between `event` and the acceptance verdicts** of the same iteration.

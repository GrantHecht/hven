# Contract sheet: `Gov`, the barrier governor's μ and μ-event bit (O-4)

Code pin `f6d11276a` (re-anchored 2026-12-17 from `d1b883faf`, itself re-pinned from `f651ed1f8`; per-row triage below; the re-anchor is recorded in `README.md`, IPM section). Status: P0,
REVIEWED 2026-12-17 (with P1). Abbreviations are in `README.md` (IPM section); the paths are
unchanged at `f6d11276a`. Also used here: CTX = `include/hven/detail/ipm/solver_context.h`,
REG = `include/hven/detail/core/experimental_registry.h`, SA as in the README.

**Covered settings at `f6d11276a`.** As in `ipm-trial-evaluation.md`, with `ipm.monotone_barrier`
resolving true (REG:299; it resolves false under `kClassicAdaptive` or a `kProbe` barrier mode
unless set, OCI:164-175). The solver then builds `MonotoneBarrierGovernor` whatever
`barrier_governor_mode` says (IS:1315-1316): there is no free mode. The monitored and classic
governors run only with the key off (the `f651ed1f8` sheet's subject). Row ids carry their class;
OBSOLETE and SUPERSEDED rows are one line each, after the table.

## Scope

As far as μ-events reset the acceptance state and μ feeds the ladder and the watchdog (under the
key a μ-event no longer opens a filter clear epoch: the clear budget is the phase's and survives it,
P1 statements §1B; corrected 2026-12-17): the
per-iteration governor call (IS:5081-5224), the monotone governor's `update_barrier` and `schedule`
(IG:3109-3194), the acceptance resets that follow (IS:5264-5320), and the governor resets. The μ
values themselves are oracle outputs; only their **event discipline** and **placement** are
contract. The count of μ reductions per solve is `notes/ipm-driver-v021-statements.md` (a)
(proved, REVIEWED 2026-12-17).

## Lean signature (text)

```lean
structure GovOut where
  μ'     : ℝ        -- the governor's new μ (or the old one when no update ran)
  event  : Bool     -- mu_event
  aux    : ℝ        -- barr_obj (+ bound barrier) written for the current point

inductive GovMode | none | tailOnly | update   -- no update / no numerics / a real update

def govOracle (i : GovIn) (o : GovOut) : Prop := BG_1 i o ∧ … ∧ BG_10 i o   -- BG-9 dropped

-- P1 consumes only:  an acceptance reset (μ-event, or the nested phase's μ change) placed before
-- every AccEv.test of the iteration it lands in;  and  ChainIn.μ := step_mu.
```

## C++ anchors (verified at `d1b883faf`, re-anchored to `f6d11276a`)

- Call site and guards: IS:5081 (`mu_event := false`), 5102-5118, 5136-5207; bound barrier
  IS:5221-5222; `step_mu` IS:5224; τ IS:5228; nested current measures IS:5238-5262; resets
  IS:5280-5320.
- Monotone governor: `schedule` IG:3109-3134 (event IG:3129-3130); `update_barrier` IG:3136-3194
  (no decrease IG:3143-3146; tail IG:3187-3192); `fiacco_mccormick_mu` IG:2924-2935; constants
  MG:26-31; flags MG:258-262; `reset` MG:264.
- Unreachable under the key (kept for the census): the monitored `decide` IG:2968-3023 and
  `update_barrier` IG:3036-3070; the classic free governor IG:1466-1512; the nested monotone route
  `update_barrier_monotone` IG:1526-1564; the tiny-step forced decrease IS:5165-5190 (its
  `kClassicAdaptive` arm IS:5170-5188).
- Validation: OCI:250-254. `barrier_min()`: CTX:243-248.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| BG-1 · CHANGED | **At most one governor call per iteration.** With `noNum` as known at IS:5136 (the inertia ladder's verdict; a guard can set it later, KD-4): if `¬noNum`, exactly one `update_barrier` call (under the key the governor runs with no barrier term too, IS:5136-5137; the nested monotone route is unreachable since `provides_restoration_barrier_safeguard()` is true, IS:5110-5111, MG:262); if `noNum ∧ (ic > 0 ∨ bounds)`, the barrier tail at the current μ only (no update, no event, IS:5195-5207); otherwise nothing. [R] | IS:5110-5111, 5136-5207; MG:262 | yes: **TRACE @ IS:5207**: which arm ran | `nMu ≤ #iterations` (IF-1 finite-phase reading) |
| BG-2 · CHANGED | **Event sources (transcribed).** `event = true` only from `MonotoneBarrierGovernor::schedule`, and then exactly when μ strictly decreased in the call: each loop pass assigns `fiacco_mccormick_mu(μ)` only after `!(new < μ)` fails (IG:3121-3132). No decrease on the nested phase's first update or inside an open watchdog window (IG:3143-3146, `ctx.in_watchdog_` set at IS:5160-5161). The tiny-step request is the governor's own flag here (`handles_tiny_step_flag()`, MG:259; IS:5155-5156): it forces one decrease pass, or sets the floor flag. The other sources of the `f651ed1f8` sheet (monitored advance and handoff, the nested route, and the solver's forced tiny-step decrease) are unreachable under the key. [R] | IG:3109-3146; IS:5155-5156, 5160-5161; MG:258-264 | yes: **UNIT** on `MonotoneBarrierGovernor::schedule` (held, one decrease, repeated decreases, floor) | the provenance of `AccEv.muReset` |
| BG-3 · CHANGED | **Event placement.** `mu_event` is false at the start of each iteration and is acted on once, after the governor call and **before** the main ladder (IS:5574-5606) and the chain (IS:5813): outside a nested phase `acceptance_->reset()` runs at IS:5289-5290. Inside a nested phase the line search runs at `step_mu = eval_mu`, so a μ-event's reset is **deferred** (IS:5287-5288) to the next iteration whose `step_mu` differs from the remembered history μ, where `acceptance_->reset()` runs at IS:5281-5282, before that iteration's ladder; the history μ is forgotten at every nested entry and exit (IS:1766, 1916). So every acceptance test sees a state reset since the last change of the μ it is tested at. [R] | IS:1766, 1916, 5081, 5224, 5280-5290, 5574-5606, 5813 | yes: **TRACE @ IS:5282 and IS:5290**: label `ACC_RESET/MU` with `step_mu` | the order of `StepIn.events` after an `AccEv.muReset`; IF-1 |
| BG-4 · CHANGED | **μ bounds.** Every strict decrease gives μ' ∈ `[barrier_min(), barrier_max]` (the clamp in `fiacco_mccormick_mu`, IG:2932-2933; `barrier_min()` is `opts.barrier_min`, lowered only under `ipm.gradient_scaling`, CTX:243-248). A held μ is the μ handed in, which inside a nested phase can be the entry value `μ̄ = max(μ, ‖h‖∞, ‖g+s‖∞)` (IS:1761-1762; IG:3368-3376), **not clamped** to `barrier_max` (Waechter-Biegler 2006 §3.3.1, the published choice). Validation: `0 < barrier_min ≤ barrier_max`, finite (OCI:250-254). [R] | IG:2924-2935, 3368-3376; IS:1761-1762; CTX:243-248; OCI:250-254 | yes: **ASSERT @ IS:5207**: outside a nested phase `barrier_min() <= mu && mu <= barrier_max` | none in P1 |
| BG-5 · RE-ANCHORED | **The ladder's and the watchdog's μ.** The ladder (with the corrections it runs after its first trial) and the chain all run at `step_mu = nested_active ? eval_mu : μ'`; the chain is handed `step_mu` and the watchdog compares exactly that value. [R] | IS:5224, 5593-5595, 5603-5605, 5813-5817; IG:1940 | yes: **TRACE @ IS:5224** | `ChainIn.μ`; `WdStub.step` |
| BG-6 · CHANGED | **The current point's auxiliary measure.** Outside a nested phase the governor writes `barr_obj` (and the dual gradient) at μ' (IG:3187-3192), and the bound barrier is added once after it (IS:5221-5222). Inside a nested phase both are rewritten at `step_mu` over the completed slacks, with the bound barrier and the elastic barrier at α = 0 (IS:5238-5256). The ladder's `cur.aux` is that value (IG:1166). [R] | IG:1166, 3187-3192; IS:5221-5222, 5238-5256 | yes: **TRACE @ IG:1166** | TE-6 (`cur`) |
| BG-7 · CHANGED | **Other writes of the acceptance state are not μ-events.** `acceptance_->reset()` is called at IS:5282 (nested history μ change, BG-3), IS:5290 (μ-event) and, as `reset_phase()`, at IS:8454 (phase); the two `notify_switch_to_feasibility` bodies call `reset()` internally (IG:2512 funnel, IG:2835 filter). Also outside `accTest`: `reset_barrier_history()` (IS:5301, 5317; unreachable under the key: both arms need a free mode or `ipm.acceptance_reset_on_free_mu`), `prepare_restoration_start()` (IS:6053, the filter augmented with the current iterate at a soft pre-stage, IG:2838-2844), and `notify_unchecked_step()` (IG:1268, which disarms the retraction, SA:156). None of these sets `mu_event`. [R grep] | IS:5282, 5290, 5301, 5317, 6053, 8454; IG:1268, 2512, 2611-2623, 2835, 2838-2844; SA:156 | yes: **static census** (grep per re-pin) | the completeness of the `AccEv` alphabet |
| BG-8 · CHANGED | **Governor resets** (phase IS:8456; nested entry IS:1763; nested return IS:1904-1906) set `first_update_ := true` (MG:264), so a nested phase's first update holds μ̄ (IG:3145); a governor reset raises no event and does not reset the acceptance state. [R] | IS:1763, 1904-1906, 8456; MG:264; IG:3143-3146 | yes: **TRACE**: `first_update_` per iteration | none in P1 (F-4/F9, HELD) |
| BG-10 · CHANGED | **Reset count.** From BG-1 and BG-3: at most one acceptance reset at IS:5282 or IS:5290 per iteration (the nested arm and the outer arm are exclusive), so the number of `AccEv.muReset` events is at most the number of iterations with a governor call in the phase. [I, from R] | IS:5136-5207, 5280-5290 | yes: **TRACE**: count of `ACC_RESET/MU` ≤ iteration count | IF-1's finite-phase reading |

- **BG-9 · OBSOLETE.** "μ moves without an event in free mode": the monotone governor has no free
  mode (MG:258), and every governor change of μ is a strict decrease with an event (BG-2). μ moves
  without a governor event only at a nested entry or return (IS:1761-1762, 1905), and those reset
  the acceptance state through `notify_switch_to_feasibility` / `notify_switch_to_optimality`
  (IS:1817, 1918).

**Counts: 10 ids. Live rows 9 (9 assertable, 0 not assertable). By class: 0 unchanged,
1 re-anchored, 8 changed, 1 obsolete, 0 superseded.**

## NOT promised (condition 4)

- **That μ decreases**, converges, or reaches its floor. The count bound of
  `notes/ipm-driver-v021-statements.md` (a) is a bound, not progress.
- **That a μ-event ever occurs.** A phase may hold μ forever; `E_μ` is then 0.
- **That μ stays in `[barrier_min, barrier_max]`** inside a nested phase (BG-4).
- **That a nested phase's μ-event reset lands in the same iteration** (BG-3: it is deferred).
- **That the watchdog's μ equality is meaningful across iterations.** It is exact `!=` on doubles
  (IFP-9).
- **Any relation between `event` and the acceptance verdicts** of the same iteration.
- Dropped at this re-pin: "that an event changes μ" (under the key an event is a strict decrease,
  BG-2) and "that monotone mode persists" (there is no other mode).

# Contract sheet: the dispatch's reads and the restoration interface (P1 view)

Code pin `907091f84` (re-anchored 2026-12-17 from `d1b883faf`, itself re-pinned from `f651ed1f8`; per-row triage below; the re-anchor is recorded in `README.md`, IPM section). Status: P0,
REVIEWED 2026-12-17 (with P1). Abbreviations are in `README.md` (IPM section); the paths are
unchanged at `907091f84`.

**Covered settings at `907091f84`.** As in `ipm-trial-evaluation.md`. `restoration_mode`'s
default is now `kL1Nested` (OPT:231) and `max_second_order_corrections`' is 4 (OPT:243). Several
rows below differ between the nested strategy and the proximal switch under
`ipm.line_search_alpha_min`; each says so. Row ids carry their class; OBSOLETE and SUPERSEDED rows
are one line each, after the table.

## Scope

The recovery chain's outermost link and the driver's post-ladder dispatch (IS:5732-6135) read a
handful of predicates that are neither the ladder nor the chain: the restoration strategy's state
and entry guard, the acceptable-iterate test, the eval-error window, the one-shot re-centre budget,
and the notify/reset discipline of the chain. Most rows are **transcribed predicates or static
censuses**, listed so the oracle boundary is explicit (README, "transcribed predicates"). The
restoration **iterations** (return tests, the nested exit sequence, the stall door) are P2.

## Lean signature (text)

```lean
def entryPermitted (cfg : Cfg) (θ : ℝ) (entries returned : ℕ) : Prop :=   -- IRS:101-126
  ¬ (θ ≤ guard cfg * cfg.feasTol) ∧ counted cfg entries returned < cfg.Mr
  -- guard = 1e-2 (nested, key) | 0.1 (otherwise); counted = entries − returned (nested, key)
  --                                                        | entries (otherwise)

structure DispIn where                       -- the dispatch's reads (P1 statements §6)
  noNum numeric finiteDir exhausted : Bool   -- `Dir` (KD rows)
  tinyFloor : Bool                           -- the tiny-step rule's ending (IS:5732)
  lad : LadderRes                            -- the main ladder (transcribed)
  active nestedActive recentered : Bool      -- restoration state (DP-8, DP-9)
  acceptable : Bool                          -- DP-6
  resto : RestoMode
  permitted : Bool                           -- entry_permitted at the door (DP-1, DP-2)
  softReduced : Bool                         -- TE-10

def GatedEntersC (nested : Bool) (Mr : ℕ) (es : List AccEv) : Prop := …   -- DP-3, DP-4: every
  -- `enter` permitted on the counted entries (nested: entries − returned; otherwise entries).
  -- Re-stated 2026-12-17 as `GatedEntersC` (IpmDriverModel; P1 statements §2.3).
```

## C++ anchors (verified at `d1b883faf`, re-anchored to `907091f84`)

- `entry_permitted` / `near_feasible`: IRS:91-126; constants IRS:25 (`kNearFeasibleGuardFactor`),
  IRS:33 (`kAlmostFeasibleEntryFactor`); `note_returned` IRS:130; `returned_` IRS:467.
- Entry orchestration: IS:1717-1831, IS:1835-1869. Entry hooks: IG:3202-3218 (proximal, increment
  IG:3217), IG:3258-3269 (nested base hook, IG:3268), IG:3353-3399 (nested `enter_nested`,
  increment IG:3397). Resets: IG:3220-3229 (proximal), IG:3271-3297 (nested).
- Exit protocol: IS:1887-1920 (`notify_switch_to_optimality` IS:1918); the nested return
  IS:1926-2042 (`note_returned` IS:2041).
- Dispatch: IS:5732-6135. `iterate_acceptable`: IS:105-111, 1516-1546. Re-centre: IS:2157-2163,
  6143-6144.
- Chain wiring: IS:1339-1370. Feasibility switch: IG:2080-2183. Notify: IS:6127-6135; WD:147,
  209-213; FSR:141-144. Watchdog cancel: IG:2016-2031.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| DP-1 · CHANGED | **Entry guard (transcribed).** `entry_permitted(θ)` refuses when the point is almost feasible, then when the budget is spent. Under `ipm.line_search_alpha_min` with the **nested** strategy: almost feasible is `θ ≤ 10⁻²·feasibility_tol`, and the budget counts only phases that did not return, `entries − returned < max_restoration_entries`. Otherwise (the proximal switch): `θ ≤ 0.1·feasibility_tol` and `entries < max_restoration_entries`. Both shipped strategies use the shared body (no override). A NaN θ passes the almost-feasible half (negation-unsafe), so it is refused only by the budget. [R] | IRS:25, 33, 91-126 | yes: **UNIT** (boundary at exactly each factor·tol, NaN, budget with and without returns) | `entryPermitted`; `ls_failure_needs_refusal` (renamed from `exhaust_needs_refusal`); `chain_entry_needs_exhaustion` |
| DP-2 · RE-ANCHORED | **One measure at every door.** The θ handed to `entry_permitted` is `‖RHS.tail(ncons)‖₁` of the current point at every door (IG:2118-2119; IS:4725, 5778, 5881, 6087, via `constraint_violation_l1`, IS:2056-2058) and is the θ the entry reference is built from (IS:1732). [R] | IG:2118-2119; IS:1732, 2056-2058, 4725-4727, 5778-5788, 5881-5896, 6085-6087 | yes: **TRACE**: θ at each door | `ChainIn.θc` = the dispatch's θ; outside a nested phase also the ladder's current θ and SOC's trigger θ (`StepIn.wf`, 2026-12-17) |
| DP-3 · CHANGED | **The entry counter.** `entries_` increments only in the enter hooks (IG:3217 proximal; IG:3397 nested; IG:3268 nested base hook, never called by the driver, which calls `enter_nested`, IS:1753); `returned_` increments only at the nested return (`note_returned`, IS:2041). Both are zeroed only by `reset()` (IG:3227-3228, 3295-3296), called only at the phase boundary (IS:8480). [R grep] | IG:3217, 3227-3228, 3268, 3295-3296, 3397; IS:1753, 2041, 8480; IRS:130 | yes: **static census** per re-pin | `GatedEntersC`; `enters_le_budget`, restated on the counted entries and proved (under the key a returning nested phase leaves the budget unchanged, so `nEnter ≤ Mr` fails: `enters_P0_form_fails`) |
| DP-4 · CHANGED | **Every entry is gated and notifies once.** All entries go through `dispatch_restoration_entry` (IS:1835-1869) → `enter_feasibility_restoration` (IS:1717-1831), which calls exactly one enter hook (IS:1753 or IS:1814) and exactly one `notify_switch_to_feasibility` (IS:1817). Its five callers are each preceded in the same iteration by a permitting `entry_permitted`: IS:4749 (IS:4742), IS:5793 (IS:5788), IS:5897 (IS:5896), IS:6016 (IG:2139 for the nested strategy under the key, else IG:2147), IS:6112 (IS:6085-6087 under the key, else IG:2147). Under the key a nested entry from the chain follows up to `kMaxSoftRestoIters` soft steps (IG:2135-2138), and the door at IS:6016 is skipped at an acceptable iterate (IS:6003-6015). [R] | IS:1717-1869, 4742-4749, 5788-5793, 5896-5897, 6003-6020, 6085-6116; IG:2128-2147 | yes: **ASSERT @ IS:1868**: the counted entries minus 1 `< max_restoration_entries` after the hook (DP-1's count) | `GatedEntersC` (four doors in P1, each gated by `entryPermitted` via `StepIn.wf`; the stall door IS:4749 is a P2 constructor and a named hypothesis until then) |
| DP-5 · CHANGED | **Every exit notifies once.** Every `notify_switch_to_optimality` goes through `leave_restoration` (IS:1887-1920); its callers are IS:2042 (the nested return, from IS:4293 only), IS:4348 and IS:4390 (the proximal returns), IS:4442 (locally infeasible) and IS:6561 (teardown): five routes. The nested phase's separate stall exit of the `f651ed1f8` sheet is gone; a converged phase the return test refuses tightens its tolerance once, then stops through IS:4442. [R grep] | IS:1887-1920, 2042, 4244-4309, 4348, 4390, 4442, 6561 | yes: **static census** | `AccEv.resume` and its route labels (five, not six) |
| DP-6 · CHANGED | **Acceptable iterate (transcribed).** The dispatch reads `iterate_acceptable` (IS:1544-1546): the four strict `<` tests of `Citer`'s residuals against the acceptable tolerances (IS:105-111) **and**, under `ipm.gradient_scaling` only (off by default), the caller-unit tests (IS:1516-1542). [R] | IS:105-111, 1516-1546 | yes: **UNIT** | `DispIn.acceptable` |
| DP-7 · RE-ANCHORED | **The eval-error read** at IS:5844 is TE-12's window. [R] | IS:5514, 5844 | yes (TE-12) | the dispatch's `0 < lad.uneval + o.uneval` test |
| DP-8 · RE-ANCHORED | **One-shot re-centre.** `try_recenter_elastics` succeeds iff `resto_recentered_` is false, and sets it. It is cleared on any accepted step while nested-active (IS:6143-6144), at nested entry (IS:1768) and at the phase boundary (IS:8485). [R] | IS:1768, 2157-2163, 5767, 5840-5841, 6143-6144, 8485 | yes: **TRACE**: the flag per iteration | `DispIn.recentered` |
| DP-9 · RE-ANCHORED | **Snapshot vs live restoration reads.** `nested_active` is a snapshot at IS:5102; the dispatch's `is_active()` reads (IS:5761, 5779, 5787, 5882, 5887, 5895, 5941) and the links' (IG:1930, 2112) are live; no entry or exit happens between IS:5102 and those reads (a watchdog cancel moves `XSL` only), so `nested_active → is_active()` at each of them. [R] | IS:5102-5103, 5761, 5779, 5787, 5882, 5887, 5895, 5941; IG:1930, 2112 | yes: **ASSERT @ IS:5758 and IS:5840**: `!nested_active \|\| restoration_->is_active()` | `DispIn.nestedActive`/`ChainIn.nestedActive` (`StepIn.wf`); `ls_failure_needs_refusal` (its drafted `hsnap` was dropped 2026-12-17, unread) |
| DP-10 · RE-ANCHORED | **Chain shape (transcribed).** `Noop` unless SOC or extended is on (then `Chained(soc?, ext?)`); wrapped by `Watchdog` iff `watchdog`; wrapped by `FeasibilitySwitch` iff `restoration_mode ≠ kOff`. Under the key both chained links are inert (SC-1; IG:1867-1868). [R] | IS:1339-1370 | yes: **UNIT** over the option lattice | `chainShape` |
| DP-11 · CHANGED | **Notify and reset discipline.** `notify_step_accepted` is called iff `GoodStep ∧ accepted` after the forced rejections (IS:5642-5643; the tiny-step ending forces `accepted := false`, IS:5740) and no dispatch arm ran (IS:6127-6135); a first-trial SOC accept is such an accept (SC-7). It zeroes the watchdog's consecutive count (WD:147) and the soft counter (FSR:141-144). `recovery_->reset()` runs at entry (IS:1830), exit (IS:1919) and the phase boundary (IS:8457): watchdog to `reset0`, snapshot dropped, soft counter 0 (WD:101-109, 217-225; FSR:148-151). Also: `cancel_watchdog` reverts to the snapshot and resets the watchdog state (IG:2016-2031) before an entry at IS:5781, 5889, 4728, and in the feasibility switch (IG:2129, 2155); the watchdog does not act inside a nested phase (IG:1926-1935). [R] | IS:1830, 1919, 4728, 5642-5643, 5740, 5781, 5889, 6127-6135, 8457; IG:1926-1935, 2016-2031, 2129, 2155; WD:101-109, 147, 209-225; FSR:141-151 | yes: **TRACE**: the watchdog count and soft counter per iteration | `ChainSt` evolution; `notify_iff_plain_accept` |
| DP-12 · RE-ANCHORED | **Retraction census.** `retract_last_acceptance` is called only at IS:3963, inside the rollback. [R grep] | IS:3963 | yes: **static census** | `AccEv.retract`; `nRetract ≤ #rollbacks` |
| DP-13 · RE-ANCHORED | **The kGiveUp arm is unreachable.** No link returns `kGiveUp`: Noop, SOC, extended, chained, watchdog and feasibility-switch return only the other four actions. [R] | NR:39; IG:1623-2183; IS:6119-6122 | yes: **static census**; the arm throws `logic_error` if reached | `dispatch`'s `giveUp` leaf (a lemma: never produced by `chainRun`) |

**Counts: 13 ids. Live rows 13 (13 assertable, 0 not assertable). By class: 0 unchanged,
7 re-anchored, 6 changed, 0 obsolete, 0 superseded.**

## NOT promised (condition 4)

- **That entry is ever permitted**, or that restoration, once entered, returns (P2, and only as
  run hypotheses).
- **That `iterate_acceptable` agrees with `converge_check`'s acceptable verdict** (the latter needs a
  window of iterates, IS:98-104 comment).
- **That a re-centre changes anything useful** (`recenter_elastics` is opaque, design O-8).
- **That the `GatedEntersC` hypothesis holds for the stall door** until P2 transcribes IS:4719-4754.
- **That `max_restoration_entries` bounds the entries of a phase.** It is per phase (OPT:258-267)
  and the phase boundary zeroes the counter; under the key a nested phase that returned does not
  count (DP-1), so the number of nested entries per phase is bounded only by the iteration budget.

# Contract sheet: the dispatch's reads and the restoration interface (P1 view)

Code pin `f651ed1f8`. UNREVIEWED (P0). Abbreviations are in `README.md` (IPM section).

## Scope

The recovery chain's outermost link and the driver's post-ladder dispatch (IS:4733-4963) read a
handful of predicates that are neither the ladder nor the chain: the restoration strategy's state
and entry guard, the acceptable-iterate test, the eval-error window, the one-shot re-centre budget,
and the notify/reset discipline of the chain. Most rows are **transcribed predicates or static
censuses**, listed so the oracle boundary is explicit (README, "transcribed predicates"). The
restoration **iterations** (resume tests, the nested exit sequence, the stall door) are P2.

## Lean signature (text)

```lean
def entryPermitted (cfg : Cfg) (θ : ℝ) (entries : ℕ) : Prop :=        -- IRS:83-101
  ¬ (θ ≤ kNearFeas * cfg.feasTol) ∧ entries < cfg.Mr

structure DispIn where                       -- the dispatch's reads (P1 statements §6)
  noNum numeric finiteDir exhausted : Bool   -- `Dir` (KD rows)
  lad : LadderRes                            -- the main ladder (transcribed)
  active nestedActive recentered : Bool      -- restoration state (DP-8, DP-9)
  acceptable : Bool                          -- DP-6
  resto : RestoMode
  permitted : Bool                           -- entry_permitted at IS:4755 / IS:4855 (DP-1, DP-2)
  softReduced : Bool                         -- TE-10

def GatedEnters (Mr : ℕ) (es : List AccEv) : Prop :=                  -- DP-3, DP-4
  ∀ k (hk : k < es.length), (es.get ⟨k, hk⟩).isEnter = true → nEnter (es.take k) < Mr
```

## C++ anchors (verified at `f651ed1f8`)

- `entry_permitted` / `near_feasible`: IRS:83-101; constant IRS:25.
- Entry orchestration: IS:1513-1597, IS:1601-1635. Entry hooks: IG:2486-2502 (proximal),
  IG:2541-2552 (nested base hook), IG:2635-2680 (nested `enter_nested`, increment IG:2679). Resets:
  IG:2504-2513 (proximal), IG:2554-2580 (nested).
- Exit protocol: IS:1653-1677 (`notify_switch_to_optimality` IS:1675).
- Dispatch: IS:4733-4963. `iterate_acceptable`: IS:102-108. Re-centre: IS:1833-1839, 4971-4972.
- Chain wiring: IS:1240-1285. Notify: IS:4955-4963; WD:147, 209-212; FSR:103-106.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| DP-1 | **Entry guard (transcribed).** `entry_permitted(θ) = ¬(θ ≤ 0.1·feasibility_tol) ∧ entries < max_restoration_entries`. Both shipped strategies use the shared body (no override). A NaN θ passes the near-feasible half (negation-unsafe), so it is refused only by the budget. [R] | IRS:25, 83-101 | yes: **UNIT** (boundary at exactly `0.1·tol`, NaN, budget) | `entryPermitted`; `exhaust_needs_refusal`; `chain_entry_needs_exhaustion` |
| DP-2 | **One measure at every door.** The θ handed to `entry_permitted` is `‖RHS.tail(ncons)‖₁` of the current point at all five doors (IG:1736; IS:4753, 4848, 4022) and is the θ the entry reference is built from (IS:1528). [R] | IG:1735-1740; IS:1528, 4022-4024, 4753-4755, 4848-4855 | yes: **TRACE**: θ at each door | `ChainIn.θc` = the dispatch's θ |
| DP-3 | **The entry counter.** `entries_` increments only in the enter hooks (IG:2501 proximal; IG:2679 nested; IG:2551 nested base hook, never called by the driver, which calls `enter_nested`, IS:1542-1591) and is zeroed only by `reset()` (IG:2511, 2578), called only at the phase boundary (IS:7030). [R grep] | IG:2501, 2511, 2551, 2578, 2679; IS:7030 | yes: **static census** per re-pin | `GatedEnters`; `enters_le_budget` |
| DP-4 | **Every entry is gated and notifies once.** All entries go through `dispatch_restoration_entry` (IS:1601-1635) → `enter_feasibility_restoration` (IS:1513-1597), which calls exactly one enter hook and exactly one `notify_switch_to_feasibility` (IS:1593). Its five callers (IS:4031, 4760, 4856, 4908, 4940) are each preceded in the same iteration by a permitting `entry_permitted` (IS:4024, 4755, 4855; IG:1740 for both 4908 and 4940). [R] | IS:1513-1635, 4024-4031, 4755-4760, 4855-4856, 4908, 4940; IG:1740-1763 | yes: **ASSERT @ IS:1633**: `entries() − 1 < max_restoration_entries` after the hook | `GatedEnters` (four doors in P1; the stall door IS:4031 is a P2 constructor and a named hypothesis until then) |
| DP-5 | **Every exit notifies once.** Every `notify_switch_to_optimality` goes through `leave_restoration` (IS:1653-1677); its callers are IS:1795 (nested exit, from IS:3566 and IS:3601), IS:3655, IS:3697, IS:3744 (locally infeasible) and IS:5308 (teardown). [R grep] | IS:1653-1677, 1795, 3566, 3601, 3655, 3697, 3744, 5308 | yes: **static census** | `AccEv.resume` and its six route labels |
| DP-6 | **Acceptable iterate (transcribed).** `interior_point_iterate_acceptable` is four strict `<` tests of `Citer`'s residuals against the acceptable tolerances. [R] | IS:102-108 | yes: **UNIT** | `DispIn.acceptable` |
| DP-7 | **The eval-error read** at IS:4811 is TE-12's window. [R] | IS:4585, 4811 | yes (TE-12) | the dispatch's `0 < lad.uneval + o.uneval` test |
| DP-8 | **One-shot re-centre.** `try_recenter_elastics` succeeds iff `resto_recentered_` is false, and sets it. It is cleared on any accepted step while nested-active (IS:4971-4972), at nested entry (IS:1562) and at the phase boundary (IS:7034). [R] | IS:1562, 1833-1839, 4742, 4807-4808, 4971-4972, 7034 | yes: **TRACE**: the flag per iteration | `DispIn.recentered` |
| DP-9 | **Snapshot vs live restoration reads.** `nested_active` is a snapshot at IS:4375; the dispatch's `is_active()` reads (IS:4736, 4754, 4849, 4854) and the link's (IG:1729) are live; no entry or exit happens between IS:4375 and those reads, so `nested_active → is_active()` at each of them. [R] | IS:4375-4376, 4736, 4754, 4849, 4854; IG:1729 | yes: **ASSERT @ IS:4733 and IS:4807**: `!nested_active || restoration_->is_active()` | `exhaust_needs_refusal`'s `hsnap` |
| DP-10 | **Chain shape (transcribed).** `Noop` unless SOC or extended is on (then `Chained(soc?, ext?)`); wrapped by `Watchdog` iff `watchdog`; wrapped by `FeasibilitySwitch` iff `restoration_mode ≠ kOff`. [R] | IS:1256-1285 | yes: **UNIT** over the option lattice | `chainShape` |
| DP-11 | **Notify and reset discipline.** `notify_step_accepted` is called iff `GoodStep ∧ accepted ∧ ¬dispatched` (IS:4955-4963); it zeroes the watchdog's consecutive count (WD:147) and the soft counter (FSR:103-106). `recovery_->reset()` runs at entry (IS:1596), exit (IS:1676) and the phase boundary (IS:7007): watchdog to `reset0`, snapshot dropped, soft counter 0 (WD:101-109; FSR:110-113). [R] | IS:1596, 1676, 4955-4963, 7007; WD:101-109, 147; FSR:103-113 | yes: **TRACE**: the watchdog count and soft counter per iteration | `ChainSt` evolution; `notify_iff_plain_accept` |
| DP-12 | **Retraction census.** `retract_last_acceptance` is called only at IS:3279, inside the rollback. [R grep] | IS:3279 | yes: **static census** | `AccEv.retract`; `nRetract ≤ #rollbacks` |
| DP-13 | **The kGiveUp arm is unreachable.** No link returns `kGiveUp`: Noop, SOC, extended, chained, watchdog and feasibility-switch return only the other four actions. [R] | NR:39; IG:1384-1764; IS:4947-4950 | yes: **static census**; the arm throws `logic_error` if reached | `dispatch`'s `giveUp` leaf (a lemma: never produced by `chainRun`) |

**Counts: 13 rows. 13 assertable, 0 not assertable.**

## NOT promised (condition 4)

- **That entry is ever permitted**, or that restoration, once entered, returns (P2, and only as
  run hypotheses).
- **That `iterate_acceptable` agrees with `converge_check`'s acceptable verdict** (the latter needs a
  window of iterates, IS:95-101 comment).
- **That a re-centre changes anything useful** (`recenter_elastics` is opaque, design O-8).
- **That the `GatedEnters` hypothesis holds for the stall door** until P2 transcribes IS:4020-4046.
- **That `max_restoration_entries` bounds entries per solve.** It is per phase (OPT:250-255); the
  phase boundary zeroes the counter.

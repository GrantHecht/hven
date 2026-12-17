# IPM driver conformance labels: P1 constructors (condition 1's LABEL/guard table)

Code pin `f651ed1f8`. UNREVIEWED (P0 draft, due formally with P1). Abbreviations are in
`README.md` (IPM section). The model definitions named here are in
`../notes/ipm-driver-p1-statements.md`.

## Purpose

Condition 1: every P1 constructor gets a **stable label**, an anchor, and a guard written as a
predicate over **quantities the code has in hand at the emission point** (locals, members, oracle
outputs already returned), not over model quantities. The Linux side emits the labels under
`HVEN_TESTING` (or a trace key) and replays batteries asserting that each observed event matches a
constructor whose guard holds on the trace. Where a guard is not in hand at the natural emission
point, the row says so (**FLAG**) and names where the instrumentation must sit.

P1 has no single "major" push site like the SQP's 22. Its constructors live at four levels, and the
replay keys each level separately:

| level | P1 definition | emitted | labels |
|---|---|---|---|
| rung | `ladderGo` arm, plus `accTest`'s internal events | once per rung, with a **context tag** `MAIN`, `SOC/k` or `EXT/k` | 1–7 |
| link | `chainRun` arm (`socLink`/`socGo`, `extGo`, watchdog, feasibility switch) | once per link answer | 8–19 |
| step | `dispatch` leaf (`StepClass`) | **exactly once per iteration that reaches IS:4733** | 20–42 |
| epoch / cap | `AccEv` events outside the ladder; `CapS` operations | at the event | 43–50 |

Labels are stable strings. `/X` refines a label without changing its constructor. A `·X` suffix is
decided after the emission point.

## Exhaustiveness: what is claimed, and what it rests on (condition 3)

- **Model exhaustiveness is match-completeness.** `accTest`, `ladderGo`, `socGo`, `extGo`,
  `chainRun` and `dispatch` are total Lean functions whose every `if`/`match` is on decidable
  predicates of the state and the oracle answers (classical decidability over ℝ). Every model
  path ends in exactly one leaf **by construction**; the P1 scratch type-checks them. That is a
  statement about the **model only**.
- **Model↔code completeness is not a Lean theorem.** It rests on:
  1. **This census** at `f651ed1f8` [R, by reading the pinned ranges]:
     - the rung loop IG:1046-1094 has three outcomes per rung (un-evaluable `continue` IG:1064,
       accept `break` IG:1081, reject fall-through IG:1082-1092) and one loop exit (IG:1094);
     - `is_iterate_acceptable` (IG:1818-1892) has six `return`s (IG:1844, 1862, 1874, 1878, 1886, 1891);
     - the chain (IG:1384-1764) has 18 link-level `return`s (IG:1393, 1413, 1438, 1530, 1546,
       1568, 1577, 1600, 1620, 1628, 1656, 1686, 1690, 1723, 1730, 1741, 1758, 1763) plus one
       unreachable `throw` (IG:1658), and the SOC correction lambda has 5 (IG:1453, 1496, 1503,
       1514, 1517); two of the link returns are defensive (IG:1393, 1546) and are reachable only
       under IFP-10's narrowing;
     - the dispatch IS:4644-4963 has **17 code leaves**: 5 in the inertia arm (IS:4735-4774), 10 in
       the chain arm (IS:4807-4810, 4849-4853, 4854-4864, 4865-4884, the `kAcceptAsIs`
       fall-through, `kRetry`, `kSwitchToFeasibility`, the two soft arms, `kGiveUp`), 1 plain accept
       (IS:4955-4963), and 1 implicit "no branch" (`!GoodStep` outside the inertia arm). The model's
       23 `StepClass` leaves refine these by `resolved_depth`, the watchdog outcome, `lsNone`, and
       the tail's `!GoodStep` split (IS:5041 vs IS:5077). The refinement map is the "step" table
       below.
  2. **The Linux conformance replay**, checking each observed label against its guard.

## Named quantities (all read in the code at the cited lines)

| name | definition (code) | anchor |
|---|---|---|
| `ctx` | the ladder's caller: `MAIN` (IS:4630 capped / IS:4640), `SOC/k` (IG:1490), `EXT/k` (IG:1562) | IS:4630, 4640; IG:1490, 1562 |
| `j`, `α`, `ev` | rung index, `alpha`, `evaluable` | IG:1045-1057 |
| `cause`, `spec` | the `RejectionCause` passed to `notify_trial_rejected`; the speculative T1 result | IG:1843, 1856-1861, 1877, 1885 |
| `init`, `armed`, `inFeas` | `bounds_initialized_`, `retraction_armed_`, `in_feasibility_phase_` | SA:181-183; FA/FU members |
| `clr` | the reset heuristic fired: `n_filter_resets_ < 5 ∧ last_rejection_was_filter_ ∧ succ+1 ≥ 5` | IG:2141-2148 |
| `GS`, `KE`, `NN`, `NNn`, `NNh` | `GoodStep`; `kkt_exhausted`; `kkt_no_numerics`; `…_numeric`; `…_hard` | IS:4281, 4305, 4501-4504, 4518-4520, 4528 |
| `acc0`, `acc` | `Citer.accepted` after the ladder, before / after the force at IS:4657-4658 | IS:4616-4658 |
| `act`, `dep` | `recovery_action`; `resolved_depth` | IS:4778-4784 |
| `nA`, `on` | `nested_active` snapshot; `restoration_ && restoration_->is_active()` | IS:4375-4376; IS:4736, 4754, 4849, 4854 |
| `rc` | `resto_recentered_` (before `try_recenter_elastics`) | IS:1833-1839 |
| `ue` | `eval_error_log_.count_ − eval_errs_before` | IS:4585, 4811 |
| `ok` | `interior_point_iterate_acceptable(Citer, opts_)` | IS:102-108 |
| `pm` | `entry_permitted(θ, ctx)` at the door's own call | IS:4755, 4855; IG:1740 |
| `wdo` | `WatchdogState::Outcome` returned at IG:1593 | IG:1593 |
| `wa` | `watchdog_activations − watchdog_before` | IS:4779, 4953 |
| `θfs`, `ent` | `RHS.tail(ncons).lpNorm<1>()` at IG:1736; `restoration_->entries()` | IG:1736; PR:98, `l1_restoration.h`:205 |
| `soft` | `soft_counter_` after the increment at IG:1756 | IG:1755-1758 |
| `sr` | `try_soft_feasibility_step(…)` | IS:4933 |
| `μe` | `mu_event` | IS:4354, 4454 |
| `cap`, `nc`, `rbv` | `step_cap`; `next_cap = rollback_cap·rollback_alpha/d`; `rollback_valid` | IS:3055-3058, 3261-3263 |

Path prefixes for the step level (all in hand at IS:4733):

- `P_A := (KE ∧ GS) ∨ NNn` — the inertia arm (IS:4733).
- `P_B := ¬P_A ∧ GS ∧ ¬acc` — the chain was called (IS:4777).
- `P_C := ¬P_A ∧ GS ∧ acc` — a plain accept (IS:4955).
- `P_0 := ¬P_A ∧ ¬GS` — no dispatch.
- In `P_B`, `AS := act == kAcceptAsIs` and `UE := ue > 0`.

## Rung level (context-tagged; `ladderGo`, `accTest`)

| # | label | site | model constructor | guard (code predicate) | sub-labels / suffix | observable? |
|---|---|---|---|---|---|---|
| 1 | `LS_NONE` | IG:1007-1011 | `ladder` with `lsNone` | `lsmode == kNone` | — | **yes** |
| 2 | `RUNG_UNEVAL` | IG:1058-1065 | `ladderGo` `.uneval` arm | `j < m ∧ ¬ev` | `/FIRST` iff `first_rejection_iter` was −1 | **yes**, except `ctx`: **FLAG** (see 1–5 note) |
| 3 | `RUNG_REJECT` | IG:1082-1092 | `ladderGo` judged, `¬isAcc` | `j < m ∧ ev ∧ ¬is_iterate_acceptable(…)` | `/CEILING`, `/MEMBERSHIP`, `/ARMIJO`, `/HPROG` by `cause`; `/MEMBERSHIP·T1` iff `spec` (filter attribution) | **partly**: the verdict is in hand at IG:1078; `cause` and `spec` are locals of IG:1818-1892. **FLAG**: emit the sub-label inside `is_iterate_acceptable` |
| 4 | `RUNG_ACCEPT` | IG:1078-1081 | `ladderGo` judged, `isAcc` | `j < m ∧ ev ∧ is_iterate_acceptable(…)` | `/F` iff the switching branch (IG:1868-1875), `/H` otherwise (IG:1888-1891); `·CLEAR` iff `clr` | **partly**: `/F`/`/H` and `·CLEAR` are inside the strategy. **FLAG** (as 3) |
| 5 | `LADDER_EXHAUSTED` | IG:1094 (loop exit) | `ladderGo` fuel 0 with `acc = none` | `ls_iters == m ∧ ¬accepted` | `/ALL_UNEVAL` iff no rung was judged (then the acceptance state is untouched, `ladder_all_uneval_frame`) | **yes** for `MAIN` (`Citer`); the SOC/EXT inner ladders write a local `trial_iter` (IG:1489, 1561) that is discarded: **FLAG** (as 1–5 note) |
| 6 | `ACC_LAZY_INIT` | IG:1831-1837 | `lazyInit` | `¬init` at a test | `/WIPE` iff the instance was restored by a resume since the last reset (F-2) | **no**: `bounds_initialized_` is private. **FLAG**: hook at IG:1831 |
| 7 | `ACC_HEUR_CLEAR` | IG:2144-2148 | `filterRegister` clear arm | `clr` on an accept | — | **no**: `report.filter_resets` (IG:2185) is the *live* counter at phase end, which resume and retraction rewrite; it does not count clear **events**. **FLAG**: hook at IG:2145 (IF-1's replay needs it) |

**Note on 1–5 (context tag).** `generic_line_search` cannot tell whether it was called by the main
path, a SOC correction or an extended call. The tag must be passed in (an argument of
`run_acceptance_backtrack`, or a thread-local set by the caller). **FLAG.**

## Link level (`chainRun`)

| # | label | site | model constructor | guard (code predicate) | sub-labels | observable? |
|---|---|---|---|---|---|---|
| 8 | `SOC_SKIP` | IG:1393, 1412-1413, 1430-1438 | `socLink` first two arms | `/NO_TRIGGER`: `¬soc_should_trigger(Citer, θc)`; `/SEED_UNEVAL`: trigger ∧ the seed threw; `/DEFENSIVE`: `max_soc ≤ 0` after narrowing (IFP-10; unreachable in the model) | three as listed | **yes** (`Citer.first_rejection_iter`, `theta_at_first_rejection`, the log delta) |
| 9 | `SOC_ACCEPT` | IG:1494-1496 | `socGo` accept arm | correction `k`'s inner ladder accepted | `k` = `soc_steps` delta − 1 | **yes** (`soc_steps` delta; `Citer.soc` at IS:4952) |
| 10 | `SOC_STOP` | IG:1452-1453, 1501-1503, 1512-1514; ISOC:62-67 | `socGo` stop arms | the loop returned `kAcceptAsIs` after ≥ 1 correction | `/NONFINITE_DIR`, `/NO_THETA`, `/ACCUM_UNEVAL`, `/STAGNATED` (`θ > 0.99·prev`), `/CAP` (`corrections ≥ max_soc`) | **partly**: that SOC ran and failed is visible (`soc_steps` delta > 0, `dep ≠ kRecoveryDepthSoc`); the **reason** is local to `soc_run_loop`. **FLAG** |
| 11 | `EXT_ACCEPT` | IG:1565-1568 | `extGo` accept arm | call `k`'s ladder accepted | `/k`, `/i` (inner rung) | **partly**: `i` = `Citer.ls_iters` (IG:1330); `k` is the loop index, local. **FLAG** for `/k` |
| 12 | `EXT_EXHAUSTED` | IG:1577 | `extGo` fuel 0 | `max_extended` calls, none accepted | — | **yes** (`dep` unresolved with the link present) |
| 13 | `WD_FORWARD` | IG:1596-1603, 1622-1631 | `chainRun` `.watchdog`, outcome `accumulate`/`progress` | `wdo ∈ {kAccumulate, kTrialProgress}` | `/ACCUMULATE`, `/PROGRESS`; `/MU_RESET` iff armed and `μ ≠ snapshot_mu_` (WD:122-127) | **no**: `wdo` is local to IG:1593 and neither outcome moves a counter. **FLAG**: hook at IG:1594 |
| 14 | `WD_ARMED` | IG:1605-1616 | `.watchdog`, `armedO` | `wdo == kArmed` | — | **yes**: `wa == 1` |
| 15 | `WD_RELAX` | IG:1617-1620 | `.watchdog`, `relax` | `wdo == kTrialRelax` | — | **yes** by elimination: `dep == kRecoveryDepthWatchdog ∧ act == kAcceptAsIs ∧ wa == 0` |
| 16 | `WD_REVERT` | IG:1633-1656 | `.watchdog`, `revert` | `wdo == kTrialRevert` | — | **yes**: `dep == kRecoveryDepthWatchdog ∧ act == kRetry` |
| 17 | `FS_PASS` | IG:1722-1741 | `.feasSwitch` pass-through | `act_in ≠ kAcceptAsIs ∨ dep ≠ unresolved` (`/RESOLVED`); else `restoration_ == nullptr` (`/NO_STRATEGY`, unreachable: the link exists only with a strategy); else `is_active()` (`/ACTIVE`); else `¬pm` (`/REFUSED/NEAR_FEASIBLE` iff `θfs ≤ 0.1·tol`, `/REFUSED/BUDGET` iff `ent ≥ Mr`) | as listed | **partly**: `pm` is a Bool; the refusal **reason** is derivable from `θfs` and `ent`, both readable at the driver (`constraint_violation_l1(v_rhs)`, `restoration_->entries()`) [I] |
| 18 | `FS_SOFT` | IG:1755-1758 | `.feasSwitch` soft arm | unresolved `kAcceptAsIs` ∧ `¬on` ∧ `pm` ∧ nested ∧ `soft ≤ 10` | — | **yes** (`act == kSoftFeasibilityStep`) |
| 19 | `FS_SWITCH` | IG:1763 | `.feasSwitch` switch arm | unresolved ∧ `¬on` ∧ `pm` ∧ (proximal ∨ `soft > 10`) | `/AFTER_SOFT` iff nested | **yes** (`act == kSwitchToFeasibility`) |

## Step level (`dispatch`; exactly one per iteration reaching IS:4733)

| # | label | site | `StepClass` | guard (code predicate) | sub-labels / suffix | observable? |
|---|---|---|---|---|---|---|
| 20 | `STRATEGY_ACCEPT` | IS:4955-4963 | `strategyAccept j` | `P_C ∧ lsmode ≠ kNone` | `/F`, `/H` (rung 4); `/CAPPED` iff `cap < 1` | **yes** (the `/F`/`/H` sub-label carries rung 4's FLAG) |
| 21 | `LS_NONE_ACCEPT` | IS:4955-4963 | `lsNoneAccept` | `P_C ∧ lsmode == kNone` | — | **yes** |
| 22 | `EXHAUST_COMMIT` | IS:4786 → 4886 (fall-through) | `exhaustCommit` | `P_B ∧ AS ∧ ¬(nA ∧ dep == unresolved ∧ ¬rc) ∧ ¬UE ∧ dep == unresolved` | `/RESTO_OFF`, `/ACTIVE_RECENTERED` (`nA ∧ rc`), `/ACTIVE_PROX` (`on ∧ ¬nA`), `/REFUSED_NEAR`, `/REFUSED_BUDGET` (from 17); regime `/EXT0` iff `max_extended_backtracks == 0`, else `/EXT_TESTED` | **yes** |
| 23 | `WD_ARM_COMMIT` | IS:4786 → 4886 | `wdArmCommit` | `P_B ∧ AS ∧ ¬UE ∧ dep == kRecoveryDepthWatchdog ∧ wa == 1` | — | **yes** |
| 24 | `WD_RELAX_COMMIT` | IS:4786 → 4886 | `wdRelaxCommit` | `P_B ∧ AS ∧ ¬UE ∧ dep == kRecoveryDepthWatchdog ∧ wa == 0` | — | **yes** |
| 25 | `SOC_COMMIT` | IS:4887-4890 | `socAccept` | `P_B ∧ act == kRetry ∧ dep == kRecoveryDepthSoc` | `·FED` iff the watchdog is on (it stepped before delegating) | **yes** (`Citer.soc`, IS:4952) |
| 26 | `EXT_COMMIT` | IS:4887-4890 | `extAccept` | `P_B ∧ act == kRetry ∧ dep == kRecoveryDepthExtended` | `·FED` as 25 | **yes** (histogram delta) |
| 27 | `WD_REVERT_COMMIT` | IS:4887-4890 | `wdRevert` | `P_B ∧ act == kRetry ∧ dep == kRecoveryDepthWatchdog` | — | **yes** |
| 28 | `SWITCH_ENTRY` | IS:4891-4913 | `switchEntry` | `P_B ∧ act == kSwitchToFeasibility` | — | **yes** (`kRestorationEntered` message) |
| 29 | `SOFT_STEP` | IS:4933-4938 | `softStep` | `P_B ∧ act == kSoftFeasibilityStep ∧ sr` | `/ZERO_PD` iff `curr_pd == 0` (no trial evaluated; design correction 8) | **yes**, except `/ZERO_PD`: `curr_pd` is local to IS:1881. **FLAG** (minor) |
| 30 | `SOFT_ESCALATE` | IS:4939-4944 | `softEscalate` | `P_B ∧ act == kSoftFeasibilityStep ∧ ¬sr` | `/UNEVAL` iff the soft trial logged an error | **yes** |
| 31 | `ASIS_RECENTER` | IS:4807-4810 | `asIsRecenter` | `P_B ∧ AS ∧ nA ∧ dep == unresolved ∧ ¬rc` | — | **yes** |
| 32 | `UNEVAL_ACCEPTABLE_STOP` | IS:4849-4853 | `unevalAcceptableStop` | `P_B ∧ AS ∧ ¬(nA ∧ dep == unresolved ∧ ¬rc) ∧ UE ∧ ¬on ∧ ok` | `/OVER_WD` iff `dep == kRecoveryDepthWatchdog` | **yes** |
| 33 | `UNEVAL_ENTRY` | IS:4854-4864 | `unevalEntry` | as 32 but `¬(¬on ∧ ok) ∧ restoration_ ∧ ¬on ∧ pm` | `/OVER_WD` iff `dep` was `kRecoveryDepthWatchdog` **before** IS:4864 overwrites it | **partly**: the pre-overwrite `dep` is gone after IS:4864. **FLAG**: capture at IS:4854 |
| 34 | `UNEVAL_ABORT` | IS:4865-4884 | `unevalAbort` | as 32 but neither stop nor entry | `/OVER_WD` | **yes** |
| 35 | `INERTIA_ACCEPTABLE_STOP` | IS:4735-4741 | `inertiaAcceptableStop` | `P_A ∧ NNn ∧ ¬on ∧ ok` | — | **yes** |
| 36 | `INERTIA_RECENTER` | IS:4742-4751 | `inertiaRecenter` | `P_A ∧ ¬(NNn ∧ ¬on ∧ ok) ∧ nA ∧ ¬rc` | `/PHANTOM` iff `KE ∧ GS ∧ acc0` (design correction 2) | **partly**: `acc0` is overwritten at IS:4658. **FLAG**: capture at IS:4657 |
| 37 | `INERTIA_ENTRY` | IS:4753-4763 | `inertiaEntry` | `P_A ∧ ¬35 ∧ ¬36 ∧ restoration_ ∧ ¬on ∧ pm` | `/PHANTOM` as 36 | **partly** (as 36) |
| 38 | `NO_NUMERICS_ABORT` | IS:4764-4768 | `noNumericsAbort` | `P_A ∧ ¬35 ∧ ¬36 ∧ ¬37 ∧ NNn` | — | **yes** |
| 39 | `SINGULAR_ABORT` | IS:4769-4774 | `singularAbort` | `P_A ∧ ¬35 ∧ ¬36 ∧ ¬37 ∧ ¬NNn` | `/PHANTOM` as 36 | **partly** (as 36) |
| 40 | `NO_DIR_NONFINITE` | IS:4644-4646 → IS:5041-5042 | `noDirNonfinite` | `P_0 ∧ ¬NN` | — | **yes** (`Citer.h_facs == −1`) |
| 41 | `NO_DIR_HARD` | IS:4520 → IS:5077-5089 | `noDirHard` | `P_0 ∧ NNh` | `/AT_GUARD` iff `kkt_no_numerics_at_guard` | **yes** |
| 42 | `GIVE_UP` | IS:4947-4950 | `giveUp` | `P_B ∧ act == kGiveUp` | — | unreachable (DP-13); the arm throws `logic_error` |

## Epoch and cap level (`AccEv`, `CapS`)

| # | label | site | model | guard (code predicate) | sub-labels / suffix | observable? |
|---|---|---|---|---|---|---|
| 43 | `ACC_RESET/MU` | IS:4454-4456 | `AccEv.muReset` / `resetOp` | `μe` | `/IN_FEAS` iff `inFeas` (the stash survives) | **yes** (`mu_event` local, in hand) |
| 44 | `ACC_RESET/PHASE` | IS:7004 | `PhaseFresh` | each phase start in `run_phase_sequence` | — | **yes** |
| 45 | `ACC_ENTER` | IS:1593 | `AccEv.enter` / `enterOp` | inside `enter_feasibility_restoration` | door: `/STALL` (IS:4031), `/INERTIA` (IS:4760), `/UNEVAL` (IS:4856), `/SWITCH` (IS:4908), `/SOFT_ESCALATE` (IS:4940); `·INF_STASH` iff funnel and `width_ == inf` at the stash (F-3) | **door**: only at the caller. **FLAG** (pass the door into `dispatch_restoration_entry`). `·INF_STASH`: `width_` is private but `append_diagnostics` exposes it as an empty `funnel_width` (IG:1959-1962), only at phase end. **FLAG** |
| 46 | `ACC_RESUME` | IS:1675 | `AccEv.resume` / `resumeOp` | inside `leave_restoration` | route: `/NESTED_UNGATED` (IS:3566), `/NESTED_GATED` (IS:3601), `/PROX_UNGATED` (IS:3655), `/PROX_GATED` (IS:3697), `/LOCALLY_INFEASIBLE` (IS:3744), `/TEARDOWN` (IS:5308); `·INIT_PENDING` iff `¬init` (F-2) | **route**: only at the caller (the `exit_s` string and the call site). **FLAG** (pass it in). `·INIT_PENDING`: private. **FLAG** |
| 47 | `ACC_RETRACT` | IS:3279 | `AccEv.retract` / `retractOp` | a rollback | `/ARMED` iff `armed` (state restored), else `/NOOP` | **partly**: the call is observable (`Citer.rolled_back`); `armed` is private. **FLAG**: hook at IG:1779 |
| 48 | `ROLLBACK` | IS:3270-3282 | `capRollback = some` | `¬failure.empty() ∧ rbv ∧ nc ≥ floor` | — | **yes** (`nonfinite_step_rollbacks` delta; `Citer.rolled_back`) |
| 49 | `ROLLBACK_REFUSED` | IS:3263-3268 | `capRollback = none` | `¬failure.empty() ∧ (¬rbv ∨ nc < floor)` | `/INVALID` iff `¬rbv`, `/FLOOR` iff `rbv` (the "step cap floor" suffix of `stop_detail_`, IS:3264-3265) | **yes** |
| 50 | `CAP_SPENT` | IS:3255-3258 | `capClean` | clean screen ∧ `cap_reset_pending` | — | **yes** (`step_cap` before/after) |

**Count: 50 labels** (7 rung, 12 link, 23 step, 8 epoch/cap). The 23 step labels are the 23
`StepClass` constructors one to one.

## Guards that are not code-observable at the emission point (summary)

No guard is fully unobservable: every flagged quantity exists in the code at some line, but not at
the natural emission point. Each needs a narrow `HVEN_TESTING` hook in IS or IG (both are
hven-original Apache-2.0 files; no `notices/` entry is involved):

1. **The rung's context tag** (labels 1–5): not visible inside `generic_line_search`.
2. **The rejection cause and the speculative T1** (labels 3, 4): locals of
   `SwitchingAcceptance::is_iterate_acceptable`.
3. **Lazy init and heuristic clears as events** (labels 6, 7): private members. IF-1's replay
   cannot use `report.filter_resets`, which is the restorable live counter.
4. **The retraction's `armed` flag** (label 47) and **a resume's `init` flag** (label 46): private.
5. **The watchdog's non-counting outcomes** (label 13): local to IG:1593.
6. **The SOC stop reason and the extended call index** (labels 10, 11): loop locals.
7. **The pre-force ladder verdict on an exhausted inertia ladder** (labels 36, 37, 39
   `/PHANTOM`): overwritten at IS:4658.
8. **The pre-overwrite recovery depth on the un-evaluable entry** (label 33 `/OVER_WD`).
9. **The entry door and the exit route** (labels 45, 46): only the caller knows them.
10. **The soft step's zero-error shortcut** (label 29 `/ZERO_PD`).

Every guard also reads oracle answers (the trial values, the factorization outcome, μ-events)
**through the values the code stored**. A replay checks the guard against the recorded values; it
cannot re-derive them, which is inherent in condition 1.

## Contract rows ↔ labels (cross-reference)

| labels | rows the guard or sub-label reads |
|---|---|
| 1–5 | TE-1 … TE-6, TE-8, IFP-1, IFP-5, IFP-6, IFP-8, IFP-12 |
| 6, 7 | IFP-7, IFP-11, IFP-12; BG-3 (6 after a μ reset) |
| 8–10 | SC-1 … SC-11, TE-9, KD-9 |
| 11, 12 | KD-11, IFP-3, IFP-4, TE-1 |
| 13–16 | BG-5, IFP-9, DP-11 |
| 17–19 | DP-1, DP-2, DP-10, IFP-13 |
| 20–34 | DP-6 … DP-9, TE-10, TE-12, KD-8 |
| 35–41 | KD-1 … KD-6, DP-6, DP-9 |
| 43–47 | BG-2, BG-3, BG-7, DP-3 … DP-5, DP-12, IFP-7 |
| 48–50 | KD-8, IFP-1, IFP-2 |

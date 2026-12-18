# IPM driver conformance labels: P1 constructors (condition 1's LABEL/guard table)

Code pin `f6d11276a` (re-anchored 2026-12-17 from `d1b883faf`, itself re-pinned from `f651ed1f8`; per-label triage below; the re-anchor is recorded in `README.md`, IPM section). Status:
STATEMENTS ONLY, UNREVIEWED (due formally with P1). Abbreviations are in `README.md` (IPM section);
the paths are unchanged at `f6d11276a`. The model definitions named here are in
`../notes/ipm-driver-p1-statements.md` (re-pinned in the same commit). Papers are cited by equation or section number only: WB06 =
Wächter and Biegler 2006; KLV 2026 = Kiessling, Leyffer and Vanaret 2026.

**Covered settings at `f6d11276a`.** As in `ipm-trial-evaluation.md`: `acceptance_mode ∈ {kFilter,
kFunnel}`, every experimental key at its resolved 0.2.1 default (in particular
`ipm.line_search_alpha_min` and `ipm.monotone_barrier` on). The keys-off v0.2.0 search is the
`f651ed1f8` table's subject (`git show 9a87bd27a:proofs/lean/contracts/ipm-driver-conformance-labels.md`);
a label whose mechanism runs only there is OBSOLETE here. There is no second column.

**Triage marks.** Each label carries one class: **RE-ANCHORED** (same constructor and guard, new
lines; "unchanged" labels are listed here too), **CHANGED** (guard, sub-labels or constructor
rewritten to `d1b883faf`), **OBSOLETE** (one line, after its table), **NEW** (a leaf that exists only
at `d1b883faf` in scope; numbered from 51).

## Purpose

Condition 1: every P1 constructor gets a **stable label**, an anchor, and a guard written as a
predicate over **quantities the code has in hand at the emission point** (locals, members, oracle
outputs already returned), not over model quantities. The Linux side emits the labels under
`HVEN_TESTING` (or a trace key) and replays batteries asserting that each observed event matches a
constructor whose guard holds on the trace. Where a guard is not in hand at the natural emission
point, the row says so (**FLAG**) and names where the instrumentation must sit.

P1's constructors live at four levels, and the replay keys each level separately:

| level | P1 definition | emitted | labels |
|---|---|---|---|
| rung | `ladderGo` arm (with its first-trial SOC arm), plus `accTest`'s internal events | once per rung, with a **context tag** `MAIN` or `SOC/k` | 1–4, 6, 7, 8–10, 51–54 |
| link | `chainRun` arm (watchdog, feasibility switch; the chained links are inert) | once per link answer | 13–19, 55 |
| step | `dispatch` leaf (`StepClass`) | **exactly once per iteration that reaches IS:5732** | 20–42 (live), 56–66 |
| epoch / cap | `AccEv` events outside the ladder; `CapS` operations | at the event | 43–50, 67–69 |

Labels are stable strings. `/X` refines a label without changing its constructor. A `·X` suffix is
decided after the emission point.

## Exhaustiveness: what is claimed, and what it rests on (condition 3)

- **Model exhaustiveness is match-completeness.** `accTest`, `ladderGo`, `socGo`, `chainRun` and
  `dispatch` are total Lean functions whose every `if`/`match` is on decidable predicates of the
  state and the oracle answers (classical decidability over ℝ). Every model path ends in exactly
  one leaf **by construction**. That is a statement about the **model only**; the restated
  definitions are NOT type-checked at this re-pin (the `f651ed1f8` set was).
- **Model↔code completeness is not a Lean theorem.** It rests on:
  1. **This census** at `d1b883faf`, re-anchored to `f6d11276a` [R, by reading the pinned ranges]:
     - the rung loop IG:1219-1332 has, before a rung `j ≥ 1`, three exits (single trial IG:1226,
       α_min IG:1231, trial bound IG:1235), and per rung four outcomes (un-evaluable `continue`
       IG:1256, tiny-step `break` IG:1269, accept `break` IG:1291, reject fall-through
       IG:1292-1331, whose rung-0 SOC arm can `break` accepted at IG:1328);
     - `is_iterate_acceptable` (IG:2266-2361) has six `return`s (IG:2299, 2317, 2331, 2335, 2343, 2360);
     - the in-ladder SOC procedure `correct_first_trial` (IG:1639-1848) returns at IG:1647
       (defensive, IFP-10), 1655 (nested phase), 1673 (no trigger), 1705 (seed un-evaluable) and
       1847 (the loop's answer); its correction lambda returns at IG:1749, 1805, 1812, 1826, 1829;
     - the chain (IG:1623-2182), in scope: the SOC link IG:1633 (inert), extended IG:1864
       (defensive), 1868 (inert); watchdog IG:1932 (nested bypass), 1947, 1970, 1980, 2010, plus
       the unreachable `throw` IG:2012; chained IG:2069, 2073; feasibility switch IG:2106, 2113,
       2133, 2137, 2140, 2142 (nested, key), 2148, 2159, 2182 (proximal). IG:1634 (the chain's own
       SOC call), IG:1900/1913 (extended) and IG:2177 (the keys-off nested soft step) are
       unreachable in scope;
     - the dispatch IS:5732-6135 has **26 live code leaves in scope**: 2 in the tiny-step ending
       (IS:5741, 5748), 6 in the inertia arm (IS:5760, 5767, 5779, 5787, 5797, 5802), 8 on the
       chain's `kAcceptAsIs` (IS:5840, 5882, 5887, 5895, 5906, 5941, 5948, 5969), 1 `kRetry`,
       2 `kSwitchToFeasibility` (IS:6003, 6016), 4 `kSoftFeasibilityStep` (IS:6055-6064, 6073, 6102,
       6111), 1 `kGiveUp`, 1 plain accept (IS:6127) and 1 implicit "no branch" (`!GoodStep`
       outside the inertia arm). Not in scope or dead: IS:5935-5937 (keys off), the implicit
       fall-through of `kAcceptAsIs` (no chain answer reaches it under the key), IS:6096-6101
       (dead: IS:6073 already took an acceptable iterate). The model's **32** `StepClass` leaves
       refine these by the watchdog outcome (`kRetry`: revert / cancel; IS:5969: armed / relax),
       by `lsNone`, the in-ladder SOC and the tiny step (the plain accept), and by the tail's
       `!GoodStep` split (IS:6220 vs IS:6230-6269). The refinement map is the "step" table below.
  2. **The Linux conformance replay**, checking each observed label against its guard.

## Named quantities (all read in the code at the cited lines)

| name | definition (code) | anchor |
|---|---|---|
| `ctx` | the ladder's caller: `MAIN` (IS:5593 capped / IS:5603), `SOC/k` (the corrected trial's call, IG:1792-1801) | IS:5593, 5603; IG:1792-1801 |
| `j`, `α`, `ev` | rung index, `alpha`, `evaluable` | IG:1218-1249 |
| `amax`, `amin` | `a_max` (the FTB primal fraction, or `soc_reference_step_`); `report.alpha_min` | IG:1204-1216, 1227-1228 |
| `ty`, `st` | `ctx.tiny_step_`; `ctx.single_trial_` | IG:1225, 1263; IS:5563-5573 |
| `cause`, `spec` | the `RejectionCause` passed to `notify_trial_rejected`; the speculative T1 result | IG:2298, 2311-2316, 2334, 2342 |
| `aug` | the A-7 verdict: `!accepted_step_satisfies_switching_and_armijo()` on an H accept | IG:2352-2356, 2726 |
| `init`, `θinit`, `armed`, `inFeas` | `bounds_initialized_`, `theta_bounds_initialized_`, `retraction_armed_`, `in_feasibility_phase_` | SA:310, 313, 324; FA/FU members |
| `keep`, `prep` | the funnel's `keep_width_`; the filter's `restoration_start_prepared_` | IG:2371-2374, 2391-2394; IG:2815-2820, 2838-2844 |
| `clr` | the reset heuristic fired: `n_filter_resets_ < 5 ∧ last_rejection_was_filter_ ∧ succ+1 ≥ 5` | IG:2703-2710 |
| `TF` | `tiny_step_floor` | IS:5120-5194, 5732 |
| `GS`, `KE`, `NN`, `NNn`, `NNh` | `GoodStep`; `kkt_exhausted`; `kkt_no_numerics`; `…_numeric`; `…_hard` | IS:5028-5032, 5340-5452 |
| `acc0`, `acc` | `Citer.accepted` after the ladder, before / after the force at IS:5642-5643 | IS:5574-5643 |
| `ML` | `main_ladder` (the main ladder's report: `rungs_tested`, `alpha_min`, `alpha_min_exit`, `trial_bound_exit`, `tiny_step`, `soc_accepted`) | IS:5616 |
| `act`, `dep` | `recovery_action`; `resolved_depth` | IS:5811-5817 |
| `nA`, `on` | `nested_active` snapshot; `restoration_ && restoration_->is_active()` | IS:5102; IS:5761, 5779, 5787, 5882, 5887, 5895, 5941 |
| `rc` | `resto_recentered_` (before `try_recenter_elastics`) | IS:2157-2163 |
| `ue` | `eval_error_log_.count_ − eval_errs_before` | IS:5514, 5844 |
| `ok` | `iterate_acceptable(Citer)` | IS:105-111, 1516-1546 |
| `pm` | `entry_permitted(θ, ctx)` at the door's own call (DP-1: almost-feasible factor and counted budget) | IS:4742, 5780, 5888, 6086; IG:2139, 2147 |
| `cw` | `cancel_watchdog(XSL, ctx)`'s answer (true iff the watchdog was armed or closed on progress this rejection) | IG:2016-2031 |
| `wdo` | `WatchdogState::Outcome` returned at IG:1940 | IG:1940 |
| `wa` | `watchdog_activations − watchdog_before` | IS:5812, 6125 |
| `θfs`, `ent`, `ret` | `RHS.tail(ncons).lpNorm<1>()` at IG:2119; `entries_`; `returned_` | IG:2119; IRS:464, 467 |
| `soft` | `soft_counter_` after its increment | IG:2135, 2175 |
| `sr` | `try_soft_feasibility_step(…)` | IS:6055-6064 |
| `μe` | `mu_event` | IS:5081, 5287-5290 |
| `cap`, `nc`, `rbv` | `step_cap`; `next_cap = rollback_cap·rollback_alpha/d`; `rollback_valid` | IS:3699-3702, 3939-3942 |

Path prefixes for the step level (all in hand at IS:5732):

- `P_T := TF` — the tiny-step rule's ending (IS:5732); it precedes every other arm.
- `P_A := ¬TF ∧ ((KE ∧ GS) ∨ NNn)` — the inertia arm (IS:5758).
- `P_B := ¬TF ∧ ¬P_A ∧ GS ∧ ¬acc` — the chain was called (IS:5810).
- `P_C := ¬TF ∧ ¬P_A ∧ GS ∧ acc` — a plain accept (IS:6127).
- `P_0 := ¬TF ∧ ¬P_A ∧ ¬GS` — no dispatch.
- In `P_B`, `AS := act == kAcceptAsIs` and `UE := ue > 0`. `KEY` is `ipm.line_search_alpha_min`
  (on in scope; written where the code tests it).

The prefixes are the `f651ed1f8` ones with `¬TF` added; a label whose guard text is unchanged in
terms of them is RE-ANCHORED.

## Rung level (context-tagged; `ladderGo`, its SOC arm, `accTest`)

| # | class | label | site | model constructor | guard (code predicate) | sub-labels / suffix | observable? |
|---|---|---|---|---|---|---|---|
| 1 | RE-ANCHORED | `LS_NONE` | IG:1129-1134 | `ladder` with `lsNone` | `lsmode == kNone` | — | **yes** |
| 2 | CHANGED | `RUNG_UNEVAL` | IG:1250-1257 | `ladderGo` `.uneval` arm | the rung was admitted (`j == 0`, or `¬st ∧ amax·α ≥ amin ∧ j < 100`) `∧ ¬ev` | `/FIRST` iff `first_rejection_iter` was −1; `/TINY` iff `ty ∧ j == 0` (the tiny step falls through to the ordinary ladder) | **yes**, except `ctx`: **FLAG** (see the note below) |
| 3 | CHANGED | `RUNG_REJECT` | IG:1271-1301 | `ladderGo` judged, `¬isAcc` | admitted `∧ ev ∧ ¬(ty ∧ j == 0) ∧ ¬is_iterate_acceptable(…, amax·α)` | `/CEILING`, `/MEMBERSHIP`, `/ARMIJO`, `/HPROG` by `cause`; `/MEMBERSHIP·T1` iff `spec` (filter attribution) | **partly**: the verdict is in hand at IG:1287; `cause` and `spec` are locals of IG:2266-2361. **FLAG**: emit the sub-label inside `is_iterate_acceptable` |
| 4 | CHANGED | `RUNG_ACCEPT` | IG:1287-1291 | `ladderGo` judged, `isAcc` | admitted `∧ ev ∧ ¬(ty ∧ j == 0) ∧ is_iterate_acceptable(…, amax·α)` | `/F` iff the switching branch (IG:2323-2331; the funnel's switching is KLV 2026 (10), SA:205-217), `/H` otherwise (IG:2340-2360); `·AUG` iff `aug` (A-7: the filter grew), `·KEEP` otherwise; `·CLEAR` iff `clr` | **partly**: `/F`/`/H`, `·AUG` and `·CLEAR` are inside the strategy. **FLAG** (as 3) |
| 6 | CHANGED | `ACC_LAZY_INIT` | IG:2283-2292 | `lazyInit` | `¬θinit ∨ ¬init` at a test | `/THETA` iff `¬θinit` (θ_min/θ_max derived, IG:2283-2288); `/STATE` iff `¬init` (IG:2289-2292); `/WIPE` iff the instance was restored by a resume since its last reset (F-2: the filter's list emptied, its clear budget kept; the funnel's width re-derived unless `keep`); `/KEEP` iff funnel `∧ keep` (IG:2371-2374) | **no**: both flags are private. **FLAG**: hook at IG:2283 |
| 7 | RE-ANCHORED | `ACC_HEUR_CLEAR` | IG:2706-2710 | `filterRegister` clear arm | `clr` on an accept | — | **no**: `report.filter_resets` (IG:2753) is the *live* counter at phase end, which resume and retraction rewrite; it does not count clear **events**. **FLAG**: hook at IG:2707 (IF-1's replay needs it) |
| 8 | CHANGED | `SOC_SKIP` | IG:1313-1314 (ladder gate); IG:1647, 1655, 1673, 1705 | the ladder's SOC arm declines at rung 0 | rung 0 judged and rejected, then: `/GATE` (`¬KEY ∨ st ∨ early_soc_ == null ∨ early_soc_alphap_ == null ∨ in_watchdog_`: the capped path has `early_soc_alphap_ == null`, IS:5574-5595, and soc = 0 has no `early_soc_`), `/NESTED` (IG:1654-1655), `/NO_TRIGGER` (`¬soc_should_trigger`, IG:1668-1673), `/SEED_UNEVAL` (IG:1696-1705), `/DEFENSIVE` (`max_soc ≤ 0` after narrowing, IG:1645-1647; IFP-10) | as listed | **partly**: `/SEED_UNEVAL` is the log delta; the others need `soc_steps` unchanged plus the gate's inputs. **FLAG**: hook at IG:1313 |
| 9 | CHANGED | `SOC_ACCEPT` | IG:1318-1329 (procedure IG:1803-1805, 1572-1580) | the ladder's SOC arm, accepted correction `k` | rung 0 rejected `∧` the procedure returned `kRetry` | `k` = `soc_steps` delta − 1 | **yes** (`ML.soc_accepted`, `Citer.soc`; counter at IS:5624-5625) |
| 10 | CHANGED | `SOC_STOP` | IG:1749, 1812, 1826, 1829; ISOC:72-77, 108-123 | `socGo` stop arms | the procedure ran ≥ 1 correction and returned `kAcceptAsIs`; the ladder continues at rung 1 | `/NONFINITE_DIR` (IG:1748-1749), `/TRIAL_UNEVAL` (the corrected point threw: no θ reading, IG:1810-1812), `/ACCUM_UNEVAL` (IG:1820-1826), `/STAGNATED` (`θ > 0.99·prev`), `/CAP` (`corrections ≥ max_soc`) | **partly**: that SOC ran and failed is visible (`soc_steps` delta > 0, `¬ML.soc_accepted`); the **reason** is local to `soc_run_loop`. **FLAG** |
| 51 | NEW | `LADDER_ALPHA_MIN_EXIT` | IG:1227-1232 | `ladderGo` exit `.alphaMin` | `KEY ∧ j > 0 ∧ ¬st ∧ amax·α < amin` | — | **yes** for `MAIN` (`ML.alpha_min_exit`, `ML.alpha_min`; counter IS:5628-5629) |
| 52 | NEW | `LADDER_TRIAL_BOUND_EXIT` | IG:1233-1236 | `ladderGo` exit `.bound` | `KEY ∧ j > 0 ∧ ¬st ∧ amax·α ≥ amin ∧ j ≥ 100` | — | **yes** for `MAIN` (`ML.trial_bound_exit`) |
| 53 | NEW | `RUNG_TINY` | IG:1263-1270 | `ladderGo` tiny arm (`acc := tiny`) | `ty ∧ j == 0 ∧ ev` (`ty` only on `MAIN`, outside restoration, IS:5566-5573) | — | **yes** (`ML.tiny_step`) |
| 54 | NEW | `SOC_SINGLE_TRIAL` | IG:1223-1226, within the corrected trial's call IG:1792-1801 | `socGo`'s one test per correction | `st` (the corrected point's ladder): rung 0 only, then the `j > 0` break | `/ACCEPT`, `/REJECT`, `/UNEVAL` | **partly**: the verdict lands in a local `trial_iter` (IG:1792). **FLAG** (as the note below) |

**Note on the context tag.** `generic_line_search` cannot tell whether it was called by the main
path or by a SOC correction except through `ctx.single_trial_`/`ctx.soc_reference_step_`
(IG:1204-1205), which are set for the corrected trial only. The tag `SOC/k` needs `k` passed in.
**FLAG.**

- **5 · OBSOLETE.** `LADDER_EXHAUSTED` (`ls_iters == m`): the ladder reads no rung count under the
  key (IG:1189-1190, 1220-1222); its exits are 51, 52 and, for a corrected trial, 54.

## Link level (`chainRun`)

| # | class | label | site | model constructor | guard (code predicate) | sub-labels | observable? |
|---|---|---|---|---|---|---|---|
| 13 | CHANGED | `WD_FORWARD` | IG:1929-1935, 1943-1950, 1972-1983 | `chainRun` `.watchdog`: nested bypass, or outcome `accumulate`/`progress` | `/NESTED_BYPASS`: `nA` (the watchdog does not step inside a nested phase, IG:1926-1935); else `wdo ∈ {kAccumulate, kTrialProgress}` | `/NESTED_BYPASS`, `/ACCUMULATE`, `/PROGRESS`; `/MU_RESET` iff armed and `μ ≠ snapshot_mu_` (WD:122-127) | **partly**: `/NESTED_BYPASS` from `nA`; `wdo` is local to IG:1940 and neither outcome moves a counter. **FLAG**: hook at IG:1941 |
| 14 | RE-ANCHORED | `WD_ARMED` | IG:1952-1966, 1968-1970 | `.watchdog`, `armedO` | `wdo == kArmed` | — | **yes**: `wa == 1` |
| 15 | RE-ANCHORED | `WD_RELAX` | IG:1967-1970 | `.watchdog`, `relax` | `wdo == kTrialRelax` | — | **yes** by elimination: `dep == kRecoveryDepthWatchdog ∧ act == kAcceptAsIs ∧ wa == 0` |
| 16 | RE-ANCHORED | `WD_REVERT` | IG:1985-2010 | `.watchdog`, `revert` | `wdo == kTrialRevert` | — | **partly**: `dep == kRecoveryDepthWatchdog ∧ act == kRetry` is shared with 55. **FLAG**: hook at IG:1985 |
| 17 | CHANGED | `FS_PASS` | IG:2105-2113, 2139-2140, 2147-2148 | `.feasSwitch` pass-through | `act_in ≠ kAcceptAsIs ∨ dep ≠ unresolved` (`/RESOLVED`); else `restoration_ == nullptr` (`/NO_STRATEGY`, unreachable) or `is_active()` (`/ACTIVE`); else, **nested under `KEY`**: `soft > 10 ∧ ¬pm` (IG:2139-2140, after 55 and 18 declined); **otherwise** (proximal): `¬pm` (IG:2147-2148) | `/REFUSED/ALMOST_FEASIBLE` iff `θfs ≤ 10⁻²·tol` (nested, `KEY`), `/REFUSED/NEAR_FEASIBLE` iff `θfs ≤ 0.1·tol` (proximal), `/REFUSED/BUDGET` iff the counted entries `≥ Mr` (`ent − ret` nested, `ent` proximal) | **partly**: `pm` is a Bool; the reason is derivable from `θfs`, `ent` (readable at the driver) and `ret` (private: **FLAG**) |
| 18 | CHANGED | `FS_SOFT` | IG:2135-2137 | `.feasSwitch` soft arm | unresolved `kAcceptAsIs ∧ ¬on ∧` nested `∧ KEY ∧ ¬cw ∧ soft ≤ 10` — **no `pm`**: under the key the soft step precedes the entry test (WB06 §3.3.2, A-9 order) | — | **yes** (`act == kSoftFeasibilityStep`) |
| 19 | CHANGED | `FS_SWITCH` | IG:2141-2142 (nested), 2182 (proximal) | `.feasSwitch` switch arm | unresolved `∧ ¬on ∧ pm ∧ ¬cw ∧` (nested `∧ soft > 10`, or proximal) | `/AFTER_SOFT` iff nested | **yes** (`act == kSwitchToFeasibility`) |
| 55 | NEW | `FS_WD_CANCEL` | IG:2129-2133 (nested, `KEY`); IG:2155-2159 (proximal, after `pm`) | `.feasSwitch` cancel arm | unresolved `∧ ¬on ∧ cw` (proximal: `∧ pm`) | `/NESTED`, `/PROXIMAL` | **partly**: shares `dep == kRecoveryDepthWatchdog ∧ act == kRetry` with 16. **FLAG**: hook at IG:2130, 2156 |

- **11 · OBSOLETE.** `EXT_ACCEPT`: extended backtracking is inert under the key (IG:1867-1868).
- **12 · OBSOLETE.** `EXT_EXHAUSTED`: same reason; the link returns `kAcceptAsIs` without a test.

## Step level (`dispatch`; exactly one per iteration reaching IS:5732)

| # | class | label | site | `StepClass` | guard (code predicate) | sub-labels / suffix | observable? |
|---|---|---|---|---|---|---|---|
| 20 | CHANGED | `STRATEGY_ACCEPT` | IS:6127-6135 | `strategyAccept j` | `P_C ∧ lsmode ≠ kNone ∧ ¬ML.tiny_step ∧ ¬ML.soc_accepted` | `/F`, `/H`, `·AUG` (rung 4); `/FIRST` iff `j == 0` (never compared with α_min); `/CAPPED` iff `cap < 1` | **yes** (sub-labels carry rung 4's FLAG) |
| 21 | RE-ANCHORED | `LS_NONE_ACCEPT` | IS:6127-6135 | `lsNoneAccept` | `P_C ∧ lsmode == kNone` | — | **yes** |
| 23 | CHANGED | `WD_ARM_COMMIT` | IS:5969-5980 | `wdArmCommit` | `P_B ∧ AS ∧ ¬UE ∧ dep == kRecoveryDepthWatchdog ∧ acc ∧ wa == 1`; commits `α := 1` (the first trial, tested and rejected) | — | **yes** (counter IS:5978-5979) |
| 24 | CHANGED | `WD_RELAX_COMMIT` | IS:5969-5980 | `wdRelaxCommit` | as 23 with `wa == 0` | — | **yes** |
| 25 | CHANGED | `SOC_COMMIT` | IG:1324-1328 → IS:6127-6135 | `socAccept k` | `P_C ∧ ML.soc_accepted` (a ladder accept, notified; the chain's `kRetry`-SOC arm is unreachable, IG:1632-1633) | `·FED` is gone: no watchdog step on an accepted iteration | **yes** (`Citer.soc`; counter IS:5624-5625) |
| 27 | CHANGED | `WD_REVERT_COMMIT` | IS:5982-5985 | `wdRevert` | `P_B ∧ act == kRetry ∧ dep == kRecoveryDepthWatchdog ∧ wdo == kTrialRevert` | — | **partly** (16's FLAG separates it from 63) |
| 28 | CHANGED | `SWITCH_ENTRY` | IS:6016-6020 | `switchEntry` | `P_B ∧ act == kSwitchToFeasibility ∧ ¬(KEY ∧ nested ∧ ok)` | — | **yes** (`kRestorationEntered` message) |
| 29 | CHANGED | `SOFT_STEP` | IS:6048-6072 | `softStep` | `P_B ∧ act == kSoftFeasibilityStep ∧ sr` (after 68) | `/ZERO_PD` is gone (`curr_pd = 0` no longer short-circuits, IS:2264) | **yes** (counter IS:6070-6072) |
| 30 | CHANGED | `SOFT_ESCALATE` | IS:6111-6116 | `softEscalate` | `P_B ∧ act == kSoftFeasibilityStep ∧ ¬sr ∧ ¬(KEY ∧ ok) ∧ (¬KEY ∨ pm)` | `/UNEVAL` iff the soft trial logged an error | **yes** |
| 31 | RE-ANCHORED | `ASIS_RECENTER` | IS:5840-5843 | `asIsRecenter` | `P_B ∧ AS ∧ nA ∧ dep == unresolved ∧ ¬rc` | — | **yes** |
| 32 | RE-ANCHORED | `UNEVAL_ACCEPTABLE_STOP` | IS:5881-5886 | `unevalAcceptableStop` | `P_B ∧ AS ∧ ¬(nA ∧ dep == unresolved ∧ ¬rc) ∧ UE ∧ ¬on ∧ ok` | `/OVER_WD` iff `dep == kRecoveryDepthWatchdog` | **yes** |
| 33 | CHANGED | `UNEVAL_ENTRY` | IS:5895-5905 | `unevalEntry` | as 32 but `¬(¬on ∧ ok) ∧ restoration_ ∧ ¬on ∧ pm ∧ ¬cw` | `/OVER_WD` iff `dep` was `kRecoveryDepthWatchdog` **before** IS:5905 overwrites it | **partly**: the pre-overwrite `dep` is gone after IS:5905. **FLAG**: capture at IS:5895 |
| 34 | RE-ANCHORED | `UNEVAL_ABORT` | IS:5906-5925 | `unevalAbort` | as 32 but neither stop nor (`restoration_ ∧ ¬on ∧ pm`) | `/OVER_WD` | **yes** |
| 35 | RE-ANCHORED | `INERTIA_ACCEPTABLE_STOP` | IS:5760-5766 | `inertiaAcceptableStop` | `P_A ∧ NNn ∧ ¬on ∧ ok` | — | **yes** |
| 36 | RE-ANCHORED | `INERTIA_RECENTER` | IS:5767-5776 | `inertiaRecenter` | `P_A ∧ ¬35 ∧ nA ∧ ¬rc` | `/PHANTOM` iff `KE ∧ GS ∧ acc0` (design correction 2; now also through an in-ladder SOC accept) | **partly**: `acc0` is overwritten at IS:5643. **FLAG**: capture at IS:5641 |
| 37 | CHANGED | `INERTIA_ENTRY` | IS:5787-5796 | `inertiaEntry` | `P_A ∧ ¬35 ∧ ¬36 ∧ restoration_ ∧ ¬on ∧ pm ∧ ¬cw` | `/PHANTOM` as 36 | **partly** (as 36) |
| 38 | RE-ANCHORED | `NO_NUMERICS_ABORT` | IS:5797-5801 | `noNumericsAbort` | `P_A ∧ ¬35 ∧ ¬36 ∧ ¬(restoration_ ∧ ¬on ∧ pm) ∧ NNn` | — | **yes** |
| 39 | RE-ANCHORED | `SINGULAR_ABORT` | IS:5802-5807 | `singularAbort` | `P_A ∧ ¬35 ∧ ¬36 ∧ ¬(restoration_ ∧ ¬on ∧ pm) ∧ ¬NNn` | `/PHANTOM` as 36 | **partly** (as 36) |
| 40 | RE-ANCHORED | `NO_DIR_NONFINITE` | IS:5607-5609 → IS:6220 | `noDirNonfinite` | `P_0 ∧ ¬NN` | — | **yes** (`Citer.h_facs == −1`) |
| 41 | RE-ANCHORED | `NO_DIR_HARD` | IS:5442-5444 → IS:6230-6269 | `noDirHard` | `P_0 ∧ NNh` | `/AT_GUARD` iff `kkt_no_numerics_at_guard` | **yes** |
| 42 | RE-ANCHORED | `GIVE_UP` | IS:6119-6122 | `giveUp` | `P_B ∧ act == kGiveUp` | — | unreachable (DP-13); the arm throws `logic_error` |
| 56 | NEW | `TINY_ACCEPT` | IG:1263-1270 → IS:6127-6135 | `tinyAccept` | `P_C ∧ ML.tiny_step` | — | **yes** (`ML.tiny_step`; counter IS:5649-5651) |
| 57 | NEW | `TINY_FLOOR_ACCEPTABLE_STOP` | IS:5732-5747 | `tinyFloorAcceptableStop` | `P_T ∧ ok` | — | **yes** (stop detail) |
| 58 | NEW | `TINY_FLOOR_STALL` | IS:5732-5757 | `tinyFloorStall` | `P_T ∧ ¬ok` | `/PHANTOM` iff `GS ∧ acc0` (the ladder ran and is discarded) | **yes** (`/PHANTOM`: FLAG as 36) |
| 59 | NEW | `INERTIA_WD_CANCEL` | IS:5777-5786 | `inertiaWdCancel` | `P_A ∧ ¬35 ∧ ¬36 ∧ restoration_ ∧ ¬on ∧ pm ∧ cw` | — | **yes** (`dep == kRecoveryDepthWatchdog` in the histogram, IS:5809) |
| 60 | NEW | `UNEVAL_WD_CANCEL` | IS:5887-5894 | `unevalWdCancel` | as 32 but `¬(¬on ∧ ok) ∧ restoration_ ∧ ¬on ∧ pm ∧ cw` | — | **yes** (as 59) |
| 61 | NEW | `LS_FAIL_ACCEPTABLE_STOP` | IS:5926-5947 | `lsFailAcceptableStop` | `P_B ∧ AS ∧ ¬(nA ∧ dep == unresolved ∧ ¬rc) ∧ ¬UE ∧ dep == unresolved ∧ ¬acc ∧ KEY ∧ ¬on ∧ ok` | — | **yes** (counter IS:5940) |
| 62 | NEW | `LS_FAIL_STALL` | IS:5948-5967 | `lsFailStall` | as 61 but `¬(¬on ∧ ok)` | `/RESTO_OFF`, `/ACTIVE_RECENTERED` (`nA ∧ rc`), `/ACTIVE_PROX` (`on ∧ ¬nA`), `/REFUSED_ALMOST` / `/REFUSED_NEAR` / `/REFUSED_BUDGET` (from 17); `/ALPHA_MIN` vs `/TRIAL_BOUND` (from `ML`) | **yes** |
| 63 | NEW | `WD_CANCEL_RETRY` | IS:5982-5985 (after 55) | `wdCancel` | `P_B ∧ act == kRetry ∧ dep == kRecoveryDepthWatchdog ∧ wdo ≠ kTrialRevert` | — | **partly** (16's FLAG) |
| 64 | NEW | `SWITCH_ACCEPTABLE_STOP` | IS:6003-6015 | `switchAcceptableStop` | `P_B ∧ act == kSwitchToFeasibility ∧ KEY ∧ nested ∧ ok` | — | **yes** |
| 65 | NEW | `SOFT_FAIL_ACCEPTABLE_STOP` | IS:6073-6084 | `softAcceptableStop` | `P_B ∧ act == kSoftFeasibilityStep ∧ ¬sr ∧ KEY ∧ ok` | — | **yes** |
| 66 | NEW | `SOFT_REFUSED_STALL` | IS:6085-6110 (live part IS:6102-6110) | `softRefusedStop` | `P_B ∧ act == kSoftFeasibilityStep ∧ ¬sr ∧ KEY ∧ ¬ok ∧ ¬pm` | `/ALMOST`, `/BUDGET` (as 17) | **yes** (counter IS:6094-6095) |

- **22 · OBSOLETE.** `EXHAUST_COMMIT`: under the key an exhausted ladder is never committed
  (`alpha = 0`, IS:5926-5968); its successors are 61 and 62.
- **26 · OBSOLETE.** `EXT_COMMIT`: extended backtracking is inert (IG:1867-1868).

**Count at the step level: 32 live labels, the 32 `StepClass` constructors one to one** (21 of the
`f651ed1f8` step labels, 11 NEW).

## Epoch and cap level (`AccEv`, `CapS`)

| # | class | label | site | model | guard (code predicate) | sub-labels / suffix | observable? |
|---|---|---|---|---|---|---|---|
| 43 | CHANGED | `ACC_RESET/MU` | IS:5281-5282 (nested: the remembered μ changed), IS:5289-5290 (`μe`) | `AccEv.muReset` / `resetOp` | as listed; the two sites are exclusive in one iteration (BG-10) | `/DEFERRED` (IS:5282); `/IN_FEAS` iff `inFeas` (the stash survives); `/KEEP_BUDGET` iff filter `∧ θinit` (the clear budget survives, IG:2592-2593); `/KEEP_WIDTH` iff funnel `∧` finite width (IG:2391-2394) | **yes** for the site and `μe`; `/KEEP_*`: `θinit` and the width are private. **FLAG** |
| 44 | CHANGED | `ACC_RESET/PHASE` | IS:8454 (`reset_phase()`) | `PhaseFresh` / `resetPhaseOp` | each phase start in `run_phase_sequence` | — (θ bounds re-armed, clear budget zeroed, funnel width `+∞`) | **yes** |
| 45 | CHANGED | `ACC_ENTER` | IS:1817 | `AccEv.enter` / `enterOp` | inside `enter_feasibility_restoration` | door: `/STALL` (IS:4749), `/INERTIA` (IS:5793), `/UNEVAL` (IS:5897), `/SWITCH` (IS:6016), `/SOFT_ESCALATE` (IS:6112); `·PREPARED` iff filter `∧ prep` (no entry augmentation, IG:2815-2820); `·INF_STASH` iff funnel and the width is `+∞` at the stash (F-3) | **door**: only at the caller. **FLAG** (pass the door into `dispatch_restoration_entry`). `·PREPARED`, `·INF_STASH`: private. **FLAG** |
| 46 | CHANGED | `ACC_RESUME` | IS:1918 | `AccEv.resume` / `resumeOp` | inside `leave_restoration` | route (five): `/NESTED_RETURN` (IS:2042), `/PROX` (IS:4348, IS:4390), `/LOCALLY_INFEASIBLE` (IS:4442), `/TEARDOWN` (IS:6561); `·NO_EXIT_PAIR` iff the filter's `nested_return_test_` (the nested strategy: no exit augmentation on any route, IG:2884-2885); `·INIT_PENDING` iff `¬init` (F-2) | **route**: only at the caller. **FLAG** (pass it in). `·INIT_PENDING`: private. **FLAG** |
| 47 | RE-ANCHORED | `ACC_RETRACT` | IS:3963 | `AccEv.retract` / `retractOp` | a rollback | `/ARMED` iff `armed` (state restored), else `/NOOP` | **partly**: the call is observable (`Citer.rolled_back`); `armed` is private. **FLAG**: hook at IG:2205 |
| 48 | CHANGED | `ROLLBACK` | IS:3940-3963 | `capRollback = some` | `¬failure.empty() ∧ rbv ∧ nc ≥ 10⁻¹²` (the floor is `kLineSearchAlphaMinFloor` under the key, IS:3699-3702) | — | **yes** (`nonfinite_step_rollbacks` delta; `Citer.rolled_back`) |
| 49 | CHANGED | `ROLLBACK_REFUSED` | IS:3940-3948 | `capRollback = none` | `¬failure.empty() ∧ (¬rbv ∨ nc < 10⁻¹²)` | `/INVALID` iff `¬rbv`, `/FLOOR` iff `rbv` (the "step cap floor" suffix, IS:3943-3944) | **yes** |
| 50 | RE-ANCHORED | `CAP_SPENT` | IS:3932-3939 | `capClean` | clean screen `∧ cap_reset_pending` | — | **yes** (`step_cap` before/after) |
| 67 | NEW | `ACC_UNCHECKED` | IG:1268 → SA:156 | `AccEv.unchecked` / `uncheckedOp` | with 53 | — | **yes** (implied by 53) |
| 68 | NEW | `ACC_PREP` | IS:6048-6054 → IG:2838-2844 | `AccEv.prep` / `prepOp` | `P_B ∧ act == kSoftFeasibilityStep ∧ KEY` | `/AUGMENT` iff filter `∧ ¬prep`, `/NOOP` otherwise (funnel: always) | **partly**: `prep` is private. **FLAG** for the sub-label |
| 69 | NEW | `RESTO_RETURN_COUNTED` | IS:2041 (`note_returned`, IRS:130) | the trace's `resume` with the nested-return tag (`nRet`, `GatedEntersC`) | the nested return test passed (IS:4244-4309 → IS:1926-2042) | — | **partly**: the route is in hand at IS:2041; `returned_` is private. **FLAG** for the count |

**Counts: 69 ids. Live labels 64** (rung 13, link 8, step 32, epoch/cap 11). **By class over the 50
`f651ed1f8` labels: 18 re-anchored, 27 changed, 5 obsolete; 19 NEW.**

## Guards that are not code-observable at the emission point (summary)

No guard is fully unobservable: every flagged quantity exists in the code at some line, but not at
the natural emission point. Each needs a narrow `HVEN_TESTING` hook in IS or IG (both are
hven-original Apache-2.0 files; no `notices/` entry is involved):

1. **The rung's context tag** (labels 2–4, 54): not visible inside `generic_line_search` beyond
   `single_trial_`.
2. **The rejection cause, the speculative T1 and the A-7 verdict** (labels 3, 4): locals of
   `SwitchingAcceptance::is_iterate_acceptable`.
3. **Lazy init, its two flags, the keep flag, and heuristic clears as events** (labels 6, 7, 43):
   private members. IF-1's replay cannot use `report.filter_resets`, which is the restorable live
   counter.
4. **The retraction's `armed` flag** (47), **a resume's `init` flag** (46), **`prep`** (45, 68):
   private.
5. **The watchdog's outcome** (labels 13, 16, 27, 55, 63): local to IG:1940; a revert and a cancel
   are both `kRetry` at depth watchdog.
6. **The SOC gate, stop reason and correction index** (labels 8, 10, 54): loop locals.
7. **The pre-force ladder verdict** (labels 36, 37, 39, 58 `/PHANTOM`): overwritten at IS:5643.
8. **The pre-overwrite recovery depth on the un-evaluable entry** (label 33 `/OVER_WD`).
9. **The entry door and the exit route** (labels 45, 46): only the caller knows them.
10. **The returned-phase count** (labels 17 `/REFUSED/BUDGET`, 69): `returned_` is private.

Every guard also reads oracle answers (the trial values, the factorization outcome, μ-events)
**through the values the code stored**. A replay checks the guard against the recorded values; it
cannot re-derive them, which is inherent in condition 1.

## Known open points and disclosures (decided 2026-12-17)

- **Known open point: the funnel width's `+∞` stash at an early entry** (labels 44, 45, 46; IFP-7).
  An entry before the phase's first acceptance test (the stall door at a phase start, IS:4749, or
  a no-numerics inertia entry at the first iteration, IS:5793) stashes the funnel width `+∞` (the
  phase reset set it, IG:2398), and the exit re-base keeps `+∞` (IG:2535-2536). If the episode
  made a test, the funnel then admits every θ ≤ θ_max until the next μ-event re-derives the
  width. A test-less episode is harmless: the entry's reset clears `init` and `keep`, so the first
  test after the exit re-derives the width. **Registered for the funnel work (v0.2.4); not a
  release item.** Model statement: `funnel_inf_stash_persists` (statements note §4, item 6).
- **Disclosure: the tiny-floor arm discards a ladder that ran** (labels 57, 58). With
  `tiny_step_floor` the tiny test is skipped (IS:5566), the ladder runs and may register an
  accept, and IS:5732-5757 then stop the phase with α = 0. Harmless: the phase ends there, and the
  acceptance state it leaves is not used again.
- **Confirmed intended: a failed line search inside an active restoration phase ends the phase**
  (labels 61, 62; IS:5926-5967): restoration has failed, as in Ipopt. For the nested strategy this
  happens once the one-shot re-centre is spent; for the proximal switch, at once.
- **Already noted, no further action:** the asymmetric F-2 wipe for the funnel and the retraction
  after a soft step on an all-un-evaluable ladder (statements note §9, items 7 and 9).

## Contract rows ↔ labels (cross-reference)

| labels | rows the guard or sub-label reads |
|---|---|
| 1–4, 51–53 | TE-1 … TE-4, TE-6, TE-8, KD-11, IFP-1, IFP-5, IFP-6, IFP-8, IFP-12 |
| 6, 7 | IFP-7, IFP-11, IFP-12; BG-3 (6 after a μ reset) |
| 8–10, 54 | SC-1, SC-3 … SC-7, SC-10, TE-9, KD-9 (SC-2, SC-8, SC-9 superseded) |
| 13–16, 55 | BG-5, IFP-9, DP-11 |
| 17–19 | DP-1, DP-2, DP-3, DP-10, IFP-13 |
| 20–34, 56, 59–66 | DP-6 … DP-9, DP-11, TE-10, TE-12, KD-8, SC-7 |
| 35–41, 57, 58 | KD-1 … KD-6, DP-6, DP-9 |
| 43–47, 67–69 | BG-2, BG-3, BG-7, BG-10, DP-3 … DP-5, DP-12, IFP-7 |
| 48–50 | KD-8, IFP-1, IFP-2 |

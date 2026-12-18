# Contract sheet: `Env`, the callback, the stop token, the QP stop flag and the clock

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README "Independent review of the base sheets"). Abbreviations are in `README.md`.

## Scope

Every read of the outside world that can change a major's path: the iteration callback (fired at
every push), the `SolveBudget::stop` token, and `steady_clock::now()` against the time limit.
The engine stop flag `qp_stop_` is **not a separate source**: it is the stop token's own flag. The
solve arms it with `arm_qp_stop(detail::stop_flag(budget.stop))` (S:12129), which sets `qp_stop_`
and every QP engine's flag to the token's atomic (S:12661-12675; the lazily created engines are
armed with the same pointer, S:12686, 12717, 12740, 12793). So every `stop_flag_set(qp_stop_)` is
a read of the token (corrected 2026-12-18 at the review; the P0 text listed it as a fourth
source). Design §4: these are nondeterministic Bools at each poll and push. This sheet pins
**where** they are read, and the latch semantics around them.

## Lean signature (text, not compiled)

```lean
inductive CbAction | continue | stop | stopReturnBest
structure Latch where intr tok retBest : Bool                         -- st.interrupted, token_interrupt, stop_return_best

inductive PollSite | exitTest | buildStop | dispatchStop | ladderStop | commitStop | soPoll | timeExit
def envPoll  : PollSite → Bool → Prop := fun _ _ => True              -- any answer
def envPush  : CbAction ⊕ Exception → Prop := fun _ => True           -- any action, or a throw
```

`exitTest`, `buildStop`, `dispatchStop`, `ladderStop` and `commitStop` all read the same token:
the first and the last through `stop_requested()`, the three middle ones through its flag
(`qp_stop_`, ENV-2). They are separate sites, not separate sources. The P1 model carries them as
the independent Bools `token`, `s1`, `s2`, `s3` and `tokC` of `Ans` (`SqpDriver.lean` §9), which
is an over-approximation: it admits every correlation between the reads, including the ones the
shared source forces, so no Lean statement changes. The reads of the same flag inside the QP
oracle (ENV-2) are not poll sites of the model: they are inside the oracle, whose relation admits
any answer. The model's `Latch` (`SqpDriver.lean` §5) has `intr`, `tok` and `retBest`, but no
transition writes or reads `retBest` (ENV-1).

## C++ anchors (verified at `907091f84`)

Callback at push: S:9484-9486 → `fire_iteration_event` S:8950-9016 (latch S:9011-9015) →
`invoke_iteration_callback` S:9034-9044 (rethrows). Exactly-once identity: S:9526-9531. Terminal
row latch restore: S:9540-9548. Token: S:10157, 12255; SO poll S:8300-8311; the sub-driver shares
the token, S:8111-8112. The token's flag armed as the engine flag: S:12129, 12661-12675. Engine
flag polls by the driver: S:10414, 10627, 11106; inside the QP oracle: S:2493, 6456, 6791, 6857,
6862, 12877 and the engines' own polls; cleared for SOC S:11711-11717. Clock:
S:10139-10142; phase time budget S:7935-7941. Finish precedence: S:12413-12443, 12515-12594.
Sub-driver forwarding: S:8029-8096.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| ENV-1 | **One callback per pushed row.** The callback fires inside `push_history`, once per row, and the solve throws `logic_error` unless `events_fired == rows_pushed`. A non-`continue` action sets `interrupted := true` and `stop_return_best := (action = stopReturnBest)`. [R] The `stop_return_best` write has no Lean counterpart (noted 2026-12-18 at the review): `pushLatch` (`SqpDriver.lean` §10) updates only `intr`, and `Latch.retBest` is neither read nor written by any transition. The model therefore does not distinguish a `kStopReturnBest` stop from a `kStop` one (see ENV-6). | S:9484-9486, 9526-9531, 9011-9015 | yes: already asserted in-tree (S:9526-9531); **TRACE**: the action per row | every leaf's push; T3 at the next major; C0 |
| ENV-2 | **Token read sites.** *Corrected 2026-12-18 at the review: the P0 text said "nowhere else on the major's path", which is false, because the engine stop flag is the token's flag (scope).* The stop token is read (i) through `stop_requested()`: at the exit test (`token_stop`, S:10157, only when `¬converged ∧ ¬interrupted`), at the post-push commit poll (S:12255), inside the SO probe (S:8301, in S:8300-8311), and by the sub-driver through the shared token (S:8111-8112); and (ii) through its flag (`qp_stop_` and each engine's flag, armed at S:12129, S:12661-12675): by the driver after the build, the dispatch and the ladder (S:10414, 10627, 11106; ENV-3), inside the QP dispatch's tier bodies (S:6456 SSN tier, S:6791, 6857, 6862 IPQP tier), in the SSN warm grade (S:12877), in the IPQP certified fallback after its ladder (`certified_feasibility_fallback`, S:2493), and inside the engines themselves. The (ii) reads inside the QP oracle are oracle-internal; they reach the driver only through the three polls of ENV-3. [R] Lean is unaffected: `token`, `tokC` and `s1`..`s3` are independent Bools, an over-approximation. | S:10157, 12255, 8300-8311, 8111-8112; S:12129, 12661-12675; S:2493, 6456, 6791, 6857, 6862, 10414, 10627, 11106, 12877 | yes: **static check**: a grep in S for `stop_requested()`, `stop_flag_set(` and `stop_flag(` returns exactly the sites of (i) and (ii) (the engines' internal polls are outside S and outside the check); re-run per re-pin | T3, C0 |
| ENV-3 | **The driver's stop-flag polls.** The flag `qp_stop_` is the stop token's flag (ENV-2), so these are token reads. The driver itself polls it at exactly S:10414 (after the build), S:10627 (after the dispatch) and S:11106 (after the ladder), each leading to T7 through `abandon_stopped_qp` (S:10244-10252), which ends the solve as a token stop when no callback stop is latched (`stop_exit(!st.interrupted)`, S:10251). The same flag is also read inside the QP oracle (ENV-2 (ii)), where a set flag only ends that solve early; those reads have no exit of their own to the driver. The flag is cleared for the SOC re-solve (S:11711-11717). [R] (restated 2026-12-18 at the review) | S:10240-10252, 10414, 10627, 11106, 11711-11717; S:12129 | yes: **TRACE**: labels `STOP/BUILD`, `STOP/DISPATCH`, `STOP/LADDER` | T7 |
| ENV-4 | **Clock reads.** `time_exhausted` reads the clock once per major at S:10139-10142. The restoration phase gets the remaining time (S:7935-7941), and the SO probe polls it (S:8304-8309). [R] | S:7935-7941, 8304-8309, 10139-10142 | yes: **TRACE @ S:10179**: limit sub-label `/TIME` | T4 |
| ENV-5 | **The terminal row does not change the exit.** `end_with_attempt` saves `interrupted` and `stop_return_best`, pushes the terminal row (firing the callback), and **restores** both (S:9540-9548). So a callback stop on a terminal row is a no-op. [R] | S:9540-9548 | yes: **UNIT**: a callback that returns `kStop` on every row; the terminal status is unchanged by the terminal row | every `end_with_attempt` leaf; finish arms |
| ENV-6 | **Finish precedence (transcribed).** `kFinishCurrent`: `converged > interrupted_exit > limit_exit > IterationLimit` (S:12432-12437). Restoration arms: an `interrupted_exit` outranks `st.resto.status` (S:12523-12533, 12567-12577). C0 outranks an accepted step: the step is retracted and the solve ends `kInterrupted` at `x_k` (S:12255-12286), except when a callback asked `stopReturnBest` (`st.interrupted ∧ st.stop_return_best ∧ ¬token_exit`) and the best-point snapshot is valid (`st.mb.snap_valid`): then it returns the snapshot through `finish_best` (S:12274-12275; exception added 2026-12-18 at the review; the model carries no `retBest`, ENV-1). [R] | S:12255-12286, 12413-12443, 12515-12594 | yes: **TRACE**: final status plus the last label's suffix | terminal arms; C0 |
| ENV-7 | **Sub-driver forwarding latches the parent.** With `kIncludeRestoration`, the sub-driver's callback is forwarded, and a non-`continue` action latches the **parent's** `interrupted` (S:8088-8092). [R] | S:8029-8096 | yes: **UNIT**: a callback that stops at depth 1; expect the parent `interrupted` and `stopped_in_recovery` (RS-15) | RS-15 |
| ENV-8 | **The latch is not monotone.** `interrupted` can be **cleared**: by `end_with_attempt`'s restore (ENV-5), and by a restoration exit whose latch came from the phase's own terminal row (`latch_is_phase_terminal_stop`, S:8510-8513, 8896-8900). [R] | S:8510-8513, 8896-8900, 9545 | yes: **TRACE** at the four requester call sites of `enter_restoration` (S:11228, 11498, 12014, 12052): `interrupted` just before and just after each call. (Re-anchored 2026-12-18 at the review: the earlier S:7322/8902 misses the returns at S:7368, 7385, 8514 and 8634; the call sites see every return. The recursive continuation S:8547 is inside the outer call.) | the model's `Latch` must be state, not a monotone flag; RS-15 |
| ENV-9 | **Permission.** Every poll may answer either way at every site. The callback may return any action at any push or **throw**; a throw propagates (S:9038-9041) to the exception terminal. The clock may jump. [R for the rethrow] | S:9034-9044 | **NOT ASSERTABLE**: a permission over all schedules | the model's nondeterminism; the exception leaf |

**Counts: 9 rows. 8 assertable, 1 not assertable.**

## NOT promised (condition 4)

- **No interruption** (fairness), or interruption only at certain majors.
- **The token is stable between two polls.** C0's read at S:12255 may disagree with the exit test's
  read at S:10157 in the same major.
- **The callback returns promptly**, or returns at all. A hang is outside the model.
- **Time is monotone.** `steady_clock` is monotone by the standard [I], but no row needs it,
  because `time_exhausted` is modelled as a free Bool.

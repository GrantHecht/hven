# Contract sheet: `Env`, the callback, the stop token, the QP stop flag and the clock

Code pin `ef0cc6796`. UNREVIEWED (P0). Abbreviations are in `README.md`.

## Scope

Every read of the outside world that can change a major's path: the iteration callback (fired at
every push), the `SolveBudget::stop` token, the engine stop flag `qp_stop_`, and
`steady_clock::now()` against the time limit. Design §4: these are nondeterministic Bools at each
poll and push. This sheet pins **where** they are polled, and the latch semantics around them.

## Lean signature (text, not compiled)

```lean
inductive CbAction | continue | stop | stopReturnBest
structure Latch where intr tok retBest : Bool                         -- st.interrupted, token_interrupt, stop_return_best

inductive PollSite | exitTest | buildStop | dispatchStop | ladderStop | commitStop | soPoll | timeExit
def envPoll  : PollSite → Bool → Prop := fun _ _ => True              -- any answer
def envPush  : CbAction ⊕ Exception → Prop := fun _ => True           -- any action, or a throw
```

## C++ anchors (verified at `ef0cc6796`)

Callback at push: S:9352-9354 → `fire_iteration_event` S:8818-8884 (latch S:8879-8883) →
`invoke_iteration_callback` S:8902-8912 (rethrows). Exactly-once identity: S:9394-9399. Terminal
row latch restore: S:9408-9416. Token: S:10025, 12084; SO poll S:8168-8179; the sub-driver shares
the token, S:7986-7987. Engine flag: S:10282, 10495, 10955, cleared for SOC S:11560-11566. Clock:
S:10007-10010; phase time budget S:7810-7816. Finish precedence: S:12238-12268, 12340-12419.
Sub-driver forwarding: S:7904-7971.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| ENV-1 | **One callback per pushed row.** The callback fires inside `push_history`, once per row, and the solve throws `logic_error` unless `events_fired == rows_pushed`. A non-`continue` action sets `interrupted := true` and `stop_return_best := (action = stopReturnBest)`. [R] | S:9352-9354, 9394-9399, 8879-8883 | yes: already asserted in-tree (S:9394-9399); **TRACE**: the action per row | every leaf's push; T3 at the next major; C0 |
| ENV-2 | **Token poll sites.** The stop token is polled at the exit test (`token_stop`, S:10025, only when `¬converged ∧ ¬interrupted`), at the post-push commit poll (S:12084), inside the SO probe (S:8168-8179), and by the sub-driver through the shared token (S:7986-7987). Nowhere else on the major's path. [R, grep-level] | S:10025, 12084, 8168-8179, 7986-7987 | yes: **static check**: a grep for `stop_requested()` in `run_major` and the caller arm returns exactly these sites; re-run per re-pin | T3, C0 |
| ENV-3 | **Engine stop-flag poll sites.** `stop_flag_set(qp_stop_)` is polled at exactly S:10282 (after the build), S:10495 (after the dispatch) and S:10955 (after the ladder), each leading to T7 through `abandon_stopped_qp` (S:10112-10120). The flag is cleared for the SOC re-solve (S:11560-11566). [R] | S:10112-10120, 10282, 10495, 10955, 11560-11566 | yes: **TRACE**: labels `STOP/BUILD`, `STOP/DISPATCH`, `STOP/LADDER` | T7 |
| ENV-4 | **Clock reads.** `time_exhausted` reads the clock once per major at S:10007-10010. The restoration phase gets the remaining time (S:7810-7816), and the SO probe polls it (S:8172-8177). [R] | S:7810-7816, 8172-8177, 10007-10010 | yes: **TRACE @ S:10047**: limit sub-label `/TIME` | T4 |
| ENV-5 | **The terminal row does not change the exit.** `end_with_attempt` saves `interrupted` and `stop_return_best`, pushes the terminal row (firing the callback), and **restores** both (S:9408-9416). So a callback stop on a terminal row is a no-op. [R] | S:9408-9416 | yes: **UNIT**: a callback that returns `kStop` on every row; the terminal status is unchanged by the terminal row | every `end_with_attempt` leaf; finish arms |
| ENV-6 | **Finish precedence (transcribed).** `kFinishCurrent`: `converged > interrupted_exit > limit_exit > IterationLimit` (S:12257-12262). Restoration arms: an `interrupted_exit` outranks `st.resto.status` (S:12348-12358, 12392-12402). C0 outranks an accepted step: the step is retracted and the solve ends `kInterrupted` at `x_k` (S:12084-12115). [R] | S:12084-12115, 12238-12268, 12340-12419 | yes: **TRACE**: final status plus the last label's suffix | terminal arms; C0 |
| ENV-7 | **Sub-driver forwarding latches the parent.** With `kIncludeRestoration`, the sub-driver's callback is forwarded, and a non-`continue` action latches the **parent's** `interrupted` (S:7963-7967). [R] | S:7904-7971 | yes: **UNIT**: a callback that stops at depth 1; expect the parent `interrupted` and `stopped_in_recovery` (RS-15) | RS-15 |
| ENV-8 | **The latch is not monotone.** `interrupted` can be **cleared**: by `end_with_attempt`'s restore (ENV-5), and by a restoration exit whose latch came from the phase's own terminal row (`latch_is_phase_terminal_stop`, S:8378-8381, 8764-8768). [R] | S:8378-8381, 8764-8768, 9413 | yes: **TRACE**: `interrupted` before and after each `enter_restoration` | the model's `Latch` must be state, not a monotone flag; RS-15 |
| ENV-9 | **Permission.** Every poll may answer either way at every site. The callback may return any action at any push or **throw**; a throw propagates (S:8906-8909) to the exception terminal. The clock may jump. [R for the rethrow] | S:8902-8912 | **NOT ASSERTABLE**: a permission over all schedules | the model's nondeterminism; the exception leaf |

**Counts: 9 rows. 8 assertable, 1 not assertable.**

## NOT promised (condition 4)

- **No interruption** (fairness), or interruption only at certain majors.
- **The token is stable between two polls.** C0's read at S:12084 may disagree with the exit test's
  read at S:10025 in the same major.
- **The callback returns promptly**, or returns at all. A hang is outside the model.
- **Time is monotone.** `steady_clock` is monotone by the standard [I], but no row needs it,
  because `time_exhausted` is modelled as a free Bool.

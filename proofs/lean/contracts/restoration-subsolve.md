# Contract sheet: `Resto`, restoration as a SUB-SOLVE ORACLE

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). P0 APPROVED (2026-12-14); P1 revisions REVIEWED 2026-12-18 (second independent review); the P1 model correction
(corrections 31-33, `contracts/README.md`) REVIEWED 2026-12-16 (with corrections 24-34, README
status). Abbreviations are in `README.md`.
Rows RS-19..RS-21 were added 2026-12-17 with the P3 proofs, at pin `907091f84` (the v0.2.1 release
candidate; its SQP and QP code is byte-identical to `69dd2182c`); REVIEWED with P3, 2026-12-17.
2026-12-17 (P3 review fix round): the depth-1 recursion that the scope below calls HELD is now
proved as P3b (`SqpDriverDepth1`, REVIEWED 2026-12-17); P1/P2 still treat restoration as an
oracle; RS-20 and RS-21 are [R]; RS-17 is consumed by P3b. Row RS-22 was added 2026-12-18 at pin
`907091f84`: P4 and P5 consume it (`RS_22`, notes §2.2). Final review of the P3-P5 package: rows
RS-19..RS-22 and RS-17 as restated are REVIEWED 2026-12-18, with its riders applied (RS-17's
default strategy [R]; RS-19's replay tolerance; RS-21's trace and census; RS-22's assert site).

**Bounds re-pin to `af040ad00` (UNREVIEWED (bounds re-pin statements, 2026-12-18)).** The rows marked so below are re-pinned to the final code pin `af040ad00` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`; final anchor pass done, README correction 40); every other row keeps pin `907091f84`.

**RS-10 and the rows beside it (2026-12-22, reviewed 2026-12-22 by an automated reader) describe
the code AFTER a change that is decided and not merged yet.** The notes of that date in RS-7,
RS-9, RS-10, RS-11, RS-13, RS-15 and RS-18, and the two fields `rowsFin` and `objFin` below, state
the new rule. The rest of each row is the code at its pin, where one flag, `kkt_r.finite`, is in
their place (their conjunction) and every answer that is not finite takes the non-finite exit. The
lines of the new code are not known yet: they are to be read off the commit that makes the change,
and the rows re-pinned to it.

## Scope and decision

The scope decision approves P1/P2 with **restoration as a sub-solve oracle**. The depth-1
recursion (`Sub := Major(role = sub)`) was HELD at P0, because v0.2.1 was to change the
restoration hand-back gates (it did not: notes `sqp-driver-p3p5-statements.md` §0.1); it is
proved since 2026-12-17 as P3b (`SqpDriverDepth1`, REVIEWED 2026-12-17), for the box only. P1/P2
still read restoration through this oracle. So this sheet treats `enter_restoration` (S:7318-8903) in two layers:

1. **Transcribed driver code**: the entry admission and refusals (R0, R1), the admission writes,
   the resume gate and resume writes (R4), the exit bookkeeping (R2, R5, R5', R5''), and the
   control flow of the all-rows continuation (R3). P1 writes these as Lean `if`s. Three guards
   inside them are not transcribed but RECORDED as `SubOut` bits: R3's guard (`r3`),
   `stopped_in_recovery` (`stopped`) and the no-worse comparison (`noWorse`).
2. **The `Sub` oracle**: everything `run_phase` returns (S:7925-8139), including the regularized
   restart (S:8152-8178) and every escape restart (S:8436-8443), together with the `SO` probe
   calls in between (`second-order-probe.md`) and the escape-loop bookkeeping. One call of the
   oracle gives one `SubOut`. The shell consumes **two**: `o₁` from the first phase and `o₂` from
   the all-rows continuation (the recursive `enter_restoration(…, all_rows = true)`, S:8545-8548),
   which it reads only when `o₁.r3` holds. The model knows only the rows below about either.

**The oracle may not promise convergence** (condition 4). In particular it does not promise
that the sub-solve resumes, reduces `h`, or lands in the box.

## Lean signature (text, not compiled)

```lean
inductive SolveStatus                 -- SST:164-182 as the read-back sees it; `other` lumps the rest
  | optimal | infeasible | numError | iterLimit | stalled | workLimit | timeLimit | interrupted
  | other

structure SubOut (n me mi : ℕ) where  -- ONE phase call: its read-back (S:8188-8210) and the bits
                                      -- the shell derives from it
  status     : SolveStatus          -- rs.status: the sub-solve's own status, not `st.resto.status`
  xr         : Option (Vec n)       -- phase_wrapper->original_x(rs.x); none ↔ not all finite
  evr        : Vals                 -- trial_full at xr (S:8199-8201; `NlpEval{}` when xr is not
                                    -- finite); read only with xr = some, by the resume (RS-8)
  rowsFin    : Bool                 -- `finite` of the measurement in which a missing f or gradient
                                    -- is replaced by 0: the constraints, their Jacobians, the row
                                    -- multipliers and the gradient of the Lagrangian formed there
                                    -- are finite at xr. An overflow of that sum counts here.
                                    -- (After the decided change; until it is merged the code has
                                    -- kkt_r.finite = rowsFin ∧ objFin.)
  objFin     : Bool                 -- f and its gradient are finite at xr (after that change)
  feasR boxR hR : ℝ∞ₙ               -- kkt_r.feasibility, box_violation_l1(xr) (S:8566),
                                    -- constraint_violation_l1(evr) (S:8516)
  pricedFeas : ℝ∞ₙ                  -- priced_feasibility (S:8570)
  stalled    : Bool                 -- phase_stalled
  certified  : Bool                 -- the flag as the claiming arm writes it (S:8791-8799): the
                                    -- phase ended optimal with a claim, the second-order check
                                    -- did not refute the point, and
                                    -- feasibility_subsolve_certifies(…) holds; false on every
                                    -- other answer
  stopped    : Bool                 -- stopped_in_recovery (S:8465)
  r3         : Bool                 -- R3's continuation guard (S:8538-8543): reduced rows, not
                                    -- stopped, no phase-terminal latch, no limit, neither feasible
                                    -- nor improving, budget left (`iter + 1 + restoration_iters <
                                    -- eff_max_iter`, S:8543; RS-13)
  noWorse    : Bool                 -- gates_r.no_worse_than(entry_gates) (S:8877-8888)
  spent      : ℕ                    -- Σ phase major_iters folded into restoration_iters (S:7711)
  lamE       : Vec me               -- the sub's selectors (S:8668-8669), installed on a kept
  lamI       : Vec mi               -- general exit (RS-11)
  latch      : Latch                -- st.{interrupted, token_interrupt, stop_return_best} at
                                    -- return (RS-15); installed on every exit and on the resume
                                    -- (RS-8)

structure SubIn (n : ℕ) where
  x       : Vec n                   -- the requester's point
  ev      : Vals                    -- and its values
  cand    : Option (Vec n)          -- the requester's offered start (S:11154-11163, 12006, 12044)
                                    -- for the first phase; `none` for the continuation (S:8546)
  allRows : Bool                    -- the continuation flag (RS-13)
  budget  : ℕ                       -- eff_max_iter - (iter + 1 + restoration_iters) (S:7331, 7675;
                                    -- RS-6)

-- Oracles.sub. `Oracles.Contract` encodes no RS row: RS-6's non-negativity is the type ℕ, RS-12
-- and RS-17 constrain the oracle's inside and are consumed by no P1/P2 statement (RS-17 by P3b),
-- and RS-18 is the permission.
sub : SubIn n → SubOut n me mi → Prop

inductive RestoResult (n : ℕ)
  | refused (s' : DState n)           -- RS-1, RS-2, RS-3 (the requester's state; the continuation
                                      -- has no reachable refusal, RS-13)
  | resumed (s' : DState n)           -- RS-7, RS-8
  | exited  (s' : DState n)           -- RS-9 … RS-11, RS-15

-- Transcribed shell around the oracle, a function of the two sub-solve answers: `o₁` from the
-- first phase and, if `o₁.r3` (with `o₁.xr = some` and `o₁.rowsFin`), `o₂` from the all-rows
-- continuation, which skips the entry refusal and the entry count and never recurses (RS-13).
-- The continuation has no budget-refusal branch: R3's guard implies the budget (RS-13).
def restoStep (cfg : Cfg) (s : DState n) (o₁ o₂ : SubOut n me mi) : RestoResult n

-- The oracle is consulted only past the refusals; `o₂` only when `o₁.r3`, from the admitted
-- state (so its budget is net of `o₁.spent`), with no candidate (S:8546).
def Resto (cfg : Cfg) (O : Oracles) (s : DState n) (cand : Option (Vec n))
    (r : RestoResult n) : Prop :=
  ∃ o₁ o₂, restoStep cfg s o₁ o₂ = r ∧
    (¬ RefuseEntry cfg s false ∧ ¬ RefuseBudget cfg s → O.sub (subIn cfg s cand false) o₁) ∧
    (o₁.r3 = true → O.sub (subIn cfg (admitState s false o₁) none true) o₂)
```

## C++ anchors (verified at `907091f84`)

Entry: S:7318-7402. Sub-driver construction: S:3317-3323, 7587-7675, 7925-7960. Phase run:
S:8140-8178. Read-back: S:8188-8210. Escape loop: S:8266-8444. Stop handling: S:8460-8482.
Non-finite exit: S:8487-8515. All-rows continuation: S:8538-8549. Resume: S:8566-8635. General
exit: S:8654-8902. Admission rule: RH:129-132. Restart radius: S:12655-12659. Requesters:
S:11227-11262 (E2), 11493-11515 (F3), 12006-12029 (X2), 12044-12072 (X3). Finish arms:
S:12515-12594.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| RS-1 | **Entry refusal (transcribed, R0).** `refused` iff `¬allRows ∧ (¬allow_restoration_ ∨ ¬admissible(entries, max_restoration_entries, steps_accepted, accepted_at_resume))`, where `admissible e M a r := e < M ∧ (e = 0 ∨ a > r)`. `allow_restoration_` is false exactly for the sub-driver constructor. [R] | S:7339-7369; RH:129-132; S:3317-3323 | yes: **UNIT** on `restoration_entry_admissible`; **TRACE @ S:7368**: refusal message `s = "nested" / "entry_rule"` | R0; P2 restoration counters (`entries_le_max`, `accept_between_resumes`); SE-1 trigger parity (FH:475-497) |
| RS-2 | **Budget refusal (transcribed, R1).** Otherwise, `spent := iter + 1 + restoration_iters ≥ eff_max_iter → refused`, with `resto.status := IterationLimit`. [R] | S:7331, 7370-7386 | yes: **TRACE @ S:7385**: refusal message `s = "budget"` | R1 |
| RS-3 | **A refusal is a frame.** On `refused`, only `st.resto.{status, reason, detail, kkt, f}` and the three flags reset at S:7326-7328 are written. `x`, `λ`, `ev`, `Δ`, the funnel, `entries`, `used`, `accepted_at_resume` and every counter the model reads are unchanged **by that call**. [R] **Scope (P1 correction, corrected by the P1 model correction, correction 33; reviewed 2026-12-16):** the all-rows continuation's budget refusal (S:7370-7385 inside the recursive call, RS-13) is **not reachable in the code, because R3's guard implies it**: R3 fires only if `iter + 1 + restoration_iters < eff_max_iter` (S:8543), and the recursive call refuses only if the same sum, over the same `iter` (S:8546) and the same `restoration_iters` (every fold precedes S:8543), is `≥ eff_max_iter` (S:7331, 7370). The model's `restoStep` therefore has no continuation refusal; that budget conjunct is part of the recorded bit `r3` (RS-13). Every model refusal returns the requester's state unchanged (`restoStep_refuse`). The earlier reading (a continuation refusal carrying the first phase's admission writes) described a dead path. | S:7326-7386 | yes: **ASSERT**: a snapshot at S:7325, compared at both `return RestorationOutcome::kRefused` sites (S:7368, 7385) | SE-1 `hfrozen`; X2/X3/E2/F3 terminal arms (`kFinishRestoration*` with the requester's state) |
| RS-4 | **Admission writes (transcribed).** `used := true`. `entries := entries + 1` **unless** `allRows`. The guard window is reset. `entry_open := true`. [R] | S:7387-7402 | yes: **TRACE @ S:7402**: `entries` before and after | design §5 `resume_count_le_max` `hR` (entries count **admissions**, not resumes; design finding 5), `entries_le_max` `h0` |
| RS-5 | **Outcome enum.** Exactly one of `refused`, `resumed`, `exited` is returned. The all-rows continuation returns the recursive call's outcome unchanged (S:8547-8548). [R] | SI:1953-1957; S:8547-8548 | yes: **TRACE** at each requester push (S:11253, 11504, 12020, 12065): sub-label `REFUSED/RESUMED/EXITED` (labels file) | E2, F3, X2, X3 split |
| RS-6 | **Budget and spend.** The first phase runs with `max_iterations = eff_max_iter - spent ≥ 1` (S:7675; RS-2 makes it positive). Restarts and escapes get `left ≥ 1` (S:8158-8159, 8332-8335). `restoration_iters` grows by each phase's `major_iters ≥ 0` (S:7711). [R; I for non-negativity] | S:7675, 7711, 8158-8159, 8332-8335 | yes: **ASSERT @ S:7711**: `phase.counters.major_iters >= 0`, and the phase's `max_iterations >= 1` | T4/R1 budget clock `iter + spentResto`; P2 restoration counters |
| RS-7 | **Resume gate (transcribed, R4).** `resumed` iff `xr` finite ∧ `kktFin` ∧ the R3 continuation was not taken (`¬r3`; on a continuation, the gate reads `o₂`) ∧ (`feasible_resume ∨ reduction_resume`) ∧ `¬stopped_in_recovery` (`¬stopped`). Here `feasible_resume := feasR ≤ feasTol`, and `reduction_resume := rrr > 0 ∧ ¬feasible_resume ∧ boxR ≤ feasTol ∧ hR ≤ rrr · h_in ∧ status ∈ {NumericalError, Stalled} ∪ {WorkLimit if stalled} ∪ {Optimal if ¬(pricedFeas > 2·feasTol)}` (so NaN counts as "no claim"), with `rrr = restoration_resume_reduction`. *(2026-12-22, reviewed 2026-12-22 by an automated reader; the code AFTER a change that is decided and not merged yet, README item 42: the resume needs `rowsFin ∧ objFin` in place of `kktFin`. A restoration that claims infeasibility (`Claims`: `status = optimal`, `pricedFeas > 2·feasTol`, not `feasR ≤ feasTol`) never resumes: `claims_no_resume`.)* [R] | S:8487, 8538-8549, 8566-8583; RH:106 | yes: **TRACE @ S:8587**: `feasible_resume`, `reduction_resume`, `h_r`, `box_r`; the replay recomputes the gate | R4; P2 restoration counters |
| RS-8 | **Resume writes (transcribed).** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), UNREVIEWED (bounds re-pin statements, 2026-12-18): the funnel write is `admit_restored_point(h_r) ∘ resume_from_restoration(h_r)`: `resume_from_restoration` is unchanged (the Eq. (13) blend, FC:121-137), and under `dynamic_cast<FunnelStrategy*>` the resume then calls `admit_restored_point(h_r)` (S:8761-8763), `width := max(width, h_r)`, `width_at_last_judge := width` (FC:139-154). Model: `FunnelSt.admit`, `resumeState`'s funnel `admit hR (resume hR F)`, `τ = floorRebase τ hR` (`resumeState_tau`), and membership after every restoration resume (`resumeState_member`). The warm ingest (S:9878) and the watchdog revert (S:9998-9999) are unchanged. Resume block S:8728-8775 (calls S:8756, 8761-8763). Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* `x := xr`; `ev := evr`; `at_start := false`; `λ := 0`; funnel `resume_from_restoration(hR)`, i.e. `τ := (1-κ)·hR + κ·τ`, `judged := false`, `full := false` (FC:121-137), **unclamped**; `accepted_at_resume := steps_accepted`; `full_step_funnel := null`; `Δ := restoration_restart_radius()`; `rej, counted, qpFail := 0`; `rungs := ∅`; `pending := none`; `fp := none`; `stale := true`; `have_seed := false`; QN reset. The latch is the one the phase left (`latch := o.latch`, RS-15): the resume path writes none of `interrupted`, `token_interrupt`, `stop_return_best`, so a stop latched during the phase (S:8088-8091, 8460-8463) survives the resume and ends the solve at the next C0 poll (P1 model correction, correction 31; reviewed 2026-12-16). [R] | S:8596-8633; FC:121-137; S:12655-12659 | yes: **ASSERT @ S:8634**: each listed field, including `st.delta >= trust_region_min`, and the latch fields equal to their values at S:8583 (correction 31) | R4; P2 (f) W3; restoration counters; SqpSignature S3 (rej reset at resume); mirror invariant `fs.isSome ↔ fun.full` |
| RS-9 | **Exit status set.** On `exited`, `resto.status ∈ {Infeasible, NumericalError, IterationLimit, Stalled, WorkLimit, TimeLimit, Interrupted}`, by the switch on `status` (S:8716-8865) or the non-finite exit (S:8496). `Infeasible` appears only from a phase `Optimal` with `pricedFeas > 2·feasTol` (S:8778-8784). *(2026-12-22, reviewed 2026-12-22 by an automated reader; the code AFTER a change that is decided and not merged yet, README item 42: the set is the same, and `Infeasible` still comes only from a claiming phase; it can now come with a missing `f`. Case (b) of RS-10 is a second place that writes `NumericalError`.)* [R] | S:8496, 8716-8865 | yes: **TRACE** at the finish arms S:12534 / 12578: `st.resto.status` within the set | R5; the finish arms |
| RS-10 | **Non-finite exit (R2).** `xr = none ∨ ¬kktFin` gives `exited` with `x` not moved, `λ := 0` (undone by RS-15's entry-point restore when `stopped_in_recovery`, S:8508-8509; P1 review fix round 2026-12-16, finding 2), `duals_cleared := true`, `resto.status := NumericalError`, reason `kRestorationNonFinite`. *(2026-12-22, reviewed 2026-12-22 by an automated reader; the code AFTER a change that is decided and not merged yet, README item 42: the exit is taken in exactly two cases (`NonFinExit`): **(a)** `xr = none ∨ ¬rowsFin`, whatever the phase found; **(b)** `rowsFin ∧ ¬objFin`, the second run over all rows is not due, and the phase does not claim infeasibility. On a continuation both cases read the second answer; the first answer's `objFin` is then not read (`restoStep_second_ignores_objFin`). The writes are those of this row in both cases. If only `f` or its gradient is not finite and the phase claims infeasibility, the exit is the general one, with status `Infeasible`; the excursion is recorded there, with `f_out` NaN when `f` failed. An answer with anything not finite still never resumes (`resumed_finite`). Lean: `exitState_nonfin`, `exitState_general`, `missing_objective_exits`; the status, the reason and the excursion are not in the model.)* [R] | S:8487-8515 | yes: **TRACE @ S:8514**: the reason, and `moved_x == false` | R2 |
| RS-11 | **Moved point is no worse, or certified (R5, R5').** On the general exit, `x := xr`, `at_start := false` (S:8663) and `λ :=` the sub's selectors (S:8657-8677). It is reverted to the entry point, `at_start` included (S:8886; P1 review fix round 2026-12-16, finding 2), iff `¬(status = Infeasible ∧ certified) ∧ ¬stopped_in_recovery ∧ ¬gates_r.no_worse_than(entry_gates)` (`¬noWorse`; S:8877-8888). Hence `moved_x → (Infeasible ∧ certified) ∨ stopped ∨ gates_r.no_worse_than(entry_gates)`. *(2026-12-22, README correction 41, reviewed 2026-12-22 by an automated reader: in this row `status` and `Infeasible` are the PARENT's, `st.resto.status` (S:8877). In terms of `SubOut` the certified verdict is `status = optimal ∧ certified`: the arm of a sub-solve that ended `kOptimal` is the only place that writes `kInfeasible` and the certified flag (RS-9). The model read the sub-solve's `status = infeasible` until then.)* `ev` is **not** updated on exit (`ev_lags_x := true`, S:8662). *(2026-12-22, reviewed 2026-12-22 by an automated reader; the code AFTER a change that is decided and not merged yet, README item 42: the general exit needs `rowsFin`, and `objFin` or the claim. The implication is unchanged. The no-worse comparison reads only the constraints, so it is meaningful with a missing `f`.)* [R] | S:8657-8677, 8877-8888 | yes: **ASSERT @ S:8888**: the implication | R5, R5'; finish arms' returned point |
| RS-12 | **Escape loop is bounded.** Each iteration of the loop (S:8272-8444) either breaks (`stopped`, `¬refuted`, refuted-unevaluable) or increments `escapes_this_entry`. An escape needs `escapes_this_entry < max_restoration_escapes`. The counter is carried into the continuation (S:8268, 8545). So there are at most `max_restoration_escapes` escapes per entry, continuation included. [R] | S:8268, 8334-8335, 8413-8435, 8545 | yes: **ASSERT @ S:8435**: `escapes_this_entry <= max_restoration_escapes` | design §2.2 (`Resto` well-founded); SO-7 |
| RS-13 | **Recursion depth ≤ 1 (R3).** The continuation is entered with `all_rows = true`. Under `all_rows`, `resto_rows` stays empty (S:7565), so R3's guard (which needs `resto_rows`, S:8538) is false in the recursive call. A continuation also skips the entry refusal and `entries + 1` (S:7344-7345, 7388). It passes no candidate (`RestorationCandidate{nullptr, nullptr}`, S:8546; correction 32). R3's guard includes the budget conjunct `iter + 1 + restoration_iters < eff_max_iter` (S:8543), which is exactly the negation of the recursive call's budget refusal (S:7331, 7370) on the same values, so the continuation is never refused; the model records that conjunct in `r3` and has no continuation refusal (RS-3; correction 33). *(2026-12-22, reviewed 2026-12-22 by an automated reader; the code AFTER a change that is decided and not merged yet, README item 42: the second answer is read iff `rowsFin ∧ r3` of the first one, not `kktFin ∧ r3`.)* [R] | S:7331, 7344-7345, 7370, 7388, 7565, 8142, 8174, 8442, 8538-8549 | yes: **ASSERT**: a recursion-depth counter `<= 1` at S:7322; **ASSERT @ S:7370**: `!continuation` when the budget refusal fires (correction 33) | design §2.2 (`Resto` well-founded); RS-4 |
| RS-14 | **No nested restoration; exceptions fold and rethrow.** The sub-driver has `allow_restoration_ = false`, so every request inside a sub-solve is refused by RS-1 (R0 at depth 1). An exception from the sub-solve folds the work already done and is rethrown (S:8121-8133), which gives the parent's exception terminal; `close_entry_on_exception` closes the entry (S:7426-7431). [R] | S:3317-3323, 7426-7431, 8121-8133 | yes: **UNIT**: a model that throws inside restoration; expect `kInterrupted` via `record_interrupted_solve` and `restoration_iters` including the folded phase | R6; the exception leaf |
| RS-15 | **Stop and latch.** A sub-solve that ends `Interrupted` latches the parent (`interrupted := true`, `token_interrupt := true`) unless a callback stop already latched (S:8460-8464). With an entry stash (`stop_possible ∨ callback with kIncludeRestoration`, S:7446-7453), `stopped_in_recovery` returns the **entry** point (S:8469-8482, 8508-8509, 8894-8895). A latch raised by the phase's own terminal row (`latch_is_phase_terminal_stop`) is **cleared** (S:8510-8513, 8896-8900). Only the two exits clear; the resume (S:8583-8635) keeps the latch the phase left, so the model writes `latch := o.latch` on the resume as on both exits (`resumeState`, RS-8; correction 31). The phase writes the requester's own `st` (the forwarder captures `&st`, S:8031; S:8088-8091), so `o.latch` is the whole latch at return, not a delta to merge. *(2026-12-22, reviewed 2026-12-22 by an automated reader; the code AFTER a change that is decided and not merged yet, README item 42: "both exits" stays right: case (b) of RS-10 is the same non-finite exit.)* [R] | S:7446-7453, 8460-8482, 8508-8513, 8894-8900 | yes: **TRACE @ S:8902**: `interrupted`, `stopped_in_recovery`, `moved_x` | R5''; ENV-8 (the latch is not monotone) |
| RS-16 | **Requester bookkeeping.** On a normal return, each requester pushes exactly one row after the call (an exception rethrown by RS-14 pushes none; out of the model's scope, `SqpDriver.lean` "Exclusions"), with `restoration_entered := outcome ≠ refused`. It records `interrupted_exit`/`token_exit` from the latch **before** the push. On `resumed` it continues; otherwise it finishes through `end_with_attempt(kFinishRestorationSeed / Qp)`. The finish arm reads `st.resto`, and the latch outranks the phase verdict (S:12515-12594). [R] | S:11250-11262, 11501-11514, 12017-12028, 12062-12071; 12515-12594 | yes: **TRACE**: labels `LADDER_RESTORATION`, `ROUTED_RESTORATION`, `FLOOR_RESTORATION`, `RESTORE_VERDICT` with the outcome sub-label | E2, F3, X2, X3; the exactly-once push accounting |
| RS-17 | **Sub-driver configuration.** `ropts.trust_region_initial := isfinite(Δ) ? max(Δ, restart) : Δmax`; `ropts.trust_region_max := max(Δmax, ropts.Δinit)`; `trust_region_min` is inherited. `make_strategy` is cleared to the default, which is a fresh `FunnelStrategy` ([R] since 2026-12-18: `make_strategy ? make_strategy() : std::make_unique<FunnelStrategy>()`, S:4475-4477), `equality_basis := false`, `qp_mode := kWalk`, `return_best := kOnAnyNonOptimal`, `row_scaling := false`, `column_scaling := kOff`. The sub-driver re-validates its options (S:3317-3318). [R] (REVIEWED 2026-12-18 as restated) | S:7587-7670, 3317-3318, 4475-4477 | yes: **ASSERT @ S:7671**: `ropts` passes `validated` and `ropts.trust_region_min == opts_.trust_region_min` | P2 (f) for the sub-driver; P3b, the depth-1 recursion (`subRunCfg` refines `subCfg`: `subRunCfg_fields`, `SqpDriverDepth1`); at `907091f84` the `row_scaling`/`column_scaling`/`infinite_bound` forcings (S:7593, 7600, 7604) also give RS-20's box agreement (`HeadWrap`) |
| RS-18 | **Permission and totality.** Beyond RS-6, RS-12 and RS-17, every `SubOut` field is **unconstrained**, for `o₁` and `o₂` alike: `status`, `xr`, `evr`, `rowsFin`, `objFin` (one flag, `kkt_r.finite`, before the change of README item 42), `feasR`, `boxR`, `hR`, `pricedFeas`, `stalled`, `certified`, `stopped`, `r3`, `noWorse`, `spent`, `lamE`, `lamI` and `latch`. The relation models only **returning** calls: a hang is outside the model. It is excluded in shipped code by the phase's own iteration budget (RS-6) [I: rests on the sub-driver's T4 exit. P3b does not prove it: P3b ASSUMES that the sub-solve returns (it reads the returned point, RS-21, and `SubRefines`), and proves nothing about its termination]. | — | **NOT ASSERTABLE**: a permission plus a universal totality claim. P1's consistency model must show a witness `SubOut` for every input. | rule 5 consistency model; condition 4 |
| RS-19 | **The sub-solve keeps the ε-box** *(Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: no longer needed for the parent's box, which RS-23 gives exactly; the P3b discharge stays proved and the ε-statements that read the row are unchanged in text. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.)* (pin `907091f84`). `RS_19 B ε O`: a non-stopped answer with a point (`stopped = false`, `xr = some`), requested from an ε-boxed point `i.x` with an ε-boxed candidate (if any), returns an ε-boxed `xr`. Both installers read it: the resume (`x := xr`) and the kept exit. **Discharged by P3b** (`rs19_of_subRefines`, `SqpDriverDepth1`) from `WrapBox` (RS-20; discharged for the code's wrapper shape by `wrapBox_head`, 2026-12-17), SO-3 (ε-form) and `SubRefines` ([I], pending the test item P3-SUB); stated as a row so that P3a stands alone. Read at the run tolerance `runTol cfg εQP S` (2026-12-17). REVIEWED 2026-12-18. | S:8566-8633 (resume), S:8654-8902 (kept exit) | yes: **TRACE @ S:8633** and at the kept exit (S:8902): `box_violation_inf` of the entry point, of the candidate and of `x_r`; the replay asserts the implication at the run tolerance `runTol = max(boxTol, εQP · S)`, the tolerance the row and `box_reach_depth1` read (`S` the run's largest certificate scale, from the QP-3 TRACE; corrected 2026-12-18: it read `boxTol`) | `resume_inBox`, `box_step`, `box_term`, `box_reach` (P3a, `SqpDriverBox`) |
| RS-20 | **The wrapper** (pin `907091f84`). `Wrap`: the map `orig` is `original_x = y.head(nx)` (SER:430-432); the wrapper box is the model box on the x-block and `[0, +∞)` on the slacks (SER:352-355, `kRestorationSlackBound = +∞`); the start's x-block is `clamp(x_entry)`, or `x_entry` when the rows are not finite at the clamp (SER:357-392), and its slacks are `max(0,·)/σ ≥ 0` (SER:401-408); the sub-driver may clamp its start again (`project_start_point` is inherited, S:4444-4470). [R] for the map, box and start. **[R] since 2026-12-17** (P3 review fix round): the parent's iterate and the wrapper's x-block share coordinates and effective box. The wrapper repeats `resto_base`'s declared box (SER:352-355; `resto_base` is `bridge.model()` or the equality-row-subset view, whose `lower()/upper()` are the model's, equality_basis.cpp:1404-1405); the sub-solve's bridge reads it under the parent bridge's threshold (`ropts.common.infinite_bound = bridge.infinite_bound()`, S:7593, into the sub-driver's options, S:7927, 7942; its lay, S:3453, normalizes every record, `src/model/nlp_model_assembly.cpp:269-270`, as the parent's did, AES:283-288); and it runs in the parent's variables, unscaled (`row_scaling = false`, S:7600; `column_scaling = kOff`, S:7604, so `solve_column_scaled` runs `solve_impl` directly, S:4072-4073; on a column-scaled parent `bridge.model()` is already the scaled model, read under `+∞`: the scaled bridge is built at S:4226-4232 and handed to `solve_impl` at S:4265; S:4211-4218 is the NOT-scaled branch, cited here before the second review fix of 2026-12-17). Lean: `HeadWrap` (these facts as fields) and `wrapBox_head` (`WrapBox` from them). | SER:345-432; S:3453, 4072-4073, 4226-4232, 4265, 7582-7604, 7927, 7942, 8122; nlp_model_assembly.cpp:269-270; AES:283-288; equality_basis.cpp:1404-1405 | yes: **UNIT** on `RestorationModel` (`original_x`, the bounds, the start point); **TRACE @ S:8122**: the sub-driver's x-block bounds equal the parent's `seam.lower()/upper()` | only `WrapBox` is consumed: `Wrap.orig` and `Wrap.start` are unconstrained fields, and every fact P3b uses about them is `WrapBox` (`subChain_inBox`, `rs19_of_subRefines`, `box_reach_depth1`); `wrapBox_head` discharges it for `HeadWrap.wrap` (`box_reach_depth1_head`) |
| RS-21 | **The returned point** (pin `907091f84`). `Returned`: the point a sub-solve returns is the final state's `x`, a terminal state's `x`, or the best snapshot `st.mb.x`, which is taken from `st.x` after the watchdog (S:9949; the watchdog is S:9756-9880), so it is a post-prelude point. **[R]** (census completed 2026-12-17): every `finish(` caller passes `st.mb.x` (S:12208, `finish_best`) or `st.x` (S:12277, 12432, 12495, 12534, 12578); the one exit that bypasses `finish`, the non-finite exit, sets `st.out.x = st.x` (S:9636-9637) and returns through `kFinishManual` (S:9693 → 12402-12412). That arm first asks `best_applies` (S:12405; added 2026-12-18): on the sub-driver, whose `return_best` is forced to `kOnAnyNonOptimal` (RS-17), it usually holds, and the arm returns `st.mb.x` through `finish_best` (S:12405-12406); only when it fails (no snapshot, or `stop_phase_on_qp_failure_` with a curvature switch, S:12230-12236) does the arm return `st.out`, holding `st.x`, without `finish` (S:12408-12412). Both are inside `Returned`. The other writes of `out.x` in S (census completed 2026-12-18): `map_column_scaled_answer` (S:4279, called at S:4640 when `column_caller_seam_` is set) and `record_interrupted_solve`'s column map (S:13540) rescale the answer into caller units; both are inert on the sub-driver, whose `column_scaling` is `kOff` (S:7604, RS-17), so `solve_column_scaled` runs `solve_impl` directly (S:4072-4073) and never sets the column members (S:4257-4258). Exception unwinding (`record_interrupted_solve`, S:13491) is out of scope and returns `st.x` too. REVIEWED 2026-12-18. | `finish` S:13088-13108, callers S:12208 (`finish_best`), 12277, 12432, 12495, 12534, 12578; non-finite exit S:9636-9637, 9693, 12402-12412 (`best_applies` S:12230-12236); column maps S:4072-4073, 4257-4258, 4279, 4640, 13540; snapshot S:9949 | yes: **static check**: the census of `finish(` callers and `out.x` writes in S (`out.x =` and the in-place column maps), re-run per re-pin; **TRACE @ S:13108** and **@ S:12412** (the non-finite exit's bypass of `finish`, taken when `best_applies` fails; added 2026-12-18, since a trace inside `finish` misses it): the returned point equals `st.x`, the terminal state's `x` or `st.mb.x` | `returned_inBox`, `subChain_inBox` (P3b) |
| RS-22 | **The read-back `h_r` is the `h` of the returned evaluation, and nonnegative** (pin `907091f84`; added 2026-12-18; REVIEWED 2026-12-18). `RS_22 O`: every `Sub` answer has `hR = evr.h`, and a finite `hR` is `≥ 0`. The shell computes `h_r = constraint_violation_l1(ev_r)` (S:8516) from the read-back evaluation `ev_r` (S:8485, taken from `trial_full` at `x_r`, S:8199-8201), which is `SubOut.evr`; the resume installs that evaluation (`st.ev = std::move(ev_r)`, S:8597) and re-bases the funnel with the same value (`resume_from_restoration(h_r)`, S:8611), so the resumed state's stored `h` and the re-base read one number. Nonnegativity is EV-4's form at the pin (S:678-692: absolute values plus the positive or NaN parts, so a finite result is `≥ 0`). [R] | S:8199-8201, 8485, 8516, 8597, 8611; S:678-692 | yes: **ASSERT right after S:8516** (moved 2026-12-18 from S:8611, which only the resume reaches): `h_r == constraint_violation_l1(ev_r)` (bitwise, recomputed) and, when `h_r` is finite, `h_r >= 0`. Every path that reads `h_r` passes it: the resume (S:8566-8633, which then installs that `ev_r` unchanged, S:8597) and the general exit (S:8654-8902); the non-finite exit returns at S:8514, before `h_r` exists (worklist P4-RS-22) | `RS_22` (`SqpDriverSr2`), a hypothesis of `sr2_major`, `sr2_major_post`, `hnn_step`, `sr2_prefix`, `sr2_unbounded`, `sr2_h_tendsto`, `sr2_last_resume` (P4); `extract_prefix`, `p5_stay`, `p5_run_inv` (P5'a); `regime5_fStretch_count`, `regime5_combined_count` (P5'b); `sr2_zero_dichotomy`, `zero_dichotomy_not_converge`, `regime5_not_converge` (P5'c); `extract_hvenCritRun` (P5'd). With EV-4 (opened) it keeps `HNN` across a resume |
| RS-23 | **The hand-back point is in the box** (REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18, pin `af040ad00`). `RS_23 B O`: every `Sub` answer's point `xr` lies in `[lb, ub]` exactly. `read_phase` sets `r.x := original_x(rs.x)` and, when it is sized, finite and off the parent box, clamps it (`cwiseMax(lower).cwiseMin(upper)`), counted in `sqp.box_projected_steps` (S:8333-8343). Both installers read it (the resume and the kept exit). The ℝ model cannot represent a non-finite `xr`; the code's non-finite read-back never resumes (RS-10). [R] | S:8333-8343; ECR:268-276 | yes: **ASSERT @ S:8343**: `r.x` sized and finite → `r.x` in `[seam.lower(), seam.upper()]` exactly | `resume_inBox_exact`, `box_reach_exact`, `h_eq_full_reach`, `rgB2_reach` (bounds re-pin Part B) |

**Counts: 23 rows (RS-19..RS-22 at pin `907091f84`; RS-23 at pin `af040ad00`, UNREVIEWED (bounds re-pin statements, 2026-12-18)). 22 assertable, 1 not assertable.** (They were 22 and 21.)

## NOT promised (condition 4)

These rows are deliberately absent. Each one is a convergence or progress fact.

- **Restoration resumes.** Every requester must handle `refused` and `exited`.
- **Restoration terminates with `h` reduced.** A feasible resume (`feasR ≤ feasTol`, an
  inf-norm) may have `hR` (l1) **larger** than `h_in`. Restoration can be entered at a feasible
  point through X2 (the floor with `pred` above noise) or X3. Only `reduction_resume` reads `hR`
  against `h_in`.
- **`hR ≤ τ` at resume** (no funnel widening). The resume rebase is unclamped (RS-8). The
  watchdog comment at S:9808-9810 says the resume "only calls it when h_restored <= feas_tol (so
  h < tau with room to spare)". That is **stale** since `reduction_resume` (S:8573-8579) admits
  `hR > feasTol`. [R both; I that `hR > τ` is reachable]
- **`xr` is in the box**, or within `feasTol` of it, on `feasible_resume`. This is the design's
  `Sub` contract for (a), and it belonged to P3 (HELD at P0). `reduction_resume` checks `boxR ≤
  feasTol`; `feasible_resume` reads `kkt_r.feasibility` ([I] that this includes the box).
  (2026-12-17: the conditional form is now row RS-19: an ε-boxed entry gives an ε-boxed `xr`,
  discharged by P3b under `WrapBox` and `SubRefines`. The unconditional promise stays absent.)
- **The resumed point satisfies the funnel's restoration-exit test** (`member`/`hProgress`;
  design §3e `r_coh`). The resume gates do not read `τ` (S:8566-8583).
- **A certified `Infeasible` exit means the problem is locally infeasible.** The certificate
  checks first-order conditions to tolerance (S:8791-8799), and the second-order check is
  incomplete (SO NOT-promised list).
- **Escapes improve**, or end in a resume.
- **`spent` is bounded by anything tighter than the budget** (RS-6).
- **The sub-solve's trajectory**: anything about its majors. P3b reads the sub-run's majors
  only for the box, through the named hypothesis `SubRefines` ([I], pending P3-SUB), and states
  nothing else about them.

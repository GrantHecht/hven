# Oracle contract sheets: SQP driver model

Status: **P0 APPROVED** by the lead (2026-12-14), with conditions C1-C3. **P1 REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; lead check @ 0c1ffb925):** the P1 top-level definitions are `GlobalizationProofs/SqpDriver.lean`; the P1/P2
statements are `proofs/lean/notes/sqp-driver-p1p2-statements.md`. That review's scope was the six
P1 modules, notes §7 and corrections 15-17. The P1 revisions to these sheets (C1 upgrades
[I] → [R], the C3 header, QP-13, the RS-3 scope, the labels table made final) are UNREVIEWED; they
go into the P2 review. The P2 proofs and corrections 24-34 are REVIEWED
2026-12-16 (`GlobalizationProofs/README.md`, "SQP driver P2 sign-off").

Conditions of the P0 approval:
- **C1.** An [I] row a P2 theorem consumes is either upgraded to [R] by reading the code (and the
  sheet updated) or named in that theorem's docstring as "conditional on contract row X ([I],
  assert pending)". The P1/P2 statements document lists, per theorem, the rows it consumes.
- **C2.** [LINUX-WORKLIST.md](LINUX-WORKLIST.md) holds every ASSERT, UNIT, TRACE and static check
  of these sheets, one line each, and the label-instrumentation points. Keep it in sync.
- **C3.** QP determinism (design Q4) is UNVERIFIED and unused until P5 re-opens; the
  `qp-subproblem.md` header says so.

**Code pin: `907091f84`** (`907091f84535e60f0ae9a374870a013d3b4a3f7a`, the v0.2.1 release
candidate). The anchors were first read at `f651ed1f8` with `git show f651ed1f8:<path>`, re-pinned
to `ef0cc6796` (tag `v0.2.0`) on 2026-12-16 by a scripted byte-identity check of every cited
range (correction 15), and re-pinned to `907091f84` on 2026-12-17 by a scripted
line map and byte comparison of every cited range (correction 35). Nothing was read from a
working tree.
When the driver moves (v0.2.1 changes the failure-step commit, the restoration hand-back gates
and the radius handling), each sheet must be re-pinned row by row. A row whose anchor changed
meaning is struck, not edited silently.

## What a contract sheet is (PROCESS rule 9)

The SQP driver model (P1) is a Lean transcription of `run_major` and its caller arm. Wherever
the driver calls something the model does not transcribe (a QP solve, a model evaluation, a
restoration sub-solve, the clock), the model takes that call as an **oracle**: a
nondeterministic relation `oracle : Input → Output → Prop`. The model then quantifies over
every output that the relation admits.

A contract sheet is the complete list of what the model may assume about one oracle. Each
assumption is a **row**. For each row, the sheet states:

| Column | Meaning |
|---|---|
| id | A stable row id, for example `QP-2`. Theorem docstrings cite rows by id. |
| statement | The postcondition, over the oracle's inputs and outputs. It carries a tag: **[R]** read directly at the cited lines, or **[I]** inferred from code that was read but not traced end-to-end. |
| code anchor | File and lines at `907091f84`. |
| assertable? | **yes**: the shape of the assert or test, and where it would sit. **NOT ASSERTABLE**: why not. |
| consumed by | The design constructor (N1, T1 … A6, R0 … R6, W1 … W7) or discharge target ((a) … (f), the P2 items) that uses the row. "none in P1/P2" is a legal entry. It means the row is recorded for a HELD phase. |

Rule 9 needs a mapping from each hypothesis to the shape of an assert or test, or a mark that it
is not code-assertable. The "assertable?" column is that mapping. It uses these shapes:

- **ASSERT @ S:L**: an `#ifdef HVEN_TESTING` check in `src/sqp/sqp_solver.cpp` at line L. It
  throws `std::logic_error` in the standalone test executable. This is the same regime as the
  existing `SqpLadderSeam` points (S:10796-10886, S:11111-11120). `docs/testing.md` governs the
  mechanism: the production library never sees it.
- **TRACE @ S:L**: a value emitted under `HVEN_TESTING` (or a trace key) at line L. The Linux
  conformance replay asserts it per major. This is the mechanism of condition 1 and of
  `sqp-driver-conformance-labels.md`.
- **UNIT**: a unit test against a pure helper (`qp_failure_is_retryable`, `shrink_hits_floor`,
  `trust_region_grows`, …) at the pin.
- **NOT ASSERTABLE**: no finite check can decide the row. Examples are quantifiers over all
  inputs and existence claims. Or the check would need state the code does not keep. The reason
  is always given.

Some rows are **transcribed predicates**: a definition the model copies from driver code, such
as `qp_failure_is_retryable`. These are not assumptions about an oracle. The model computes them
from oracle outputs. They are listed so that the oracle boundary is explicit.

## The no-convergence rule (condition 4)

No contract row may smuggle in a convergence fact. Every sheet ends with a **NOT promised**
list. It names the tempting rows that were deliberately left out (for example "the QP returns a
descent step", "restoration terminates with h reduced", "the probe finds a lower point"). A
theorem that needs one of them must carry it as a **named hypothesis**, never as an oracle
contract.

## Sheets

| Sheet | Oracle (design §1.4 / §4) | Rows | Assertable | Not assertable |
|---|---|---|---|---|
| [qp-subproblem.md](qp-subproblem.md) | `Qp`: the whole QP dispatch | 15 | 14 | 1 |
| [model-evaluation.md](model-evaluation.md) | `Ev`: model evaluation | 9 | 8 | 1 |
| [linear-algebra.md](linear-algebra.md) | factorization outcomes the driver branches on | 7 | 5 | 2 |
| [kkt-measurement.md](kkt-measurement.md) | `measure_kkt` and the feasibility gates | 6 | 6 | 0 |
| [second-order-probe.md](second-order-probe.md) | `SO`: the restoration second-order check | 9 | 8 | 1 |
| [soc-subproblem.md](soc-subproblem.md) | `Soc`: build (non-reduced) and re-solve | 9 | 8 | 1 |
| [elastic-ladder.md](elastic-ladder.md) | `Lad`: the elastic ladder's QP outcomes | 10 | 9 | 1 |
| [restoration-subsolve.md](restoration-subsolve.md) | `Resto` with the `Sub` sub-solve oracle | 18 | 17 | 1 |
| [equality-basis.md](equality-basis.md) | `EqbSt`: the opaque equality basis | 9 | 8 | 1 |
| [multiplier-proposals.md](multiplier-proposals.md) | `Pol`: polish and Hessian-free multipliers | 5 | 5 | 0 |
| [environment.md](environment.md) | `Env`: callback, stop token, QP stop flag, clock | 9 | 8 | 1 |
| [floating-point.md](floating-point.md) | the driver's own arithmetic | 18 | 15 | 3 |
| **Total** | | **124** | **111** | **13** |

Also here: [sqp-driver-conformance-labels.md](sqp-driver-conformance-labels.md), the condition 1
LABEL table (FINAL for P1, with its Lean mapping), and
[LINUX-WORKLIST.md](LINUX-WORKLIST.md), the v0.2.1 Linux work order (C2). It holds the 22
path-ending push sites, a stable label for each, the code anchor, and the guard as a predicate
over quantities the code has in hand at the push.

## Conventions

File abbreviations, all at `907091f84`:

| Abbrev. | Path |
|---|---|
| S | `src/sqp/sqp_solver.cpp` |
| SI | `include/hven/detail/sqp/sqp_solver_impl.h` |
| FH / FC | `include/hven/detail/sqp/globalization/funnel.h` / `src/sqp/globalization/funnel.cpp` |
| TRH | `include/hven/detail/sqp/globalization/trust_region.h` |
| RH | `include/hven/detail/sqp/globalization/restoration.h` |
| EH | `include/hven/detail/sqp/globalization/elastic.h` |
| SOCH | `include/hven/detail/sqp/globalization/soc.h` |
| SER | `src/sqp/globalization/soc_elastic_restoration.cpp` |
| SO2H / SO2C | `include/hven/detail/sqp/globalization/second_order_certificate.h` / `src/sqp/globalization/second_order_certificate.cpp` |
| QIA / QIAC | `include/hven/detail/sqp/qp_inexact_acceptance.h` / `src/sqp/qp_inexact_acceptance.cpp` |
| QPP | `include/hven/detail/qp/qp_problem.h` |
| SST | `include/hven/core/solver_status.h` |
| SOPT | `include/hven/sqp/sqp_options.h` |
| OC | `src/sqp/sqp_options.cpp` |
| SVT | `include/hven/sqp/sqp_solver_types.h` |
| AES | `src/sqp/assembly_eval_seam.cpp` |
| EB | `include/hven/detail/sqp/equality_basis.h` |

- The Lean-like signatures are **text, not compiled code**. `ℝ∞` stands for the extended reals
  the design chose for the radius (condition 5). `Vec n` stands for `Fin n → ℝ`.
- "Production build" means `HVEN_TESTING` is undefined. Every row is about the production
  build unless it says otherwise. The `HVEN_TESTING` seams write only oracle outputs, with one
  exception (`disable_hand_off`, see `equality-basis.md`). So every production behaviour is
  also a test-build behaviour, but not conversely.
- The model fixes `strategy = FunnelStrategy` (design §2.2). `judge` is **not** an oracle: it is
  transcribed (FC:37-119), and its state is threaded through every call.
- Tolerance gaps between the exact model and the toleranced code (PROCESS rule 7) are listed in
  `floating-point.md`. Each theorem docstring that cites a row must repeat the gap the row names.

## Scope limits from the lead's ruling

- **Restoration stays a SUB-SOLVE ORACLE.** `restoration-subsolve.md` is the contract of that
  oracle. The depth-1 recursion (`Sub := Major(role=sub)`) is HELD, and no row here assumes it.
- P3 (box), P4 (SR-2) and P5 (criticality extraction) are HELD. Rows that only those phases
  would consume say so in "consumed by", and no P1/P2 statement may cite them.
- The reduced SOC build (`build_reduced_soc_subproblem`, S:4906-4928) is outside the SOC sheet.
- **Exception unwinding is out of scope** (P1 review fix round 2026-12-16, finding 3). The model
  covers normal returns only. Where a sheet's "consumed by" column names "the exception leaf" or
  "the exception terminal" (ENV-9, EV-5, EV-6, QP-11, RS-14, SO-9), it names no model object:
  those rows are recorded for the replay and the unit tests, and no P1/P2 statement consumes
  them.

## Design corrections found while writing P0

The dated records 1-34 below keep the anchors of the pin they were written at: `f651ed1f8` for
1-14 (identical at those lines to `ef0cc6796`) and `ef0cc6796` for 15-34. Correction 35 says how
those lines map to `907091f84`.

These are places where re-reading the code at `f651ed1f8` showed the approved design
(`sqp-driver-transition-design.md`) to be wrong or incomplete. Each needs a one-line fix in
the design before P1 transcribes the affected constructor.

1. **§2.3 liveness caveat.** "A run of rejections is bounded only by maxIter" is incomplete.
   - With `Δ ≡ +∞`, a run can still end through the judge's `kRestore` signature (FC:66-74) or
     through the elastic override. The unbounded run needs rejections that never meet those, for
     example Armijo rejections at `h = 0`.
   - The caveat needs a **cold-solve** qualifier: W2's warm clamp gives a finite radius even when
     `Δinit = +∞`.
   - The FP-sound termination hypothesis is `Δmax < ⊤`. `Δinit < ⊤` suffices only over ℝ (FP-2).
   - Classification and path: `sqp-driver-conformance-labels.md`, "Finding".
2. **§4 `SO` row.** "`x_esc ∈ box` (to confirm [I])" is now [R] over ℝ (SO-3). However,
   "`h(x_esc) < h(x)`" is the `h` of `resto_base`, which is **row-restricted** when the equality
   basis reduces. It is not the parent's full-row `h` (SO-2).
3. **§4 `Qp` Q4 (determinism).** The dispatch reads engine hidden state outside the listed
   inputs: the retry engines, the IPQP warm carry and staged seed, and the iteration-0 hot start.
   Q4 is unverified as stated. Only P5 (HELD) consumes it (QP NOT-promised list).
4. **§1.5.d E3.** `Maj.elastic` is also set, without `Eg`, whenever the IPQP certified fallback
   produced a report (S:10655). E3 is not its only source (EL NOT-promised list).
5. **§1.5.b T5 guard.** It is under-specified. The Hessian-free certificate runs only in the main
   driver, only when **H is the only non-finite block**, the gates are within and work is left
   (S:13204-13221; POL-4).
6. **§1.5.h R4 and a stale code comment.** The design's R4 row is right: the resume re-bases the
   funnel unclamped with `h_r`. But the watchdog comment at S:9676-9678 ("the restoration resume
   only calls it when h_restored <= feas_tol") is stale since `reduction_resume` (S:8441-8447).
   No "no widening at resume" lemma may rest on it (RS NOT-promised list).
7. **§2.1 census.** The 22 is right. The stale "ten" occurs at SI:2055, S:5580, S:8790, S:9131
   and S:12009 as well as SI:1999.
8. **Minor anchors.** Design §4 cites FH:207-215 for the definition of `h`. That is the
   generalization note. The computing code is S:655-669 (EV-4). The driver evaluates through the
   seam (AES:733-773), not through `detail::eval_nlp_values` (EV-3).

## Corrections found while writing P1 (2026-12-14)

9. **Labels `kf`.** The `kf` the S:9493 test reads is the S:9474 measurement. The P5 re-measure
   (S:9663-9664) runs later, on the `kf` branch only. The labels table said "after any P5
   re-measure"; corrected.
10. **RS-3 scope.** "A refusal is a frame" holds per call. A refusal of the all-rows continuation
    (the budget check inside the recursive call) follows the first phase's admission, so the
    requester sees `entries + 1`, `used` and the spend. The model's `refused` carries a state.
    Superseded by correction 33: that refusal is unreachable in the code (R3's guard implies the
    budget), and the model no longer has it.
11. **Design §1.5.f, slack-reset gate.** The gate also needs `ev_trial.all_finite` and
    `restoration_wrapper_ != nullptr` (S:11716-11718), and the reset judge runs only when
    `ev_reset.all_finite` (S:11723). The design row omitted them.
12. **Design §1.5.e F1 and §2.2 (B2 hazard).** The failure-step judge context has the same split
    as the main one: `f_old = st.ev.f` after any B2 move, `h_old = row.violation_l1` before it
    (S:11239-11240). Design §2.2 listed only the main context.
13. **Design §1.5.g C1.** The commit also sets `have_seed := true` (S:12220).
14. **C1 upgrades.** QP-9 and EQ-7 (frames) and FP-5 (radius never NaN) are now [R], by a
    per-field write census of S. QP-13 (the retry rung is fresh) is new, [R].

## Corrections found at the re-pin to v0.2.0 (2026-12-16)

15. **Re-pin `f651ed1f8` → `ef0cc6796` (tag `v0.2.0`), lead condition 2.** Every cited
    `file:line` range in `GlobalizationProofs/SqpDriver.lean`, the P1/P2 note and these sheets
    (including `LINUX-WORKLIST.md` and the labels table, plus the 22 `Label.pushSite` lines) was
    compared byte for byte between the two pins by a script kept outside the repository: 737
    distinct ranges, 733 identical at the same lines, 2 identical at shifted lines, 2 changed.
    - **Shifted (content identical):** SST:53-59 → SST:54-60 (`QpStatus`; `SqpDriver.lean`,
      `qp-subproblem.md`) and SST:162-180 → SST:164-182 (`SolveStatus`; `SqpDriver.lean`,
      `restoration-subsolve.md`). Cause: doc-comment rewording above them in `solver_status.h`.
    - **Changed:** QIA:1-226 and its banner QIA:4-50 (`qp-subproblem.md` "C++ anchors"). Only
      QIA:27-29 differ, a comment: the gloss of "second order unverified" now reads "an H not
      known convex whose inertia read at the answer was not a clean agreement" instead of "a
      nonconvex H without a trusted inertia verdict". No row reads that clause; the cited
      sub-ranges QIA:10, 161 and 196-221 and QIAC:144-175 are identical, so the inexact rule's
      code is unchanged. The anchors stand at the same lines; no model transcription changes,
      and no `Major` constructor cites QIA, so no "INVALIDATED BY" line changes.
    - The v0.2.0 code changes outside these ranges (the walk's mu-free re-read flag in
      `src/qp/walk/walk_engine.cpp`, the SSN `second_order` reset order in
      `src/qp/ssn/ssn_engine.cpp`, the second-order wording in `qp_second_order.h`, `qp_types.h`,
      `qp_options_fields.h`) are not cited by any anchor of these sheets. S, SI, FH, FC, TRH, RH,
      EH, SOCH, SER, SO2H/SO2C, QPP, OC, SOPT, SVT, AES, EB, QIAC, `common_options.cpp` and
      `qn_lift_bridge.cpp` are byte-identical between the
      pins.
    - The other Lean modules of `GlobalizationProofs/` (reviewed batches) keep their own
      `f651ed1f8` pins; this re-pin covers the SQP driver model and its sheets only.
16. **QP-14 (new, [R]).** `pred` is not finite when `p` is not a finite vector. Added to
    `qp-subproblem.md` as the P1/P2 note §3 proposed; the model's `accept_has_step` consumes it.

## Lead rulings on the P1 long push (2026-12-16)

17. **P1/P2 note §7 correction 8 (`Init` and `funnel.full`) resolved by option (A).** `Init`
    (`SqpDriver.lean` §16) gains `s.funnel.full = false`; `mirror_reach` drops its `hfull`
    hypothesis. Anchors, verified at `ef0cc6796`: S:4380-4384 (one strategy per `solve()`, the
    default a fresh `FunnelStrategy`), FH:469 (`bool full_step_ = false;`), and FC:20-31
    (`reset()` does NOT clear `full_step_`, so the fact rests on construction; the lead records
    that as a code item). Scope: the default strategy, and a caller-supplied `make_strategy` only
    if it returns a fresh `FunnelStrategy`. The lead also accepted corrections 9 and 10 of that
    note (`Ans.rbBest`; QP-14 and the path-aware restoration answers), the scope additions and
    the re-pin (15 above).

## P1 review fix round (2026-12-16)

The independent review of P1 at `d1741ec25` raised five blocking findings; the lead checked each
against the Lean source and the v0.2.0 C++ and ruled on all five, plus one addition (finding 6).
P1 stayed UNREVIEWED until the scoped re-review; it is now REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; lead check @ 0c1ffb925).

18. **P1 review fix round 2026-12-16, finding 1: the QP oracle saw the retry rung cleared.**
    `dispS` applies `dispatchState` (`pending := none`, S:10405), and `AnsOk` passed
    `qpIn (dispS …)` to `O.qp`, so the oracle never saw a pending rung. The code READS it first:
    R4's raised regularization at S:10292-10295, R3's algebra engine at S:6942 (in
    `solve_with_walk`, called at S:10403), and clears it only at S:10405. Fix: new
    `preDispS` (prelude, build, the S:10280 disarm, before the clear), `dispS := dispatchState ∘
    preDispS`, and `AnsOk` gives `O.qp` the input `qpIn (preDispS …)`. `O.lad` takes the
    pre-dispatch input too: on the IPQP certified fallback the ladder report is produced inside the
    dispatch (S:10391 → S:2393-2465), before the clear; the direct `run_elastic_ladder`
    (S:10941-10948) runs after it and reads no rung, and one relation covers both. `O.soc` keeps
    the post-dispatch input: the SOC re-solve (S:11555-11570) runs after S:10405 and S:11382 on
    `*engine_` with a fresh override. New lemmas `qpIn_pending` (the dispatch input's `pending`
    is the major-start state's; `dispS`'s is `none`) and `ansOk_qp_pending` (on admitted answers
    the QP oracle admitted `a.qs` at an input carrying that rung).
19. **P1 review fix round 2026-12-16, finding 2: `exitState` never wrote `atStart`.** The code
    sets `st.at_start = false` when it takes the restored point (S:8531) and restores the entry
    value only on the no-worse revert (S:8754, from the S:8528 stash). Fix: `exitState`'s keep
    branch writes `atStart := false`; the revert branch leaves the requester's `atStart`, `x`
    and `λ` (the entry values: the admission writes touch none of them), and the docstring
    lists what moves per branch. **The stop case**, re-checked: when `stopped_in_recovery`
    (S:8333) the revert test is skipped (S:8745-8746), and `return_entry_point` (S:8336-8349)
    puts back `x`, `λ` and `at_start` from the restoration-entry stash (S:7321-7327) on BOTH
    exits (S:8376-8377 non-finite, S:8762-8763 general). The keep branch was right to require
    `stopped = false`. One defect found and corrected: on the non-finite exit the model zeroed
    `λ` even when stopped, but the stash restore undoes the S:8362-8363 zeroing, so a stopped
    non-finite exit now leaves `λ` (only the latch moves). RS-10 and RS-11 in
    `restoration-subsolve.md` gain the same two facts.
20. **P1 review fix round 2026-12-16, finding 3: the exception exit was claimed but not
    modelled.** `FinishArm`'s docstring listed "the exception exit" and the `SqpDriver.lean`
    header said "every code behaviour is a model behaviour", with no arm or constructor behind
    either. Ruling: exceptions are OUT OF SCOPE, and no constructor is added. The claim now reads
    "every normal-return behaviour"; the header lists exception unwinding (callback and
    evaluation throws, the sub-solve's rethrow, QP throws, `record_interrupted_solve` via
    `InterruptedSolveRecorder`, S:11942-11952) under "Exclusions"; `FinishArm`'s docstring, the
    consistency model's unexercised list, the P1/P2 note (§1, §7 item 13), the scope limits
    above and the module README say the same.
21. **P1 review fix round 2026-12-16, finding 5: `commit_width` was weaker than its docstring.**
    Its conclusion `∃ a ctx, τ' = τ ∨ τ' = upd ctx τ` let one invented context match any width,
    and `a` was free. Restated: on answers `a` with `AnsOk`, the leaf's guard (`Pfail ∧ F1g`, or
    `Popt ∧ accepts`), the leaf equation computed from `a`
    (`c = .failureStep (f1J …).1 .commit`, or `c = .accept (acceptKind …) .commit`) and the
    installed funnel (`s'.funnel = (f1J …).2.2`, or `(vOut …).F`), the width is unchanged or ONE
    `upd` at that leaf's context with verdict `acceptH`: `f1Ctx …` for a failure step,
    `(vOut …).ctx` for an accept (the forms `f1J_width` and `vOut_width` already carry).
    Proved; no other proof changed.
22. **P1 review fix round 2026-12-16, finding 6 (lead's addition): the `/START` sub-label read an
    unconstrained answer.** `nonfiniteIterate` and `nonfiniteSubproblem` took the flag from
    `a.atStartPt`, which no oracle constrained, while `at_start_point(st)` reads `st.at_start`
    (S:13184). Fix, the preferred form: the leaves read the STATE's field, `s.atStart` for T1 (read
    at S:9500, before anything writes it) and `(buildState (preludeState …) …).atStart` for T6
    (read at S:10246); the `Ans` field `atStartPt` is removed (no equation in `AnsOk`).
    `runMajor`, `major_nonfiniteIterate_iff` and `major_nonfiniteSubproblem_iff` follow; no proof
    changed beyond the definitions.
23. **P1 review fix round 2026-12-16, finding 4: the consistency model was not realizable.** It
    had `me = mi = 0` with `h = 1` (but `h` is the sum of row violations), and one `x` carried two
    different `h` values. Rebuilt (`SqpDriverModel`): one equality row (`me = 1`, `mi = 0`, no
    bounds), `f(x) = (1 - 2x)²`, `c(x) = 1 - x`, `Ev` the evaluation itself, `Sub` a read-back
    evaluated at its own point. The run keeps its three labels: X1 at `x = 0` (step `p = 1` at
    `Δ = 1`, trial `x = 1`: `f = 1`, `h = 0`, Armijo fails), A1 at `x = 0` (step `p = ½` at
    `Δ = ½`, trial and commit at `x = ½`: `f = 0`, `h = ½`), E2 at `x = ½` (restored point
    `x_r = ¾`: `f = ¼`, `h = ¼`; since one row's inf-norm feasibility is `¼ > feasTol`, it resumes
    by RS-7's REDUCTION disjunct with `rrr = ½`, status `stalled`). Each step fits its radius
    (major 1's step had been a unit step at `Δ = ½`). The docstring states it is a CONTRACT-LEVEL
    witness (the QP and restoration answers satisfy the contract, and are not claimed to be what
    the real engines return); "concrete solve" and "NOT degenerate" are dropped; the unexercised
    list now also names a step strictly inside the radius, a pending rung, the feasible resume,
    restoration exits, and inequality rows and bounds. New deliverables `cm_at_points` (every
    evaluation at its own point, `h = |c(x)|`) and `cm_step_fit`; `cm_graph`, `cm_mirror`,
    `cm_init` and the rest are re-proved.

## Found in the P2 push (2026-12-16; reviewed 2026-12-16)

24. **`IsLeafRun` is unsatisfiable in the model, so three approved P2-B statements are vacuous.**
    `IsLeafRun cfg O seq leaf` asks for an INFINITE run of continuing majors. None exists:
    `iter`, the budget clock (S:10041), rises by one at every continuing major (`cont_iter`);
    every continuing leaf except `ROLLBACK/MEASURE` passed the exit test, so `iter < maxIter` held
    at its start (`cont_budget`, S:10039-10041); and `ROLLBACK/MEASURE` disarms the snapshot it
    consumes (S:9456), so two never follow each other. Proved: `isLeafRun_impossible`
    (`SqpDriverBookPrefix`). LOGICAL COUNTERMODEL class (a fact about the model's hypothesis; the
    code agrees, `eff_max_iter` ends every solve). `book_isSolveRun`,
    `resume_count_le_max_model` and `accept_between_resumes_model` (`SqpDriverRadiusBook`) are
    therefore TRUE BUT VACUOUS (PROCESS rule 6). They stay as approved; the nearest non-vacuous
    forms are the PREFIX forms over a run of `n` continuing majors: `book_isSolveRun_prefix` (the
    run's book, held constant after `n`, is a `SqpRestorationGuards.IsSolveRun`),
    `resume_count_le_max_prefix`, `accept_between_resumes_prefix`. The rule-5 witness applies
    the first two (`p2_book_prefix`); the third needs two resumes and was listed as unexercised (applied since item 21 by
    `p2_accept_between`).
    Superseded in part by correction 26: the three vacuous statements are retired.
25. **Lead rulings on P2-ST2 and P2-SE1 (2026-12-16), recorded.** `stay_run_bounded` carries its
    bound in the statement, `N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 2)`, instead of the approved `∃ B`, and is
    derived from `stay_run_bounded_sharp`, `N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 3`. Both name
    the effective start radius `Δeff = effRadius cfg Δ₀` (`Δ₀` if finite, `Δmax` at `+∞`,
    S:12452-12454) and disclose the exact-ℝ halving (FP-1) as a tolerance gap. The sharp bound
    holds in the model as stated (no countermodel). `se1_request_or_floorExit` is titled a
    CONDITIONAL SCHEMA: its `hroute` is EMPIRICAL and ORACLE-DEPENDENT.
    Superseded in part by correction 27: the stay set includes Z0, and both bounds are restated.

## Lead ruling on correction 24 (2026-12-16; reviewed 2026-12-16)

26. **The vacuous `IsLeafRun` statements are RETIRED; the prefix forms are approved.** A true but
    vacuous theorem in the axiom list reads as evidence it is not. `book_isSolveRun`,
    `resume_count_le_max_model` and `accept_between_resumes_model` (`SqpDriverRadiusBook`) are
    DELETED, with their `globalization-axioms.txt` entries (no helper was theirs alone). The
    APPROVED P2-B run statements are the prefix forms `book_isSolveRun_prefix`,
    `resume_count_le_max_prefix` and `accept_between_resumes_prefix` (`SqpDriverBookPrefix`), over
    a run of `n` continuing majors. They discharge `SqpRestorationGuards.entries_le_max`'s
    `hrun`, `resume_count_le_max`'s `hR` and `accept_between_resumes`'s `hres₁`/`hnores`/`hadm₂`
    on such a run. `isLeafRun_impossible` stays, restated: under the model no solve has infinitely
    many continuing majors, because `iter` rises at every continuing major and `maxIter` binds.
    New: `cont_run_length_le`, a run of `n` continuing majors from `seq 0` has
    `n ≤ maxIter - (seq 0).iter + 1`, so at most `maxIter + 1` from an initial state.
    `ROLLBACK/MEASURE` also raises `iter` (`cont_iter`); it skips the exit test, but it consumes
    the armed snapshot, so it adds the `+1` at most once. `isLeafRun_impossible` is its
    corollary. `IsLeafRun` moved, unchanged, from `SqpDriver.lean` §16 to `SqpDriverBookPrefix`,
    next to its only use.
    Audit of every `SqpDriver*` theorem with an infinite-sequence hypothesis (notes §7 item 19):
    - the prefix forms, `cont_run_length_le` and `stay_run_bounded(_sharp)` constrain only a prefix;
    - `se1_request_or_floorExit` constrains only the X1 prefix and the first major after it, and
      is witnessed (`p2_se1`, `p2_se1_floorExit`);
    - the P1 modules have no such hypothesis.
    No other vacuous hypothesis set was found.
    New rule-5 witnesses (`SqpDriverP2Model`): `p2_run_length`, and a `FLOOR_EXIT_REJECT` route on
    `cmCfgT` from `x = 1` (`p2_floorExit`, `p2_se1_floorExit`, which reaches se1's floor-exit
    conclusion). That route is DEGENERATE in its QP readings: at `x = 1` the linearised row forces
    `p = 0`, and `pred = 0` is recorded.

## P2 review fix round (review of `90726562e`; 2026-12-16; reviewed 2026-12-16)

27. **Finding 1: the P2-ST2 stay set omitted Z0, and the model allowed repeated Z0s.**
    `EQB_HANDOFF_ZERO` (Z0, S:11447-11457) is a continuing leaf that moves neither `x` nor the
    radius, the funnel or `rej`/`counted` (EQ-3), so it belongs to the stay set with X1, F2 and E1.
    It does NOT preserve the rung set: its state is built from `optS`, and `optState`
    (S:11380-11383, `retry_rungs_used = 0` at S:11381) runs before the Z0 test (S:11451), so a Z0
    CLEARS the rungs and the rung budget restarts after it (`eqbHandoffZero_frame`). Code facts at
    `ef0cc6796`: `hand_off_equality_basis` sets `eb.on = false` and `eb.suspect = false`
    (S:4697-4699); the only write of `eqb.on := true` is the solve start (S:6200,
    `st.eqb.on = opts_.advanced.equality_basis && seam.me() > 0`); every other write sets it
    false (S:4688 `maybe_switch_off_equality_basis`, S:4709 `refuse_equality_basis`, and the
    hand-off reached from the stale rebuild S:10149 and from Z0 S:11452); `refresh_equality_basis`
    and `recompute_equality_basis` never write `on`; `recompute_after_qp_failure` returns at once
    unless `eb.on` (S:4798); no rollback or restoration path writes `st.eqb`. Hence at most one Z0
    per solve. The model recorded the Z0 reading `a.eqbOn` and the written bases (`a.eqbB` at the
    stale rebuild, `a.eqbRung` at `take_rung`, `a.eqbZ` at Z0) as answers tied to nothing (the
    declared `O.eqb` is not consulted by `AnsOk`), so it allowed a Z0 at every major. Fix, in
    `SqpDriverStay` (reviewed 2026-12-16): the new row EQ-9 of `equality-basis.md`, entered as the
    conformance `EqbConform on cfg s a` of a major's answers through a projection
    `on : σ.Eqb → Bool` (the code's `eqb.on`; clauses `rebuild`, `rung`, `view`, `handOff`, one
    per in-loop write and the reading), and `MajorEqb` (a major realized through `runMajor` by
    admitted, conforming answers; a `Major` under QP-14, `MajorEqb.major`). Proved:
    `eqb_on_step` (along a conforming major `on` never rises, and a Z0 starts on and ends off),
    `z0_at_most_once` (at most one Z0 along any conforming run), `stay_run_bounded_count` (every
    X1 / F2 / E1 / Z0 run has `N ≤ 4·(A + Z) + 3`, `A` the halving budget, `Z` the number of Z0s,
    no conformance needed), and the RESTATED `stay_run_bounded_sharp`
    (`N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 7`) and `stay_run_bounded`
    (`N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 3)`), over `MajorEqb` runs, with QP-14 added as a hypothesis.
    `se1_request_or_floorExit` keeps its statement (its route has no Z0; its proof now uses
    `stay_run_bounded_count`). Satisfiability: EQ-9 holds for the code by the census above; the
    B2 reduce refusal (S:10202-10207), which `buildState` does not transcribe, only clears `on`,
    so the model's `on` bit bounds the code's from above and each clause stays true. In the
    consistency model the equality basis is now `Bool` (`SqpDriverModel`: `Eqb := Bool`, every
    basis of the P1 run `false`; no P1 statement or proof changes), and `SqpDriverP2Model` adds a
    Z0 at `x = 1` with the basis on, followed by the zero-step commit it leaves (`p2_z0_once`,
    `p2_stay_z0`). The old statements were true of X1 / F2 / E1 runs; the module's claim that
    these are the whole stay set was wrong. The equality-basis sheet's NOT-promised
    item "Z0 fires boundedly often" is now promised by EQ-9. Observation for the lead (not changed
    here; P1 is reviewed): `buildState`'s B2 branch also omits the reduce refusal's carry drop
    (`have_seed := false`, S:10206), which the dispatch input `qpIn` reads.
    Superseded in part by correction 34: the B2 reduce refusal fires only on a stale major and is
    covered by the stale branch's `a.eqbB` / `a.dropB`, read as the build's net effect; the
    "not transcribed, upper bound" sentence above no longer describes the model.
28. **Finding 2: the witness headline was false.** `SqpDriverP2Model`'s header and the
    `GlobalizationProofs/README.md` P2 row claimed every non-vacuous P2 theorem was applied to a
    witness; `accept_between_resumes_prefix` and `entries_counts_admissions` were not (the corpus
    had one resume and no exited restoration). Fix: witnesses added and applied: a floor request
    whose restoration EXITS on a third configuration `cmCfgS` (`Δinit = +∞`, `Δmax = 1`,
    `Δmin = ¾`; the sub-solve stops at `iterLimit`, not a resume status; `p2_entries_exited`), and
    the `SqpDriverModel` run extended by an h-type commit and a second resume (`cm_major3`,
    `cm_major4`, `p2_accept_between`). To make the headline exact, `rejectShrink_rungs`,
    `radius_ge_min_init/step/term`, `shrunk_ge_of_not_floor`, `major_radius` and `subCfg_valid`
    are applied too (`p2_reject_nondeg`, `p2_radius_parts`). The headline now reads: every
    theorem named in the P2 README rows is applied to a witness, except the refutation
    `isLeafRun_impossible` (its hypothesis is unsatisfiable by design, correction 24); helper
    lemmas are exercised only through the named theorems.
29. **Finding 6: the SE-1 request witness had a degenerate QP answer.** At `x = 0` the linearised
    row `1 - p = 0` requires `p = 1`; `cmAF` recorded `p = -1/64` (the radius `1/64` excludes
    `p = 1`, so the real QP has no optimal answer there). `p2_se1` now applies
    `se1_request_or_floorExit` to the `cmCfgS` route, whose floor request takes the linearised
    step `p = 1` inside the radius `Δ = 1` (at the floor since `½ < ¾`). The old major T1' remains
    as a witness of `reject_floor_split` (`p2_reject`), labelled DEGENERATE in the module header
    and the README row.

## P2 review fix round, review fix 3, Lean side (2026-12-16; reviewed 2026-12-16)

30. **Review fix 3, Lean side: a non-finite optimal step is EXCLUDED BY ASSUMPTION (QP-15), not
    routed.** Lead ruling. The Lean prose said that routing treats a mis-sized and a non-finite
    answer alike (`QpOut` docstring) and the P1/P2 note said that "the zero test fails on a
    non-finite norm". Both overclaimed. The zero-step test (S:11439-11441) reads
    `step_norm = lpNorm<Infinity>` (S:11134), a `cwiseAbs().maxCoeff()` under Eigen's default
    `PropagateFast`, whose NaN semantics are undefined, and the optimal branch has no `allFinite`
    guard. So the code may take an optimal answer holding a NaN to the unjudged ZERO accept
    (S:11464-11466). The model reads such an answer as `p = none` (so `ZeroStep` is false); that
    reading is faithful only under QP-15, an [I] assumption and an OPEN CODE DEFECT (planned
    v0.2.1 guard), not a checked fact. No QP path has been shown to return `optimal` with a NaN.
    Fixed, prose only (no statement, definition or proof changes): the `QpOut`, `QP_14` and
    `ZeroStep` docstrings (`SqpDriver.lean`), the `accept_has_step` docstring
    (`SqpDriverCases.lean`), the `GlobalizationProofs/README.md` P1 long-push row (QP-15 beside
    "size half on QP-2"), and `notes/sqp-driver-p1p2-statements.md` §3 (the long-push
    obligation) and its "carried" table (a QP-15 row). A grep for other claims that a
    non-finite optimal step is judged or rejected found none: `SqpQuadratic`'s "no judged
    acceptance ever reads a non-finite `pred_df`" is about judged acceptances only and stands.

## P1 model correction (lead ruling, 2026-12-16; reviewed 2026-12-16)

The P1 model was signed off at `0c1ffb925`. These four corrections are the lead's ruling, each
verified against the code at `ef0cc6796`, in one commit so the re-review can scope it.

31. **The latch on resume.** `resumeState` kept the requester's latch and ignored `o.latch`,
    while both exits write `latch := o.latch`. In the code the phase writes the requester's own
    `st`: the forwarder lambda captures `&st` (S:7906) and a nested callback stop sets
    `st.interrupted` and `st.stop_return_best` (S:7963-7966); an `Interrupted` sub-solve sets
    `st.interrupted` and `st.token_interrupt` (S:8328-8331). Only the two exits clear the latch
    (S:8378-8381, S:8764-8768, for a phase-terminal stop). The resume path S:8451-8503 writes none
    of the three fields, and S:8320-8321 says so ("on a resume the latch ends the solve at the
    restored point at the next boundary"). So the code resumes with the stop set and stops at the
    next C0 poll. Fix: `resumeState` writes `latch := o.latch`. No merge: `SubOut.latch` is the
    latch at the call's return (RS-15), which already contains whatever the requester held at
    entry (the writes are in place, and the callback's `stop_return_best` is an assignment, not an
    OR). Rows: RS-8, RS-15; the sheet's `SubOut.latch` comment.
32. **The continuation's candidate.** `Resto` (and `RestoOk` in `SqpDriverRun`) passed the
    requester's `cand` to the all-rows continuation. The code passes
    `RestorationCandidate{nullptr, nullptr}` (S:8414; "a measured candidate's bundle was consumed
    above"). Fix: `none`. Rows: RS-13; the sheet's `SubIn.cand` comment and `Resto` text.
33. **The continuation's budget refusal is unreachable; removed.** `restoStep` had
    `if RefuseBudget cfg s₁ then .refused s₁` before the continuation. R3's guard (S:8411)
    requires `iter + 1 + restoration_iters < eff_max_iter`. The recursive call refuses on budget
    iff `iter + 1 + restoration_iters ≥ eff_max_iter` (S:7206, 7245), with the same `iter` (passed
    at S:8414) and the same `restoration_iters`: every `fold_phase` of the first call (S:8010,
    8042, 8310) precedes S:8411, and nothing between S:8411 and S:7245 writes it (S:8413 writes
    `escapes_carry`, S:7200-7203 the three flags). In the model `s₁ = admitState s false o₁` has
    `s₁.iter = s.iter` and `s₁.spentResto = s.spentResto + o₁.spent`, `o₁.spent` being the first
    call's folded spend (RS-6), so `RefuseBudget cfg s₁` is exactly the code's recursive test, and
    R3's budget conjunct is its negation. Removal was cheap: only `restoStep_admitted`'s proof
    changed. Its first disjunct (`.refused (admitState s false o₁)`) was then never produced and
    has since been removed from the statement (cleanup after review). Every other proof re-closes unchanged.
    The budget conjunct is recorded in the bit `r3` (`SubOut.r3`, RS-13). RS-3's "Scope (P1
    correction)" note and correction 10 are corrected: the continuation's refusal was a dead
    path, and every model refusal returns the requester's state.
34. **B2's reduce refusal: covered by the stale branch, not an omission of the model.**
    `buildState` applies `haveSeed := s.haveSeed && !a.dropB` (and `eqb := a.eqbB`) only in the
    stale branch. The code's B2 reduce refusal (S:10202-10207: `refuse_equality_basis`,
    `drop_row_coordinate_carries`) sits in the B2 block S:10182-10208, which is not gated on
    `stale`. It cannot fire on a non-stale major. B2 needs `¬subproblem_data_finite(st.qp)`. That
    predicate reads `g`, `be`, `bi`, `H`, `Ae`, `Ai` (S:2954-2957), and only the builders and
    `eqb.basis.reduce` write those fields, inside the build (S:10158-10164, S:10196-10202). The
    tier bodies and `limit_subproblem_step` write only `lower`/`upper` (S:6990-6991).
    `stale := false` is written only at S:10170, and the S:10220 guard follows it in the same
    major. A non-finite subproblem there either ends the major terminally (HF certificate
    S:10227-10240, exit S:10245 onward) or rolls back with `stale := true` (S:10242 → S:9455).
    Every `x` move sets `stale` (S:8491, 9455, 9715, 12219) or ends the solve (restoration exits).
    So on a non-stale major the data already passed S:10220.
    The omission was in the documented reading, not in the definition: `Ans.eqbB`/`dropB` were
    documented as the B1 step only, which left B2's carry drop (read by `qpIn`) out of the model on
    a stale major. Fix (docstrings only; no definition changes): they are read as the build's net
    equality-basis effect, S:10131-10207, B2 included. EQ-2 and EQ-9 are updated, and
    correction 27's "not transcribed, upper bound" sentence is superseded. The EQ-9 (rebuild)
    clause still holds, because B2's refusal only clears `on`. The model's unconstrained `a.b2`
    still admits a B2 on a non-stale major with no drop. The code never takes that path, so the
    model only over-approximates there.

## Re-pin to the v0.2.1 release candidate (2026-12-17)

Pin note (2026-12-17): the anchors were computed at `f6d11276a`; `907091f84` is `f6d11276a` plus one comment-only commit (`switching_acceptance.h`:105-112, the same eight lines reworded, line count unchanged), so every anchor holds unchanged at `907091f84`.

35. **Re-pin `ef0cc6796` → `907091f84` (the v0.2.1 release candidate); no statement changed.**
    - **Method.** Every cited `file:line` range was classified by a script kept outside the
      repository. Scope: the docstrings of `GlobalizationProofs/SqpDriver*.lean`, the P1/P2 note,
      and the 15 sheets pinned at `ef0cc6796` (with `LINUX-WORKLIST.md` and the labels table's
      push-site and caller columns). From `git diff -U0 ef0cc6796 907091f84 -- <file>` each old
      line maps to its new line or into a changed hunk. Each range's text at `ef0cc6796` was then
      compared byte for byte with the text at the mapped lines.
    - **Result.** 849 distinct ranges: 102 unchanged (same lines, same bytes), 700 shifted (same
      bytes at new lines) and 47 changed. Every anchor now names its `907091f84` lines.
    - **Not re-anchored.** The dated records 1-34 above and the 2026-12-16 re-pin note in
      `qp-subproblem.md`. `Label.pushSite` (`SqpDriver.lean`) is a definition, not a docstring:
      its 22 values are re-pinned in a separate change that touches only definitions, with no
      statement change (correction 36). The push-site census itself is unchanged: `push_history(` still occurs
      at exactly 23 lines of S (S:9543 and the 22 sites S:9579 … 12074).
    - **Byte-identity with the delta analysis's pin.**
      `git diff --stat 69dd2182c 907091f84 -- src/sqp include/hven/detail/sqp include/hven/sqp src/qp include/hven/detail/qp`
      is empty.
    - **Abbreviated files.** Between the two pins, S, SI (the declarations of the three key-gated
      radius helpers), FH (comments only), FC (`reset`), QIA, QIAC, QPP (a comment), SOPT
      (comments), AES (a comment) and `qn_lift_bridge.cpp` changed. TRH, RH, EH, SOCH, SER,
      SO2H/SO2C, SST, OC, SVT, EB and `common_options.cpp` are byte-identical.
    - **The 47 changed ranges, by cause.**
      - **The answer guard**, which sits inside the QP oracle:
        - the tier bodies S:6330-7027, the walk solve S:7037-7082, the dispatch S:10418-10907
          and the cap retry S:10676-10781;
        - the verdict pipeline S:11616-11937 and the SOC micro-step S:11680-11866 with its
          solve S:11704-11728;
        - the IPQP fallback S:2483-2558;
        - the inexact rule QIA:1-311 and QIAC:151-173. Its refusal moved from inline code
          (QIAC:163-174 at `ef0cc6796`) to `take_back_qp_answer` (QIAC:170 → 242-293): the
          same `numError` with zeroed multipliers.
      - **`HVEN_TESTING`-only insertions:** `enter_restoration` S:7318-8903 and the phase
        S:7925-8139 (the lines inserted are S:8114-8120), and the seams S:10796-10886.
      - **The two experimental radius keys** `sqp.trust_region_shrink_to_step` and
        `sqp.trust_region_reset` (both default off):
        - the rollback S:9565-9605 (admission S:9566-9567, write S:9584);
        - the reject branch S:11954-12041 (floor test S:11997, shrink S:12035);
        - the commit S:12292-12400 (the `rollback.step_inf` arm S:12293 and
          `start_of_iteration_radius` S:12322);
        - the snapshot S:5452-5464 and the state defaults S:5122-5577;
        - the radius helpers S:12623-12629 and 12655-12659, with the new ones S:12631-12653
          between them;
        - the enclosing ranges of `run_major` S:9097-12080 and of the caller arm.
        Where an edited line was itself an anchor (S:9435, 9452, 11830, 11864 at
        `ef0cc6796`), the new anchor names the edited line (S:9567, 9584, 11997, 12035).
      - **`FunnelStrategy::reset`** clears `full_step_` and the last reject cause since
        `5b7da3e57` (FC:20-35; the funnel range FC:20-137). FH:417-473 differs in comments only.
    - **At the shipped defaults no definition or statement changes meaning.** The answer guard
      is inside the QP oracle, and the oracle relation already admits a `numError` answer with
      any `p`. Off both keys, `rejected_radius` is `shrunk_radius`, `rejection_hits_floor` is
      `shrink_hits_floor`, and `start_of_iteration_radius` is the identity (S:12631-12653).
      The model covers both keys at their defaults only, and does not model them. The
      docstrings of N1, N2, T1, T6, X1, T13, X2, `commitState`, `InitRadius`, `RB` and `Snap`
      say so. FP-1, FP-4, FP-5 and FP-18 state the key-gated forms, and FP-18's census gains
      S:6194 and S:12322.
    - **QP-15 and QP-2 are [R], enforced by code.** `demote_unusable_optimal_answer` (S:10893)
      checks the major's answer after every producer. Every elastic rung is checked (S:2200,
      2202, 2218), `elastic_project` copies the checked rung's `head(n)` (SER:230), and the SOC
      answer is checked at S:11738. Both rows are rewritten: the "open code defect" status and
      the placeholder sentence are struck. The two ASSERTs stay as cross-checks, so the counts
      are unchanged (`qp-subproblem.md`: 15 rows, 14 assertable).
    - **Stale docstrings fixed.**
      - `QpOut`, `ZeroStep` and `QP_14` (`SqpDriver.lean`), and `accept_has_step` and
        `runMajor_cases` (`SqpDriverCases.lean`), no longer call QP-15 an open defect.
      - `Init` no longer says that `reset` leaves the full-step mode set.
      - The P1/P2 note §7 item 8 is closed.
    - **Audit.** No Lean definition or statement text changed in this step: each modified
      `.lean` file is identical to its parent once comments and docstrings are removed.
      `axioms.txt`, `qp-kernel-axioms.txt` and `globalization-axioms.txt` are byte-identical
      after the build.
36. **Two definition changes at the `907091f84` re-pin; no statement text changed.**
    - **`Label.pushSite`** (`SqpDriver.lean` §7) holds the 22 push-site lines of S at
      `907091f84`: 9579, 9635, 10165, 10179, 10370, 10408, 11209, 11224, 11253, 11343, 11408,
      11482, 11490, 11504, 11516, 11523, 11606, 12003, 12020, 12030, 12065, 12074. Each site
      moved with its line byte-identical (correction 35), and the order is unchanged.
      `Label.pushSite_sorted` and `Label.pushSite_injective` (`SqpDriverInvariants`) re-check.
    - **`FunnelSt.reset`** now sets `full := false`, as `FunnelStrategy::reset()` does since
      `5b7da3e57` (FC:33). The last reject cause the code also clears (FC:34) is not a
      `FunnelSt` field. No reachable state changes: `reset` runs only in `seedState` on a
      not-yet-started funnel, where `Init` and the mirror companion `fs.isSome → started`
      already give `funnel.full = false`. Every proof that unfolds `reset` re-checks
      (`mirror_step` and `mirror_reach` in `SqpDriverInvariants`, the `SqpDriverModel` and
      `SqpDriverP2Model` witnesses).
    - The audit files are byte-identical after the change.

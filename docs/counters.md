# Counters contract

hven's counters are exact integers, not estimates. They are the asserted
currency against which tests and benchmarks are checked; wall-clock timings
are informational only and are never used, on their own, to assert
correctness or to gate a test or benchmark.

## Curvature source labels

Two one-line tags live in the headers, on declarations rather than in this page,
and they are labels only -- no field, no enum, no behaviour. They discharge the
cost-model half of the 2026-08-31 roadmap amendment
(`docs/notes/2026-08-26-roadmap-m6-m8-draft.md:342-362`), which carries two
constraints into M7 so the M9 first-order (Hessian-approximation) mode does not
have to reopen M7's work: "every curvature-reading heuristic (ladder counters,
rho demanded, the item-4 read, SSN certification tiers) is labelled with the
curvature source it assumes -- no decision, a label", and "telemetry keyed on the
bridge-lay `+1 eval_hess` identity is tagged exact-Hessian-specific".

- `CURVATURE SOURCE: exact model Hessian (M9 label; ...)` marks a quantity whose
  MEANING assumes H is the model's exact second derivative. Four kinds carry it,
  stated as applied rather than as a principle:
  - A COUNTER that reports a curvature reading or counts curvature-driven events.
    Ladder counters are in even where a rung's TRIGGER is a perturbed-pivot report
    rather than a wrong inertia (`ipqp_pivot_reroute_primal`, `_dual_fallback`):
    what a rung MOVES is `rho_dem`, the curvature modification, and a first-order
    mode re-derives the ladder wholesale. `ipqp_ladder_reclimbs`' "not a statement
    about curvature" is about that trigger, not about what the ladder reads.
  - A MIXED-CAUSE counter is in when one of its causes IS a curvature reading and
    that branch is the one a first-order mode would misread: `ipqp_escape_numerical`
    counts a factorization failure, a non-finite iterate AND an unreadable inertia
    read, and it is the third that changes meaning. A partition over causes none of
    which is a reading -- `ipqp_escapes`, `ipqp_to_*` -- stays out.
  - An OPTION that selects WHETHER or HOW such a reading is taken, a positive
    control included (`SsnOptions::safeguards`: `kBare` runs no inertia gate at
    all). NOT an option that selects an ENGINE: `qp_mode` and
    `elastic_rung_engine` are deliberately unlabelled, because every kernel reads
    curvature on its own exit -- the walk probes zero-multiplier drops and rides
    negative curvature exactly as the tier reads its final inertia -- so an engine
    selector asserts nothing about H, and the readings it routes to are labelled
    where they happen.
  - A RESULT FIELD carrying a curvature verdict the driver branches on, and the
    PREDICATE that decides from one.

  Under a first-order mode these are re-derived or re-labelled, not merely
  rescaled: under a positive-definite family, e.g., no inertia ladder ever arms,
  so the ladder counters and `rho` demanded read zero for a reason that is not the
  problem's. M9a has not chosen the family -- an indefinite SR1 would arm the
  ladder -- so that is an illustration, not a premise.

  RELABELLED AT M7 QN STAGE 3 on the SQP side (the interior-point tags are
  unchanged): `SqpOptions::hessian_mode = kLbfgsDamped` makes the subproblem
  Hessian the damped L-BFGS B (positive definite), and every SQP-side tag now
  reads `CURVATURE SOURCE: the subproblem Hessian -- ... the PD quasi-Newton B, so
  this certifies B, not the NLP`. The quantities are still REPORTED in that mode --
  a second-order verdict there is a statement about the model B, and the
  certificate the driver reports remains first-order.
- `EXACT-HESSIAN-SPECIFIC (M9 label): ...` marks telemetry keyed on the bridge-lay
  `+1 eval_hess` identity -- the relation `SqpCounters` states between
  `steps_accepted` and the optimality phase's `eval_hess` calls, and the three
  seam/adapter/driver comments that state the same shape. That identity counts
  `eval_hess` calls and is zero under a first-order mode, so no cost model may
  budget curvature acquisition from it there.

The tags are NOT repeated on the mirrors of a labelled declaration -- trace event
fields, console and CSV columns, `enum_names`, the X-macro rolls, the options
dump -- nor on the linear-algebra primitive (`SymmetricFactor::inertia`,
`InertiaEvidence`), which reports the signature of whatever matrix was factored
and is true under any Hessian. The source is labelled once, where it is declared.

To find every labelled site:

```
grep -rn "CURVATURE SOURCE:\|EXACT-HESSIAN-SPECIFIC" include/ src/
```

## Rules

- A counter increments by exactly the amount its owning header documents —
  no fuzz, no "approximately".
- Every component that exposes a counter documents that counter's exact
  increment semantics — what increments it, by how much, and under which
  condition — in the header where the counter is declared, next to the
  field itself.
- A test or benchmark that asserts on a counter is asserting on that
  documented semantic, not on a value nobody wrote down.
- An intentional change to a counter's semantics — what it counts, when it
  increments, its starting value — is declared explicitly, in the header
  comment and in the commit that makes the change. It is never a silent
  side effect of an unrelated change.

## The inventory

**Core and diagnostics (0.2.0).** `SqpCounters`, `QpCounters` and `IpmCounters` each hold a stable
CORE (changes only in a minor release, with a migration entry) and a nested `diagnostics` block with
no compatibility promise: `counters.major_iters` is core, `counters.diagnostics.soc_applied` is not.
The trace's `counters` object and `dump_counters` follow the same split: `{core..., "diagnostics":
{direct..., "ssn", "ipqp", "qpd", "witness", "terminal_certificate", "experimental"}}` and
`diagnostics.<name>`, `diagnostics.ssn.<name>`, .... Each diagnostics block ends with the
experimental counter store (`ExperimentalCounters`), of which only the counters a solve wrote are
emitted. The diagnostics block is a nested value member, not a pointer: no access pays an
indirection. `SqpSolveRecord`'s flat duplicates of diagnostics fields keep their names and are
diagnostics-tier.

Five counter GROUPS live in `include/hven/core/solver_counters.h` (with `QpdCounters` nested in
`SqpCounters`), plus one in the linear layer. Each is an aggregate of `Index` fields, with a few
exceptions named below, and **the per-field documentation lives in the header, at the field** — the
rules above require it there, and repeating it here would give a reader two places to believe. This
table says only what exists, where, and how many. Counts were re-derived at this head from the
headers: the `X()` tables' entry counts (`kSsnCountersFieldCount`, `kIpqpCountersFieldCount`,
`kQpdCountersFieldCount`, `kSqpCountersFieldCount`, `kIpmCountersFieldCount`), and `sizeof / 8` of
each struct. `QpCounters` has no table, so its count is its declared fields.

| group | header, line range | fields | produced by |
|---|---|---|---|
| `QpDiagnosticCounters` | `core/solver_counters.h` (declared above `QpCounters`) | 143 table entries (`HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS`: 142 `Index` and the `bool k0_reused`), plus the nested `terminal_certificate`, `witness` and `experimental`; nested as `QpCounters::diagnostics` | the walk (active-set) QP tier, `qp/` |
| `QpCounters` | `core/solver_counters.h` | 4 core table entries (`HVEN_QP_COUNTERS_FIELDS`: `minor_iters`, `factorizations`, `symbolic_analyses`, `dense_factorizations`), plus `diagnostics` | the walk (active-set) QP tier, `qp/` |
| `SsnCounters` | `core/solver_counters.h:812-950` | 18 | the SSN QP tier, `qp/` |
| `IpqpCounters` | `core/solver_counters.h:1069-1520` | 43 | the IPQP QP tier, `qp/` |
| `QpdCounters` | `core/solver_counters.h:1697-1719` | 17 | the QPD totals, nested as `SqpCounters::qpd`: the walk's seventeen QPD fields (M8 QPD's fourteen and qp-degen's three cycle-proof counters) summed over every QP solve of an SQP solve |
| `StationarityWitnessCounters` | `core/solver_counters.h:40-98` | 26 | the walk's stationarity-witness reading (M8 QPC-S), nested as `QpCounters::witness` and `SqpCounters::witness`; all 0 until the reading exists and its option is on |
| `TerminalCertificateCounters` | `core/solver_counters.h` (declared above `QpCounters`; its table after the witness table) | 20 | the terminal certificate readings (qp-terminal-cert, qp-cert-contract), nested as `QpCounters::terminal_certificate` (one QP solve) and `SqpCounters::terminal_certificate` (summed over every reading of an SQP solve's subproblems, the walk's and `refine_on_face`'s) |
| `SqpDiagnosticCounters` | `core/solver_counters.h` (declared above `SqpCounters`) | 133 table entries (`HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS`; 137 eight-byte words: `rejection_run_histogram` is one entry, an array of five), plus the nested `ssn`, `ipqp`, `qpd`, `witness`, `terminal_certificate` and `experimental`; nested as `SqpCounters::diagnostics` | the SQP driver, `sqp/` |
| `SqpCounters` | `core/solver_counters.h` | 21 core table entries (`HVEN_SQP_COUNTERS_FIELDS`), plus `diagnostics` | the SQP driver, `sqp/` |
| `IpmCounters` | `core/solver_counters.h:3034-3066` | 14 table entries (18 words: `recovery_depth_histogram` is one entry, an array of five), plus `diagnostics` (`IpmDiagnosticCounters`, which holds only `experimental` at 0.2.0; its table `HVEN_IPM_DIAGNOSTIC_COUNTERS_FIELDS` is empty) | the interior-point driver |
| `SymmetricFactor::Counters` | `linear/symmetric_factor.h:728-796` | 13 | every sparse symmetric factor, `linear/` |

`sizeof(SqpCounters)` is 2256 bytes: 158 words of direct fields, plus `SsnCounters` (18 words),
`IpqpCounters` (43), `QpdCounters` (17), `StationarityWitnessCounters` (26) and
`TerminalCertificateCounters` (20), which it carries whole (pinned in `tests/solver/test_threads.cpp`;
measured on the qp-degen head with `sizeof`, 2026-12-11). Counting each field once, with the nested groups inside
`SqpCounters` and not again beside it, the SQP side is 168 + 154 + 18 + 43 + 17 + 26 + 20 = 446 fields (the qp-degen head; 351 before the
nested witness and terminal-certificate groups and the later appends) across
`QpCounters` (per-subproblem) and `SqpCounters` (per-solve). The previous figures in this page (100,
50 direct, "131 across the four groups") were stale: `SqpCounters` has grown from 50 to 139 table
entries since the M7 W2 M3a re-derivation recorded below, most recently by the eight
`restoration_second_order_*` fields (ainf-fix, 135 -> 143 words), with the nested `QpdCounters`
declared after them (M8 QPD). (The history of the earlier moves: 130 and 60 until M7 W2 A3, which
appended `ipqp_ladder_zero_trial_skips`, the fire counter of
`IpqpOptions::ladder_skip_after`, last in `IpqpCounters`; 127 and 57 until M7 W2 A2, which
appended the three fire counters of `IpqpOptions::barrier_initial_rule` and
`IpqpOptions::barrier_residual_floor` -- `ipqp_mu0_derived`, `ipqp_mu0_fallbacks` and
`ipqp_mu_floor_binds` -- last in `IpqpCounters`; 115 and 38 until M7 W2 M4, which
appended `start_point_clamps`; 116 and 39 until M7 W2 M1, which appended the
five-field subproblem-exit group -- `qp_maxiter_exits`, `qp_numerical_exits`,
`qp_failures_routed`, `qp_failures_in_a_row_peak` and `qp_cap_retries`; 121 and
44 until M7 W2 M2, which appended the five-field restoration excursion record --
`restoration_entries`, `restoration_h_in`, `restoration_h_out`,
`restoration_f_in` and `restoration_f_out`, the first `double`s the SQP driver's
own direct block has ever carried; 126 and 49 until M7 W2 M3a appended
`restoration_sub_status` to that same record -- the feasibility sub-solve's own
terminal status at the last measured entry, the block's second enum after
`start_level_used` and the only field in it narrower than 8 bytes. The per-step history of the
table's growth from 50 to 139 is in the comment above `expect_counters_identical` in
`tests/solver/test_threads.cpp`.)

QPD (the walk's degeneracy mechanisms, `detail/qp/walk/degeneracy_band.h`) appends to the end of
`QpCounters`, one group per mechanism, each 0 wherever its `QpOptions::degeneracy_*` field is off:

- R1d (`degeneracy_repair_key`): `repair_order_snaps`.
- R1b (`degeneracy_drop_band`): `drop_band_repicks`.
- R1a (`degeneracy_ratio_band`): `ratio_band_ties`, `ratio_band_repicks`, `band_closing_repicks`,
  `band_pin_shift_admits`, `band_flag_extra_passes`, `band_closing_passes`, `band_budget_exhausted`.
- R1c (`degeneracy_exchange_band`): `exchange_band_repicks`, `exchange_leaver_residual_drops`; its
  closing exchanges also count in `band_closing_repicks` and share R1a's budget and flag.
- QPD-P (`degeneracy_perturbation`): `perturb_activations`, `perturb_resets`, `perturb_resumes`.

walk-degen (the walk on degenerate faces; `docs/notes/2026-12-walk-degenerate-faces.md`) appends
six more `QpCounters` fields after the QPD group, all `Index` (eight when it landed; the one-step
fallback's two were removed with the fallback, below). Five are 0 wherever the EXPERIMENTAL
`QpOptions::converged_refinement` is off (the default); one is not option-gated:

- THE DEAD-END ROW CERTIFICATE: `dead_end_farkas_certificates` (an add-site dead end on an iterate
  with a structural row violation, ended `kInfeasible` by the terminal classification's row-half
  certificate), `dead_end_uncertified_violations` (the same dead end, certificate not verified).
  Under `converged_refinement` only.
- REMOVED: THE ONE-STEP FALLBACK's `one_step_fallbacks` and `one_step_fallback_verdicts`. The
  fallback (a failed exact-step solve redone once on the one-step walk) was deleted
  (`docs/notes/2026-12-qp-fallback-removal.md`): every public solve is now one walk, so its
  counters, ledger record and QP dump are that walk's.
- THE VERIFIED PROBE: `probe_unverified_restores`. THE ASCENT SADDLE RIDE / REFUSAL:
  `ascent_saddle_rides`, `ascent_refusals`.
- THE ROUNDING CHECK: `farkas_rounding_refusals` -- add-site Farkas certificates `verify_farkas`
  accepted as exact whose second reading as a row-half certificate (with its rounding floor)
  failed; the walk ends `kNumericalError`, never `kInfeasible`. UNCONDITIONAL (it closes a false
  `kInfeasible` the walk could return before walk-degen; the note, section 17, has the measurement).

row-accuracy (`docs/notes/2026-12-row-accuracy.md`) appends one more, `row_accuracy_polish_opens`
(`Index`): would-be `kOptimal` exits at which the mandatory rows' l1 residual exceeded
`QpSolveOverrides::row_accuracy_cap` and opened the terminal polish (adopted or not). 0 unless
`converged_refinement` is on and the caller passed a finite cap (the SQP does, on its main-iteration
solves, under that option). Not folded into `SqpCounters`; the polish it opens is counted in
`terminal_polish_solves` / `terminal_polish_adopted` as before.

qp-terminal-cert (`docs/notes/2026-12-qp-terminal-certificate.md`; `detail/qp/walk/terminal_certificate.h`)
appends eleven more (`Index`), THE TERMINAL CERTIFICATE READING. At every would-be `kOptimal` exit of
the walk and of `refine_on_face`, the complete certificate is read on the point about to be exported
(every row and bound with no regularization allowance at 10 `feasibility_tol`; the caller's
row-accuracy cap over all rows when one is passed; dual signs and stationarity on every column over
the data scale `max(1, ||g||, ||Hx||)` at 10 `optimality_tol`, after the bound multipliers are
re-priced at the exported x; the complementarity gap over `max(1, |f|)` at 100 `feasibility_tol`; a
trusted inertia verdict for a nonconvex H). ENFORCED since stage B: no `kOptimal` is returned on a
failed certificate (see the stage-B fields below). `reads` counts readings (one per exit
reached, an exit that returns to the walk included; the reason fields read the verdict after the
repairs); `row_structural`, `_row_gray`, `_bound`, `_cap`,
`_sign`, `_stationarity`, `_complementarity` and `_second_order` count readings that FAILED, by the
first condition that failed (in that order: a row past the walk's structural margin, a failing bound,
a gray row, then the rest); `weakly_active` readings with a working member whose
multiplier is at most 10 `optimality_tol` of the data scale; `reprices` readings whose
re-price moved a pinned bound multiplier past rounding. The residuals themselves are on
`QpSolution::certificate` (`detail::TerminalCertificate`). Folded into `SqpCounters::terminal_certificate`
(below).

qp-terminal-cert stage B appends eight more (`Index`), THE CERTIFICATE ENFORCED. A failed certificate
at the walk's exit takes bounded repairs (`QpEngine::enforce_terminal_certificate`): an unregularized
face re-solve (at most 2 per solve), a return to the walk (a gray row: under the row contract's own
16-return budget; a sign or complementarity failure: the member it names is released, at most 2 per
solve), one fresh inertia read for an unverified second order (one per solve); else `kNumericalError`
with the reason on `QpSolution::certificate` (since qp-cert-contract: `kInexact` for a gray row, a
sign, stationarity, complementarity or an unverified second order, `kNumericalError` for a structural
row, a bound or the cap; below). `resolves` counts the face re-solves (one
factorization each, charged here and NOT to `factorizations`, as `terminal_polish_solves` is) and
`resolve_adoptions` those whose candidate the certificate accepted;
`gray_returns` and `releases` the returns; `inertia_rereads`
the second-order re-reads (one factorization each, not in `factorizations`) and
`inertia_reread_flips` those that read a trusted `kOk`; `refusals` the
exits refused (a refusal on a structural row, a bound or a sign also counts
`certificate_row_refusals`, `certificate_bound_refusals` or `certificate_sign_refusals`, which the SQP
routes on as before; every other reason, a gray row included, takes the plain `kNumericalError`
path); `bound_exports` the columns the working set left free, exactly on a bound with a
non-negligible multiplier of the admissible sign, that a certified exit reports at that bound
(`bound_state`, with that multiplier in `z`). `refine_on_face` counts `refusals` and
`bound_exports` the same way (it takes no repair).

qp-cert-contract appends `inexact` (`Index`): exits returned `QpStatus::kInexact` -- the
walk's (or `refine_on_face`'s) own answer, kept with its re-priced multipliers and exported as a
certified answer would be (bound exports included), whose certificate still fails after the repairs on
a gray row, a sign, stationarity, complementarity or an unverified second order. From then on
`refusals` counts only the `kNumericalError` exits (a structural row, a bound, the cap),
the two are disjoint, and a `kInexact` exit on a sign no longer counts `certificate_sign_refusals`.

**THE DRIVER'S DECISIONS ON `kInexact` ANSWERS** (qp-cert-contract; eleven direct `SqpCounters` fields,
`detail/sqp/qp_inexact_acceptance.h`). Every consumer of a subproblem answer -- the main QP, its retry
and the IPQP fallback's cold walk (site `main`), the SOC re-solve (`soc`), each elastic rung
(`elastic`), each tier-3 `refine_on_face` answer (`face`); the restoration phase runs the same code and
is folded -- decides a `kInexact` answer with one rule: accepted iff every first-order reading is within
max(its certificate tolerance, 0.1 x the SQP's own tolerance: `feasibility_tol` for rows and bounds,
`optimality_tol` for stationarity, signs and complementarity), the failing reason is not a wrong sign,
and, when the answer's second order is unverified, its curvature x'Hx >= 0. An accepted answer is an
ordinary step. `qp_inexact_accepted_row_gray`, `_stationarity`, `_complementarity`, `_second_order`
count acceptances by reason and `qp_inexact_accepted_main`, `_soc`, `_elastic`, `_face` by site (the two
partitions sum to the same total); `qp_inexact_refused_sign`, `_reading`, `_curvature` count refusals by
verdict. A refused main, SOC or rung answer becomes a failed subproblem (`kNumericalError`, multipliers
cleared: the failure step, the retry ladder, elastic, restoration); a refused face answer leaves the
tier's own answer standing.

qp-cert-contract folds all of them (nineteen, then twenty with `inexact`) into `SqpCounters::terminal_certificate` (`TerminalCertificateCounters`, the
same names; `detail::accumulate_terminal_certificate_counters`): the walk's readings at the five sites that
fold `certificate_gate_refusals` (primary, retry, SOC, elastic rungs, restoration sub-solves), and
`refine_on_face`'s at its four SQP call sites (the SSN tier-3 refinement and its hoisted R5 form, the
IPQP tier-3 refinement, the SSN warm grade), adopted or refused. Before the fold those readings
reached no SQP-visible counter: an adopted refinement's `QpCounters` were overwritten by the tier's
own, a refused one's were dropped; they now travel in the kept answer's `QpCounters`
(`detail::fold_terminal_certificate_counters`) or, on a refused-and-handed-off face, straight into the total.

qp-degen D1 (`docs/notes/2026-12-qp-phase2-degeneracy.md` section 8; `walk_engine.h`, THE
CYCLE-PROOF MEMORY) appends three, all `Index`, all 0 unless `independent_working_set` (the
default) is on: `cycle_events` -- re-entries of a working set, after the iterate moved since that
working set was last left, at a level (row level, then objective less its rounding floor) that does
not progress over the lowest level it was left at. `cycle_stops` -- walks ended `kIterationLimit`
before the minor cap by `detail::kCycleEventBudget` = 2 such events with no progress of the best
level between them, at the best iterate (0 or 1). `point_memory_holds` -- moving steps whose level
did not progress, which kept the point memory's release/re-entry count (the zero-motion cap's) and
cleared its per-point marks. All three are folded into `SqpCounters::qpd` (the trace's
`counters.qpd` object) under the same names, summed over every QP solve the SQP performs like the
QPD group (qp-degen D2); a walk a cycle stop ended reaches the SQP as any `kIterationLimit`
(`qp_maxiter_exits`).

`optimal_row_gray_exits` keeps its meaning (a gray-zone exit, counted); under the EXPERIMENTAL
`QpOptions::strict_row_certificate` that exit is not certified: the terminal certificate is still
read and the walk returns `kInexact` with reason `row_gray` (the reading's own first reason if it
failed on its own), for the SQP's inexact acceptance rule. None of the six is folded into `SqpCounters`; a consumer reads them through the ledger's
per-subproblem `QpCounters`.

Amendment to design v3.1 section 2.1 (R1a's closing flag, declared at review): the flag's tracked
members are pruned when they leave the working set, at the top of every pass and again before the
pass-end event test; a flag with no member left clears, and a full step clears the members tracked
at the pass's entry (never one a closing commit of that same pass added, and never on a ride's
uncapped step). The design text read "all tracked members out of W" and "all in W", neither of which
a set partly out of W ever satisfies, and an equality row never leaves W.

**THE QPD GROUP FOLDS WHOLE, INTO ITS OWN NESTED STRUCT** (M8 QPD, settler ruling C620 A-2).
`QpdCounters` (14 fields; `HVEN_QPD_COUNTERS_FIELDS`) is nested as `SqpCounters::qpd`, declared
last so every earlier offset is unmoved. Each field has the name of the `QpCounters` field it sums,
so a field added to one struct without the other fails to compile at the fold. It is summed by
`detail::accumulate_qpd_counters` over EVERY QP solve the SQP solver performs: the primary solve,
the retry re-solve, the second-order-correction re-solve, each elastic-ladder rung, and each
restoration sub-solve (which folds its own `qpd`). The per-subproblem ledger (`SolveRecord::counters`
in `core/ledger.h`, a whole `QpCounters`, flat as before) sees only the primary engine's solves, so
its sum is a lower bound on `SqpCounters::qpd`; the difference is the SOC, elastic and restoration
QPs. The face-refinement solves (`refine_on_face`) run no walk and contribute 0. The other walk
groups (`zero_motion_*`, `dep_*`, `ride_*`) are not folded and still reach a consumer through the
ledger alone. `QpCounters` is unchanged.

**The aggregate is no longer "`Index` fields (and one `bool`)" alone**, and has
not been since M7 W2 M2: `SqpCounters` carries four `double`s and, since M7 W2
M3a, two enums (`start_level_used`, a `StartLevel`, and `restoration_sub_status`,
a `RestorationSubStatus`). A CATEGORICAL reading is a legitimate counter here
when it is per-solve and overwritten rather than accumulated --
`ipqp_rho_demanded_last` and `ipqp_final_inertia_read` are the precedent -- and
each one's serializer overload lives beside the others in
`src/trace/json_lines_trace_sink.cpp`.

**`restoration_sub_status` carries an EXPLICIT not-run value**, and is the first
counter here that can say "absent" in its own vocabulary. `SolveStatus` has no
"never entered" value, so the field takes a dedicated enum that does:
`RestorationSubStatus` (`core/solver_status.h`) is `kNotRun = 0` -- the default,
spelled `not_run` on the trace -- followed by one enumerator per `SolveStatus`
value, under the same names and the same spellings, with the total map
`to_restoration_sub_status` between them. The four `double` absolutes beside it
keep `restoration_entries == 0` as their absence reading, because `0.0` is a
legal violation and a legal objective and they have no spare value to spend;
this field had one and spends it.

*(M7 W2 M3a fix1 re-derivation.* The field shipped as a bare `SolveStatus`
defaulting to the enum's zero, `kOptimal`, with absence left to the count. That
made a never-restored solve report `optimal` for a sub-solve it never ran -- a
legal success value doing duty as an absence, which the review called a consumer
hazard. The settler withdrew it. The replacement has the SAME underlying type
and therefore the same width, so no pin below moves: 50 fields then, `sizeof` 856 then,
and the only trace byte that changes is this key's own value on a solve that
never restored, which now reads `"not_run"` instead of `"optimal"`.)

FOUR OF THESE ARE PINNED AGAINST A MACRO TABLE, not merely declared:
`SsnCounters`, `IpqpCounters`, `QpdCounters` and `SqpCounters` each carry an `X()` list used to
serialize them, and an aggregate-arity `static_assert` beside it fails to
compile if a field is added without an entry in its declaration position
(`detail/core/aggregate_arity.h`; the arity pins are in `src/trace/json_lines_trace_sink.cpp`, and the offset-order asserts
are at `solver_counters.h:959`, `:1494`, `:1556` and `:2876`). A field added to
one of those four therefore cannot silently miss the trace.

## Per-component status

- **`core/`** — declares all four groups above, in `solver_counters.h`. It
  produces none of them itself: the type aliases and `pattern_hash` seeded here
  carry no counter, and `Ledger` (`core/ledger.h:33`, `:64`) STORES a
  `QpCounters` and a `SqpCounters` per record rather than incrementing either.
- **`linear/`** — produces `SymmetricFactor::Counters`, per engine instance.
  Four of the five count BACKEND CALLS that reached the backend and returned: a
  call rejected by validation (wrong pattern hash, size mismatch, wrong
  lifecycle order) throws and increments nothing, and neither does one that
  fails inside the backend and throws. The fifth, `pattern_verify_count`, counts
  the guard runs rather than a backend call, including the runs that then
  REJECTED. Each field's exact increment semantics are at the field.
  `DenseSymmetricFactor` exposes no counters; one gets added when a consumer
  reads it.
- **`model/`** — produces none.
- **`kkt/`** — produces none of its own. The interior-point engine's KKT factor
  re-exports the linear layer's group unchanged: `KktFactorization::Counters` is
  an ALIAS for `SymmetricFactor::Counters`
  (`detail/kkt/kkt_factorization.h:32`), not a fifth group.
- **`ipm/`** — produces none of its own.
- **`qp/`** — produces `QpCounters`, `SsnCounters` and `IpqpCounters`, one tier
  each. A tier's counters reach a caller through the SQP driver's aggregate:
  `SqpCounters::ssn` and `SqpCounters::ipqp` carry the latter two whole, and
  `QpCounters` reaches a `Ledger` record per QP subproblem solve.
- **`globalization/`** (`detail/ipm/`, `detail/sqp/`) — produces none.
- **`warmstart/`** — produces none.
- **`sqp/`** — produces `SqpCounters`, the aggregate for a whole SQP solve,
  reachable as `SqpResult::counters` (`sqp/sqp_solver_types.h:1056`) and on
  every `Ledger` driver record.

  **`SqpCounters::start_point_clamps` IS STATED AGAINST THE `x0` ARGUMENT, AND
  ON A WARM SOLVE THAT IS NOT WHERE THE LOOP BEGINS** (M7 W2 M4 fix1). The
  counter says how many components of the `x0` handed to `solve()` lay strictly
  outside the declared box, and `SqpOptions::project_start_point` projects that
  same vector. But `prepare_solve` starts a solve at `warm.x` whenever a warm
  object is ingested, and for the MULTIPLIERS-ONLY payload form `warm.x` is a
  copy of `x0` taken one frame ABOVE the projection -- so on that route a
  non-zero count at `project_start_point == true` reports an argument that was
  clamped while the loop began at the unclamped point. **Every COLD solve is
  free of this**, which is every solve the M4 measurement covers. The reading is
  therefore exact on a cold solve and is a statement about the ARGUMENT, not
  about the start point, on a warm one. Widening the projection to the resolved
  start point is registered, not done: it would have to run above the payload
  ingest, and the scaling rule already evaluates the model at `x0` below.

  **THE SUBPROBLEM-EXIT GROUP SPLITS INTO A WORK HALF AND A ROUTING HALF, AND
  THE RESTORATION SUB-SOLVE FOLDS ONLY THE FIRST** (M7 W2 M1).
  `qp_maxiter_exits`, `qp_numerical_exits` and `qp_cap_retries` count QP SOLVES
  and fold from the restoration sub-solve on `qp_minor_iters`' own argument.
  `qp_failures_routed` and `qp_failures_in_a_row_peak` describe what happened to
  the CALLER's iterate -- how many times the radius shrank under it without it
  moving -- and do NOT fold, on `rejected_steps`' own argument, which is the
  counter they are a subset of. A consumer summing "exits" against "routed"
  across a solve that restored will therefore find more exits than routings, and
  the difference is the sub-solve's own. A solve that ends `numerical_error` with
  `qp_maxiter_exits + qp_numerical_exits == 0` ended on the THIRD source,
  `nonfinite_subproblems` (M7 W2 R2): a subproblem whose data was not finite,
  refused before any kernel ran.

  **THE RETRY LADDER GROUP FOLDS WHOLE** (M8 RF-1). `qp_retry_rung_shrink`,
  `qp_retry_rung_cold`, `qp_retry_rung_algebra` and `qp_retry_rung_regularization`
  count the rungs a routed failure took (each at most once per iterate; the set
  resets where `qp_failures_in_a_row` resets); `qp_retry_replays` counts routed
  failures whose outcome equalled the attempt before them and were not charged;
  `qp_failure_box_projections` counts stagnation-stop iterates projected onto
  their box before the retryable test; `trust_region_floor_exits` counts the
  floor exit (`trust_region_floor`); `soc_qp_iteration_limits` counts SOC re-solves that
  ended at their minor cap (an observation, RF-1 design 4.5). All are events of a driver's own majors and
  fold from the restoration sub-solve on `qp_cap_retries`' argument. The sum of
  the four rung counters equals the routed failures that changed the QP; a
  routed failure that took no rung (the radius floor, a judged failure step) is
  in `qp_failures_routed` only. Since qp-degen D3 a rung is also taken (and counted
  here) by an exhausted elastic ladder whose next exit would end the solve -- inside
  the restoration phase (RF-1 design 4.3), and in the main driver where G2 or the
  restoration entry rule would refuse restoration.

  **THE QPC PAIR FOLDS LIKE THE E4 GROUP** (M8 QPC). `converged_refinement_arms`
  (walks that re-admitted a released row and converged every EQP solve's mu-free
  refinement from then on; 0 or 1 per walk) and `certificate_gate_refusals`
  (RESERVED: it counted would-be kOptimal walk exits the certificate's data half
  refused; that half is reverted and nothing writes it) are QpCounters fields summed over every walk subproblem -- main,
  SOC, elastic rungs, retries and the restoration sub-solve -- at the same five
  sites as `eqp_row_drift_refusals`. A refine_on_face call (SSN tier 3) runs no
  walk and contributes 0 to both. QpCounters::`dual_regularization_decreases` is
  identically 0 since QPC (the rung it counted was replaced). Since 191b6d310 (QPC shipped
  C1 alone, its data half reverted) nothing writes a walk's `certificate_gate_refusals` (not even the test seam's
  forced refusal), so it is reserved and reads 0 (observed; the field and its folds are unchanged).

  **THE STATIONARITY-WITNESS GROUP FOLDS WHOLE** (M8 QPC-S).
  `StationarityWitnessCounters` (26 `witness_*` fields; HVEN_WITNESS_COUNTERS_FIELDS) is
  nested as `QpCounters::witness` and `SqpCounters::witness` and summed, every field,
  by `detail::accumulate_witness_counters` at the same five sites as
  `certificate_gate_refusals`. It records a NON-ENFORCING reading taken at the walk's
  kOptimal exits when `QpOptions::stationarity_witness_reading` is true (default false):
  the reading writes only these counters, so status, point, multipliers and every other
  counter are bit-identical with the option on or off. The tier partition
  (`witness_column_local_passes`, `_exact_passes`, `_floor_passes`,
  `_component_only_k4/_k8/_k16/_kinf`, `_rowless_refusals`, `_refusals`, `_size_skips`,
  `_numerical_skips`) holds exactly one tier per read verdict and sums to the number of
  kOptimal exits read; a skip is never a pass. `witness_sign_refusals`,
  `_bound_sign_flips` and `_data_half_refusals` are the witness's own readings (exact
  and floor tiers only); `witness_scale_floor_binds` and the three
  `witness_scale_relative_*` fields read the unit scale floor on every certified exit;
  `witness_factorizations` and `witness_factorization_work` (sum of ceil(N^3/3)) are the
  search's cost; `witness_reads` (counted at the call site, independent of the tiers),
  `witness_rounding_excused_passes`, `witness_magnitude_dependent_passes`,
  `witness_clean_passes` and `witness_contract_errors` are the settler C601 audit fields;
  `witness_exit_data_half_refusals` (appended last) counts readings whose EXPORTED point fails
  the certificate's data half, which m8 does not enforce.
  `QpCounters::witness` is the FIRST nested group in `QpCounters` (`SqpCounters` already
  nests `ssn` and `ipqp`); both structs have a defaulted `operator==`, so a neutrality
  check compares whole structs with `.witness` zeroed.

  THE READING (`detail::stationarity_witness_reading`, `detail/qp/walk/stationarity_witness.h`).
  It runs at EVERY kOptimal exit of the walk (m8 enforces no data half; the walk's single
  kOptimal site, before the status and before the testing exit seam can force a refusal) when
  the option is on; with the option off nothing is read, allocated or counted. `witness_reads`
  is incremented at that call site, so the identity is
  `column_local + exact + floor + component_only_{k4,k8,k16,kinf} + rowless_refusals + refusals
  + size_skips + numerical_skips + contract_errors == witness_reads` (one tier per read; a
  contract error -- `std::invalid_argument` / `std::logic_error` inside the reading, a shape bug
  or a non-positive/non-finite tolerance, and any exception that is not a backend failure
  (`std::bad_alloc`, ...) -- is counted ONLY in `witness_contract_errors`, which must be zero in every leg). Every
  certified exit is read: a seam-forced refusal is read and then exits kNumericalError.
  THE EXIT DATA-HALF READING (AMENDMENT-QPCS-M8 section 3): every reading that does not end in a
  contract error, whatever its tier, also reads the certificate's data half on the EXPORTED
  point and multipliers and counts a refusal in `witness_exit_data_half_refusals` (non-enforcing;
  a non-finite exported vector refuses). It is distinct from `witness_data_half_refusals` (the
  WITNESS's multipliers, exact and floor tiers only), it is not a tier and not a term of
  `witness_clean_passes`, and `witness_exit_data_half_refusals <= witness_reads -
  witness_contract_errors`. It is asserted across builds (a verdict). It gives no per-tier split.
  Pass tiers: column-local (rho at the exported
  multipliers <= 1; no search), exact (a candidate meets every free column of the component at
  `tau t*` beyond the evaluation rounding `c u m*` of the witness's OWN multipliers; the tier is
  NOT floor-free), floor (the same plus the column-local allowance `100 u mA*`).
  **EXACT vs FLOOR is a rounding-level sub-classification of PASS** (settler ruling on the
  row-snap L4 result): the two differ only in whether the winning residual sits within `c u m*`
  or within `c u m* + 100 u mA*`, and on a self-relative column (g = Hx = 0, t = |r|) balanced by
  large multipliers a few-ulp change in a least-squares update (FMA contraction, LAPACK, summation
  order) can move a read across. So `witness_exact_passes` and `witness_floor_passes`
  individually MAY DIFFER between builds and platforms; the asserted quantity is their sum
  `witness_exact_passes + witness_floor_passes` (with `witness_column_local_passes` and every
  non-pass tier). A pin, battery or replay asserts the sum, never the split. Measured on
  Linux/MKL (production flags, and a strict `-fno-fast-math -ffp-contract=off` test build of the
  reading): the split differed on one corpus case; Apple/Accelerate is UNOBSERVED. For the same
  reason, by definition, `witness_rounding_excused_passes` and
  `witness_magnitude_dependent_passes` (each compares a residual that lies inside the rounding
  allowance against `tau t*`, the second with a tier-dependent allowance) may differ between builds
  and are not asserted across them; `witness_clean_passes` (a function of the sign, flip and
  data-half readings on the pass class) is. `component_only`
  is diagnostic and never a pass: some candidate would pass under a component-wide floor; it is
  bucketed by the smallest rounding multiple `kappa_req` any candidate needs (A8 literal: the
  minimum over ALL evaluated candidates, so the bucket is a property of the read, not of the
  winning candidate; a refusal's bucket is recorded as -1, a component-only read's is 0-3). `rowless_refusals`
  counts refusals where a failing column of the best candidate touches no working row (no
  multiplier can help; the forward-error class). The three witness readings and the three
  allowance readings are taken on exact and floor passes only; `witness_clean_passes` is a pass
  of those tiers with sign, bound-flip and data-half readings all clean;
  `witness_rounding_excused_passes` has a component column with `|r*| > tau t*`;
  `witness_magnitude_dependent_passes` fails with `min(m*, m^)` in the allowance. The sign
  counter reads the first exact candidate: a continued search could find a different `lambda*`.
  Candidates (settler C621 amendment): lambda^, snap(lambda^), null, then the stage-1 and stage-2
  least-squares iterates each READ THROUGH the row snap -- the REMOVABLE rows of the component
  read as exactly 0.0: a row is removable when, at every column it touches whose remaining scale
  T_k (data, Hx, and the rows that stay) is positive, its term is at most 100 u T_k; a column with
  T_k = 0 (every term on it removable) imposes no test, so rows that only balance each other on
  such columns are removable whatever their size (the rule is in the header). The set is the
  fixed point of that test, independent of row order but not the largest such set. So a tier
  never rests on whether a cancellation rounded to 0.0. `witness_bound_sign_flips` reads each
  side's z without the share the removable rows put there. Neither changes what a pass claims:
  every candidate is checked from scratch.
  `witness_scale_*` read the plain relative-only scale `S_rel` (no 1 in it) on every read verdict
  that reached it. `witness_factorizations` counts dense factorizations (at most 2 per read).

  **THE SECOND-ORDER CERTIFICATE GROUP IS NOT FOLDED** (ainf-fix design v3). The eight
  `restoration_second_order_*` counters are counted by the parent at the would-be
  certification event of a restoration entry (a kOptimal sub-solve that claims, past the
  first-order certificate gate) and only there; the restoration sub-solve never runs the
  check. `checks` = `passed` + `limited` + `escapes` + `refuted_stops` + `limit_stops`.
  `passed` occurs under exact second derivatives, and in either mode when the critical cone
  has dimension 0 (a first-order fact; differenced mode never passes otherwise).
  `limited` includes a check that met a stop (a stop token or a callback's stop, alike),
  deadline or exhausted factorization budget already in force at its entry and therefore did
  no work; `limit_stops` counts limits that
  arrived inside a check and ended the solve. Under exact second derivatives the check's
  decision curvatures are model Hessian evaluations (in `eval_hess_calls`) and
  `jacobian_evals` is 0.
  `factorizations` is a BREAKDOWN: every LAPACK decomposition and hven::linear
  factorization the check performs is also in `factorizations` and counts against
  `max_factorizations`. `jacobian_evals` are its Jacobian-only evaluations (directional
  differences), counted when attempted. Its other model evaluations are charged to
  `evals_full` (the evaluation at an escape point), `evals_values` (probes and the escape
  search) and `eval_hess_calls`. On an `Nlp` problem every one of these calls is also in the
  public `SolveResult::work` counters (callback boundary). A solve that never reaches the
  event reads 0 in all eight and is otherwise unchanged.

  **THE FAILED-SUBPROBLEM STEP GROUP FOLDS WHOLE** (M7 W2 R2).
  `qp_failure_steps_judged`, `qp_failure_steps_accepted` and
  `nonfinite_subproblems` count work and events of the sub-solve's own majors, on
  `soc_steps`' argument, so all three fold. An accepted failure step is ALSO a
  `steps_accepted` (it commits through the ordinary accept arm) and is never a
  `qp_failures_routed`; a judged, rejected one IS routed but does not move
  `qp_failures_in_a_row_peak`'s run, because it is not charged to the budget.
  `nonfinite_subproblems` is at most one per driver, so a solve that restored
  can fold up to two.
  `nonfinite_box_projections` (M7 W2 W1) folds with them: a projection is an
  event of the sub-solve's own major. It counts projections TAKEN -- an iterate
  outside its box only by rounding, at which the subproblem was non-finite -- so
  a projection after which the data is still non-finite is counted here AND in
  `nonfinite_subproblems`.
  `nonfinite_step_rollbacks` (M7 W2 R2-1, appended last after `qn_dimension`)
  folds with them too. It counts ACCEPTED steps rejected after the fact: the
  strategy judges a trial on f and c alone, so the first major after a commit can
  find the new point's gradient (the iterate measurement) or its H, A or g (the
  subproblem guard) non-finite -- YORKNET's free pipe flows landing on q = 0
  exactly, where the |q|^1.852 element's second derivative is infinite. The
  previous iterate, its evaluation and its prices are restored, the funnel width
  an h-type acceptance of the step tightened is put back
  (`FunnelStrategy::retract_last_judgement`), the radius the step was taken
  under is shrunk, and that major's row describes the abandoned
  point with no subproblem solved. A rolled-back step stays counted in
  `steps_accepted` (and in `qp_failure_steps_accepted` when it was one); it is
  not a `rejected_steps`. Bounded by the radius floor: no rollback is taken where
  the shrink would cross `trust_region_min`, nor in the full-step mode, nor where the point
  was not reached by a commit -- those still end through `nonfinite_subproblems`
  (or the non-finite-iterate exit), which therefore counts only exits.

  **`scaled_convergence_refusals` IS THE CALLER-UNIT FEASIBILITY GUARD** (M7 W2
  SCL, appended last after `restoration_feas_out`). On a solve that ran scaled --
  the row/objective layer (`SqpOptions::row_scaling`, or `column_scaling ==
  kAuto` firing) or the column layer (`SqpOptions::column_scaling`) -- the
  convergence test's two conjuncts are read in the engine's units, so a row the
  row layer shrank by `s_j < 1` passes at `|c_j| <= feas_tol / s_j` and a box
  violation is read in units of the column factor. The guard requires the same
  `feas_tol` of the CALLER-unit measure (each row residual over its row factor,
  each box violation times its column factor) and counts each measured iterate at
  which the scaled test passed and the caller-unit one did not; such an iterate
  is not converged and the solve continues. 0 on every unscaled solve (the guard
  is not entered); under the shipped default (kAuto) only a solve whose gate
  fires can move it. Not folded: the
  restoration sub-solve runs unscaled. Where the caller-unit rounding floor
  exceeds `feas_tol`, every iterate is refused and the solve ends `max_iter`: a
  refusal streak to the cap is the expected spelling of that case. **Since M7 W2
  SCW it also counts the caller-unit STATIONARITY guard's refusals** on a
  column-scaled solve: the scaled stationarity reads each component through
  `obj * d_j`, so a factor read where its column nearly vanishes can certify a
  point whose caller-unit grad L is O(1); a kOptimal there also needs each
  caller-unit component r_j within `optimality_tol` or within `optimality_tol`
  relative to its own terms, |r_j| / (|grad f_j| + sum_i |J_ij lambda_i|)
  (componentwise since 2026-12; before, the absolute bound <= 1, IPOPT's unscaled
  `dual_inf_tol`). A point it refuses is first offered a least-squares re-estimate
  of its prices at the same x: **`stationarity_polishes`** counts those
  entered (each that reaches its factorization is charged ONE in `factorizations`,
  the accounting `max_factorizations` reads, and a polish is not entered at or over
  that ceiling; one that returns before factorizing charges none),
  **`stationarity_polish_adoptions`**
  those adopted (both tests pass at the new prices; the solve then ends kOptimal
  there and the refusal is NOT counted). A window of 10 refused
  majors that each left x unchanged to rounding level (componentwise
  |dx_j| <= 10 eps max(1, |x_j|), engine variables) while the guard's measure did
  not fall by 10% ends the solve kStalled, `stop_reason`
  `caller_stationarity_stalled` (kAcceptable when every caller-unit component
  passes at `acceptable_stationarity_tol`); an iterate still moving, or the entry
  of an elastic/restoration phase, restarts the window. Both counters are declared
  after the nested `witness` group (2026-12, stat-guard), so `qpd` and `witness`
  keep their offsets; they stay last among the direct fields in the table and the
  JSON. Not folded.

  **THE FIRST-ORDER TEST AT A NON-FINITE HESSIAN** (qp-degen D2,
  `docs/notes/2026-12-qp-phase2-degeneracy.md` section 9). When the subproblem built at an
  iterate has a non-finite Lagrangian Hessian and nothing else non-finite (f, c, the
  gradient and the Jacobian are finite there), the main driver first estimates prices
  WITHOUT second derivatives -- least squares over the equality rows and the inequality rows
  within `feasibility_tol` of active, rows priced negative dropped and the solve repeated,
  at most 8 times -- and measures them with the convergence test (and, on a column-scaled
  solve, the caller-unit stationarity guard). **`hessian_free_kkt_tests`** counts those
  estimates (one per such major, entered at or under the `max_factorizations` ceiling;
  each least-squares solve that factorizes is charged one in `factorizations`, and one
  with no row to price charges none); **`hessian_free_certifications`** those that passed:
  the solve ends kOptimal at that iterate with those prices, before the non-finite-step
  rollback or the `non_finite_iterate` / `non_finite_start` exit. Declared last, after the
  stat-guard pair. Main driver only, so not folded.

  **`restoration_curvature_switches` COUNTS THE PHASE'S CURVATURE RESTARTS** (M7
  W2 RST, appended last after `scaled_convergence_refusals`). Under
  `SqpOptions::restoration_curvature == kModelThenRegularized` (the default) and
  kExact, a restoration sub-solve stops at the first of two triggers: a walk
  subproblem that fails on the exact model (one rejected major on the sub-solve),
  or an exhausted elastic tier whose nested restoration request -- never serviced
  inside a phase -- would end the sub-solve `numerical_error` (that major stays
  the refusal's `kRestore` row). This counts those stops, at most one per
  restoration entry, FOLDED from the sub-solve. The phase then continues from the
  stop point on the regularized model, unless its budget is spent or the model is
  not finite there, in which case the stopped sub-solve's exit stands and the
  count still reads 1. The restart pays one
  `evals_full` (the new wrapper's start), and the regularized wrapper's own reads
  of h at a point whose rows it did not have in hand are charged to
  `evals_values`, so the evaluation partition stays whole. 0 under kModel, under
  kRegularized and under kLbfgsDamped.

  **THE COLUMN RULE'S JACOBIAN PROBE IS AN `evals_values`** (M7 W2 SCL rider).
  Whenever `SqpOptions::column_scaling != kOff` -- the shipped default is kAuto
  since M7 W2 SCW -- the rule evaluates the Jacobians once at the start point,
  unless the warm start carries the decision (the native `SqpWarmStart`'s carried column factors),
  when no probe runs; that query is charged one `evals_values`,
  as the warm-resolution probe's is, and when the one-point rule fires, its
  confirmation read at x + 0.1 max(1, |x|) is charged a second (since 2026-12), so the `evals_full` / `evals_values`
  partition stays a count of every model query. A solve the column layer scaled
  also pays one `evals_full` for the caller-unit re-measurement of the returned
  point. Both are on the counters before the `sqp.solve.end` emission, so the
  trace, the result and the ledger agree. Under `kOff` neither exists.

  **THE RESTORATION EXCURSION RECORD IS A PER-ENTRY READING, OVERWRITTEN, AND
  ITS ABSENCE IS READ OFF ITS OWN COUNT** (M7 W2 M2, the A0 signals page's S5).
  `restoration_entries` counts the restoration phases that RAN and were
  MEASURED -- the resume arm and the not-feasible-enough arm. The four
  absolutes beside it, `restoration_h_in`/`_h_out`/`_f_in`/`_f_out`, describe
  the LAST such entry and are overwritten by each one, on
  `ipqp_rho_demanded_last`'s precedent: the entry violation of two phases does
  not add up to anything. Four rules a consumer needs and cannot read off the
  names:

  * **The absence reading is `restoration_entries == 0`, not a sentinel in the
    four.** They default to `0.0`, and `0.0` is a legal observed violation and a
    legal observed objective, so the count is what says whether a reading
    exists.
  * **The `in` half is the REQUESTING iterate**, `x_k` -- not the seed the phase
    may have started from (`SqpIterate::restoration_seed_used`). The excursion
    being measured is the caller's iterate's.
  * **They are the ENGINE's units** -- the caller's unless
    `SqpOptions::row_scaling` is on -- the units the resume test is taken
    in, and a record with one half in each space would report a scale factor as
    an excursion.
  * **The resume reading is `restoration_feas_out`, not `h_out`** (M7 W2 SNR).
    The resume test reads the convergence test's own feasibility measure --
    `SqpKkt::feasibility`, the inf-norm over rows and box -- and
    `restoration_feas_out` (appended last in the struct) records it at the
    returned point: `restoration_feas_out <= feas_tol` iff the entry RESUMED,
    except at `SqpOptions::restoration_resume_reduction > 0` (M7 W2 P1E), where
    an entry counted in `restoration_reduction_resumes` resumed above it. Until
    SNR the test read the l1 sum `h_out + box` and `h_out <= feas_tol` was the
    resume reading (registered C1: a point every row of which the convergence
    test called feasible was refused). `h_out` is still the l1 sum, which
    bounds the rows' inf-norm from above, so `h_out <= feas_tol` on an in-box
    point still implies the entry resumed -- one way only.
  * **The `out` half is the phase candidate's** (resto-mono I1/review S5): `h_out`,
    `f_out` and `feas_out` describe the point the restoration phase produced, not
    necessarily the point the solve reports. A failed restoration whose point was worse
    than the entry in any of the convergence test's feasibility gates is rolled back --
    the entry point is reported, with its own multipliers -- and the three fields keep
    the declined candidate's values (`feas_out > feas_tol` with the result's `x` equal to
    the entry is that case). On every other exit (a resume, a certified infeasible exit, a
    failed restoration that was no worse) the candidate IS the reported point.
  * **Absolutes, never ratios.** An objective ratio is undefined at `f_in` near
    zero and meaningless across a sign change, and the TRAIN cells in
    restoration's neighbourhood include negative objectives.

  **AT `SqpOptions::restoration_proximity > 0` THE RECORD'S MEANING IS
  UNCHANGED AND THE SUB-SOLVE'S IS NOT** (M7 W2 M2b). The four absolutes are
  `h` and `f` of the CALLER's model at the requesting and the returned iterate,
  which is what they are at every weight. What the weight changes is the
  feasibility wrapper's own objective -- `h + (zeta/2)||D(x - x_k)||^2` rather
  than `h` -- so a depth-1 iteration event's `f` is no longer the violation at
  that iterate, and `restoration_feas_out <= feas_tol` still says the entry
  RESUMED. The shipped weight is 0, at which none of this applies.

  **THE RECORD'S SIXTH FIELD SAYS ITS OWN ABSENCE** (M7 W2 M3a, corrected in
  fix1). `restoration_sub_status` is the sub-solve's terminal status at that
  same last entry, overwritten by each one on the four absolutes' rule -- and,
  unlike them, it defaults to a value that is not a reading: `kNotRun`, spelled
  `not_run`. The first bullet above is therefore a statement about the four
  `double`s and not about the whole record. Two things it does NOT say, and
  both are read elsewhere: whether the entry RESUMED (the parent takes that
  decision on `restoration_feas_out <= feas_tol` alone, before it inspects
  the sub-status at all, so a feasible enough point returned with `max_iter` or
  `interrupted` resumes exactly as an `optimal` one does; the one exception is
  the sufficient-reduction resume below, which reads it), and whether the
  solve holds a CERTIFICATE (that one does require the sub-solve's `kOptimal`,
  and `SqpResult::infeasibility_certified` is what reports it). The certificate
  also requires the restoration point's inf-norm violation to exceed
  `kCertificateViolationMargin * feas_tol` (= 2 * feas_tol,
  `detail/sqp/globalization/restoration.h`): a `kOptimal` sub-solve at inf-norm
  <= 2 * feas_tol takes the no-claim exit, or the reduction resume below when
  `restoration_resume_reduction > 0`.

  **THE SUFFICIENT-REDUCTION RESUME** (M7 W2 P1E,
  `SqpOptions::restoration_resume_reduction = k`, default 0 = off). At `k > 0`
  an entry also RESUMES at `h_out <= k * h_in` with its box held, when the
  sub-solve certified nothing (`numerical_error`, or an `optimal` inside QC-1's
  no-claim margin); `restoration_reduction_resumes` counts those entries, so
  with it on the resume reading is `restoration_feas_out <= feas_tol ||
  restoration_reduction_resumes moved`. A
  certifying `optimal`, `max_iter` and `interrupted` never take it.
  `elastic_last_rung_fallbacks` (the same round) counts elastic ladders that
  handed back their last solved rung (`SqpOptions::elastic_last_optimal_rung`);
  it folds from the restoration sub-solve like `elastic_escalations`.

  **THE CURVATURE-SOURCE GROUP** (M7 QN stage 3, appended last: `eval_hess_calls`
  and thirteen `qn_*` fields; `qn_nonpd_seen` appended after them at the QN
  stages 1-3 review, `qn_dimension` at the QN-quality riders). `eval_hess_calls` counts every Lagrangian-Hessian
  evaluation the solve made -- each subproblem build and each warm-start structure
  probe under `SqpOptions::hessian_mode = kExact` -- and is 0 under `kLbfgsDamped`,
  except under `SqpOptions::restoration_curvature = kRegularized`, whose phase
  sub-solve runs the exact-Hessian path on the regularized wrapper: those calls
  are folded here and never reach the caller's model. It does NOT count the assembly bridge's lay-time pattern walk:
  laying the structures reads the Hessian's pattern through one `eval_hess` per
  lay, so under `kLbfgsDamped` one call per solve and one per restoration entry
  still reaches the model, uncounted here. The `qn_*` fields are all 0 under
  `kExact`: `qn_updates` / `qn_damped` (pairs accepted, of those Powell-damped),
  `qn_skipped_*` by reason (non-finite, zero step, curvature, conditioning),
  `qn_rank_dropped`, `qn_resets_*` by reason (consecutive non-zero-step skips, the
  radius floor, a restoration resume), the two PEAKS `qn_pairs_peak` and
  `qn_lift_rank_peak` (max-folded), and two BUG FLAGS under a positive-definite B,
  counted and never acted on: `qn_kwrong_seen` -- lifted subproblem solves whose
  engine reported a wrong-inertia reading -- and `qn_nonpd_seen` -- lifts built
  while the model did not read positive definite (rounding can push the eigen
  form's smallest eigenvalue to or below zero). `qn_dimension` is the number of
  variables the model carries curvature for (max-folded): the structural count,
  or the nonlinear variables only under `SqpOptions::qn_nonlinear_only` (default
  off). Under the shipped default -- carried dimension at most
  `SqpOptions::qn_full_memory_max` (400) -- the carrier is a full-memory dense
  BFGS with no window, and `qn_pairs_peak` is the pair count since the last reset;
  above that cap it is the L-BFGS window's depth. The whole group FOLDS from the
  restoration sub-solve, which runs its own QN instance on the wrapper's x-block.

  THE THREE REFUSALS AND THE NON-FINITE EXIT WRITE NOTHING. A nested
  restoration, the entry rule (`SqpOptions::max_restoration_entries` and its
  progress guard) and a spent budget never enter the phase;
  the non-finite exit entered it and measured nothing, and the driver's rule
  there is that nothing unmeasured may be reported as evidence. So does an
  exception out of the restoration phase (a callback's at a depth-1 event, a
  model's): the entry's `restoration_entered` is closed in the trace by
  `restoration_exited{s: interrupted}` with `a` absent, and the sub-solve's work
  is folded into the interrupted solve's counters (`SqpSolver::last_result()`),
  but no excursion is recorded and `restoration_entries` does not move. The
  non-finite exit and the exception exit are therefore paired in the trace and
  excluded from the completed-excursion count: `restoration_entered` lines ==
  `restoration_entries` + the `restoration_exited` lines whose `a` is absent
  (`non_finite`, and `interrupted` from an exception). Nothing folds from the
  restoration sub-solve's own excursion record: nested restoration is refused, so
  it is structurally empty.

  THE INTERIOR-POINT ENGINE HAS NO AGGREGATE COUNTER STRUCT. Its countable
  quantities are loose fields on `IpmResult`. The KKT-analysis count this
  section used to name as `IpmSolver::kkt_analysis_count()` is among them: that
  ACCESSOR WAS RETIRED at M6 W5 T8.4 (`ipm/ipm_solver.h:344` records the
  retirement) and the quantity is now two snapshot fields on the returned
  result, `IpmResult::kkt_analyses_total` and `IpmResult::counters.symbolic_analyses`
  (`ipm/ipm_solver_types.h`), beside
  `IpmResult::kkt_factor_counters`, which is the linear layer's group
  as of that solve. `kkt_analyses_total` is the LIFETIME count for the producing
  solver -- it moves once when the structure is first laid and once more at any
  solve entry that finds the model's structure epoch moved -- and
  `counters.symbolic_analyses` is how much of that happened in the call being
  reported. Snapshots rather than accessors, so they describe the solve that
  produced them and cannot go stale behind a caller's back.

## What the shipped IPM default makes live (M7 W2 D1, 2026-09-18)

`IpmOptions`' defaults moved that day — `acceptance_mode` `classic_merit`
-> `filter`, `barrier_governor_mode` `classic_adaptive` -> `monitored`, `max_iters`
500 -> 1000 — as one declared re-derivation event
(`docs/notes/data/2026-09-m7-w2-d1-ipm-default/`). Nothing in this page's
contract changes; what changes is which of the interior-point engine's
diagnostics a STOCK solve populates. `filter_size`, `filter_resets`, `monotone_switches` and `monotone_iterations` of
the last ran `IpmPhaseReport` (named `IpmResult::last_*` until M8 G6)
each carry a `-1` sentinel meaning "the selected strategy or governor is not the
one that reports this", and on a default-configured solve all four used to sit
at that sentinel. They no longer do. A consumer reading `-1` from one of them is
now reading a deliberate non-default configuration, and one reading `-1` off a
run recorded before 2026-09-18 is reading the old default.

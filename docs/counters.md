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
CORE, which changes only at a breaking release with every change listed in that release's
migration guide, and a nested `diagnostics` block. The block may change (members added, renamed or
removed) at any breaking release without a deprecation period, and never changes in a patch release
(the layout is fixed within a patch series; the ABI manifest pins every member's offset). A breaking
release is a minor release while hven is 0.x and a major release from 1.0.0 ([stability.md](stability.md)):
`counters.major_iters` is core, `counters.diagnostics.soc_applied` is not.
The trace's `counters` object and `dump_counters` follow the same split: `{core..., "diagnostics":
{direct..., "ssn", "ipqp", "terminal_certificate", "experimental"}}` and
`diagnostics.<name>`, `diagnostics.ssn.<name>`, .... Each diagnostics block ends with the
experimental counter store (`ExperimentalCounters`), of which only the counters a solve wrote are
emitted. The diagnostics block is a nested value member, not a pointer: no access pays an
indirection. `SqpSolveRecord`'s flat duplicates of diagnostics fields keep their names and are
diagnostics-tier.

Counter GROUPS live in `include/hven/core/solver_counters.h` (`QpdCounters`, nested in
`SqpCounters` until step 9b of the final API round, is gone), plus one in the linear layer. Each is an aggregate of `Index` fields, with a few
exceptions named below, and **the per-field documentation lives in the header, at the field** — the
rules above require it there, and repeating it here would give a reader two places to believe. This
table says only what exists, where, and how many. Counts were re-derived at this head from the
headers: the `X()` tables' entry counts (`kSsnCountersFieldCount`, `kIpqpCountersFieldCount`,
`kSqpCountersFieldCount`, `kIpmCountersFieldCount`), and `sizeof / 8` of
each struct. `QpCounters` has no table, so its count is its declared fields.

| group | header, line range | fields | produced by |
|---|---|---|---|
| `QpDiagnosticCounters` | `core/solver_counters.h` (declared above `QpCounters`) | 125 table entries (`HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS`: 124 `Index` and the `bool k0_reused`), plus the nested `terminal_certificate` and `experimental` (`witness` until step 9a of the final API round); nested as `QpCounters::diagnostics` | the walk (active-set) QP tier, `qp/` |
| `QpCounters` | `core/solver_counters.h` | 4 core table entries (`HVEN_QP_COUNTERS_FIELDS`: `minor_iters`, `factorizations`, `symbolic_analyses`, `dense_factorizations`), plus `diagnostics` | the walk (active-set) QP tier, `qp/` |
| `SsnCounters` | `core/solver_counters.h` | 18 | the SSN QP tier, `qp/` |
| `IpqpCounters` | `core/solver_counters.h` | 43 | the IPQP QP tier, `qp/` |
| (the 26 `qp.witness_*` experimental counters) | `experimental/counter_list.h`, registry `detail/core/experimental_counter_registry.h` | 26 | the walk's stationarity-witness reading (M8 QPC-S); until step 9a of the final API round the nested `StationarityWitnessCounters` (`diagnostics.witness`). Owned by the experimental key `qp.stationarity_witness_reading`: written (and emitted under `diagnostics.experimental`) only when it is on |
| (the 9 `ipm.*` line-search experimental counters, 0.2.1) | `experimental/counter_list.h`, registry `detail/core/experimental_counter_registry.h` | 9 | the interior-point line search: `ipm.untested_step_commits`, `ipm.line_search_exhausted_ladders` and `ipm.line_search_rungs_tested` are unowned (written by every interior-point solve); `ipm.line_search_alpha_min_exits`, `ipm.line_search_failure_exits` and the three published exceptions' commits `ipm.line_search_tiny_steps`, `ipm.line_search_watchdog_steps` and `ipm.line_search_soft_steps`, and `ipm.second_order_corrections_accepted`, are owned by the experimental key `ipm.line_search_alpha_min` |
| (`ipm.curvature_tests`, `ipm.curvature_test_failures`, `ipm.curvature_tests_unknown_pivots`, 0.2.1) | `experimental/counter_list.h`, registry `detail/core/experimental_counter_registry.h` | 3 | the interior-point inertia-free curvature test on perturbed-pivot factorizations; owned by the experimental key `ipm.perturbed_pivot_curvature_test` |
| (`ipm.acceptance_free_mu_resets`, 0.2.1) | `experimental/counter_list.h`, registry `detail/core/experimental_counter_registry.h` | 1 | the interior-point filter's free-mode reset; owned by the experimental key `ipm.acceptance_reset_on_free_mu` |
| (`ipm.step_refinement_solves`, `ipm.step_reanalyses`, 0.2.1) | `experimental/counter_list.h`, registry `detail/core/experimental_counter_registry.h` | 2 | the interior-point step solve's residual test (refinement solves; fresh analyses of a factorization refinement could not repair); owned by the experimental key `ipm.step_residual_test` |
| (`sqp.box_projected_steps`, `sqp.box_projection_peak_change_eps`, `sqp.box_projection_refused_steps`, `sqp.box_projection_converged_steps`, 0.2.2) | `experimental/counter_list.h`, registry `detail/core/experimental_counter_registry.h` | 4 | the SQP driver's projection of each step onto the variable bounds before the trial point is formed, and the subproblem answers it refuses because the projection made a real step a zero step at a point the convergence test does not pass with the answer's multipliers, and those it commits as a zero step at the iterate because the test passes; unowned (written by every SQP solve) |
| (`sqp.repeated_qp_ends`, `sqp.unjudged_qp_list_peak`, `sqp.standing_price_fits`, `sqp.standing_price_fit_adoptions`, 0.2.3) | `experimental/counter_list.h`, registry `detail/core/experimental_counter_registry.h` | 4 | the SQP driver's rules where x stands: a solve whose QP subproblems repeat without a judged step between ends, and the multipliers are estimated again once; written only where not 0 |
| `TerminalCertificateCounters` | `core/solver_counters.h` (declared above `QpCounters`) | 20 | the terminal certificate readings (qp-terminal-cert, qp-cert-contract), nested as `QpCounters::diagnostics.terminal_certificate` (one QP solve) and `SqpCounters::diagnostics.terminal_certificate` (summed over every reading of an SQP solve's subproblems, the walk's and `refine_on_face`'s) |
| `SqpDiagnosticCounters` | `core/solver_counters.h` (declared above `SqpCounters`) | 142 table entries (`HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS`; 146 eight-byte words: `rejection_run_histogram` is one entry, an array of five), plus the nested `ssn`, `ipqp`, `terminal_certificate` and `experimental` (`qpd` until step 9b and `witness` until step 9a of the final API round); nested as `SqpCounters::diagnostics` | the SQP driver, `sqp/` |
| `SqpCounters` | `core/solver_counters.h` | 21 core table entries (`HVEN_SQP_COUNTERS_FIELDS`), plus `diagnostics` | the SQP driver, `sqp/` |
| `IpmCounters` | `core/solver_counters.h` | 14 table entries (18 words: `recovery_depth_histogram` is one entry, an array of five), plus `diagnostics` (`IpmDiagnosticCounters`, which holds only `experimental` at 0.2.0; its table `HVEN_IPM_DIAGNOSTIC_COUNTERS_FIELDS` is empty) | the interior-point driver |
| `SymmetricFactor::Counters` | `linear/symmetric_factor.h:728-796` | 13 | every sparse symmetric factor, `linear/` |

The layout at 0.2.0 (Linux x86-64; the sizes are the ABI manifest's,
`tests/compat/manifest/v0.2.0.txt`). `sizeof(SqpCounters)` is 3024 bytes: the 21 core fields (168
bytes) and `SqpDiagnosticCounters` (2856), which holds 146 words of direct fields (1168 bytes) and
carries whole `SsnCounters` (144), `IpqpCounters` (344), `TerminalCertificateCounters` (160) and the
experimental store `ExperimentalCounters` (1040: 128 counters and a 128-bit written bitmap).
`sizeof(QpCounters)` is 2232: the 4 core fields (32) and `QpDiagnosticCounters` (2200), which holds
125 words of direct fields (1000 bytes: 124 `Index` and `bool k0_reused`, padded to a word) and
carries `TerminalCertificateCounters` (160) and the experimental store (1040).
`sizeof(IpmCounters)` is 1184: 18 words of core fields (144) and `IpmDiagnosticCounters` (1040, the
experimental store alone). The compositions are pinned in `tests/solver/test_threads.cpp`,
`tests/solver/test_callback.cpp` and `tests/ipm/test_ipm_counters.cpp`. Counting each table entry
once, with the nested groups inside their parent and not again beside it, the SQP side is
21 + 142 + 18 + 43 + 20 = 244 entries and the QP side 4 + 125 + 20 = 149, plus each store's
experimental counters. Earlier versions of this page gave the layout before the core / diagnostics split, the
experimental store and steps 9a-9c of the final API round (`SqpCounters` was 2256 bytes on the
qp-degen head, with the nested `QpdCounters` and `StationarityWitnessCounters`); the CHANGELOG
records each size change, and the per-step history of the SQP table's growth is in the comment
above `expect_counters_identical` in `tests/solver/test_threads.cpp`.

The walk's lazy data perturbation (`detail/qp/walk/degeneracy_band.h`) counts in three
`QpCounters` diagnostics fields: `perturb_activations` (constraints relaxed), `perturb_resets`
(restorations of the exact data with shifts active) and `perturb_resumes` (restorations the walk
resumed after). The perturbation has no option: THE CYCLE-PROOF MEMORY's first cycle event arms it
on the default path (below), so the three are 0 on any walk with no cycle event. The earlier degeneracy arms
and the perturbation's own option (`QpOptions::degeneracy_*`) were removed in step 9b of the final
API round with their eleven counters (`repair_order_snaps`, `drop_band_repicks`, `ratio_band_ties`,
`ratio_band_repicks`, `band_closing_repicks`, `band_pin_shift_admits`, `band_flag_extra_passes`,
`band_closing_passes`, `band_budget_exhausted`, `exchange_band_repicks`,
`exchange_leaver_residual_drops`); docs/migration-0.2.md lists them.

The walk-on-degenerate-faces work (`docs/notes/2026-12-walk-degenerate-faces.md`) appends
six more `QpCounters` fields after the perturbation group, all `Index` (eight when it landed; the one-step
fallback's two were removed with the fallback, below). Since step 9c of the final API round the
five option-gated ones are experimental counters `qp.<name>` owned by the experimental key
`qp.converged_refinement` (until then `QpOptions::converged_refinement`), written only when it is
set; one is not option-gated and stays a diagnostics field:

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
`QpSolveOverrides::row_accuracy_cap` and opened the terminal polish (adopted or not); since step 9c
the experimental counter `qp.row_accuracy_polish_opens`, owned by `qp.converged_refinement`. 0 unless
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
an agreeing inertia read for an H not known convex). ENFORCED since stage B: no `kOptimal` is returned on a
failed certificate (see the stage-B fields below). `reads` counts readings (one per exit
reached, an exit that returns to the walk included; the reason fields read the verdict after the
repairs); `row_structural`, `_row_feasibility`, `_bound`, `_cap`,
`_sign`, `_stationarity`, `_complementarity` and `_second_order_unverified` count readings that FAILED, by the
first condition that failed (in that order: a row past the walk's structural margin, a failing bound,
a gray row, then the rest); `weakly_active` readings with a working member whose
multiplier, as computed, is at most 10 `optimality_tol` of the data scale (0 is no assurance that no
multiplier is exactly zero); `reprices` readings whose re-price moved a pinned bound multiplier past
rounding. The residuals themselves are on
`QpSolution::certificate` (`detail::TerminalCertificate`). Folded into `SqpCounters::diagnostics.terminal_certificate`
(below).

qp-terminal-cert stage B appends eight more (`Index`), THE CERTIFICATE ENFORCED. A failed certificate
at the walk's exit takes bounded repairs (`QpEngine::enforce_terminal_certificate`): an unregularized
face re-solve (at most 2 per solve), a return to the walk (a gray row: under the row contract's own
16-return budget; a sign or complementarity failure: the member it names is released, at most 2 per
solve), one fresh inertia read for an unverified second order (one per solve); else `kNumericalError`
with the reason on `QpSolution::certificate` (since qp-cert-contract: `kInexact` for a gray row, a
sign, stationarity, complementarity or an unverified second order, `kNumericalError` for a structural
row, a bound or the cap; below). `resolves` counts the face re-solves and, since v0.2.1, the least-squares multiplier fits of a
stationarity failure whose rounding floor exceeds the tolerance (one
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
and, when the answer's second order is unverified, its curvature x'Hx >= 0. A main subproblem or a
correction of the active-set kernel alone (no walk behind it) is not refused for that curvature; the walk
and the elastic rungs are. An accepted answer is an ordinary step. `qp_inexact_accepted_row_feasibility`, `_stationarity`, `_complementarity`, `_second_order_unverified`
count acceptances by reason and `qp_inexact_accepted_main`, `_soc`, `_elastic`, `_face` by site (the two
partitions sum to the same total); `qp_inexact_refused_multiplier_sign`, `_residual`, `_curvature` count refusals by
verdict. A refused main, SOC or rung answer becomes a failed subproblem (`kNumericalError`, multipliers
cleared: the failure step, the retry ladder, elastic, restoration); a refused face answer leaves the
tier's own answer standing. The reasons and refusals are the public `QpInexactReason` and
`QpInexactDisposition` values, and the rule is stated in full in [qp-subproblems.md](qp-subproblems.md).

**Naming rule.** A counter that counts by a public enum value uses that value's string: the acceptance
counters are named by `QpInexactReason` (`row_feasibility`, `stationarity`, `complementarity`,
`second_order_unverified`; there is no `multiplier_sign` acceptance, because the rule refuses a wrong
sign) and the refusal counters by `QpInexactDisposition` without its `refused_` prefix (`multiplier_sign`,
`residual`, `curvature`).

qp-cert-contract folds all of them (nineteen, then twenty with `inexact`) into `SqpCounters::diagnostics.terminal_certificate` (`TerminalCertificateCounters`, the
same names; `detail::accumulate_terminal_certificate_counters`): the walk's readings at the five sites that
fold the QP counters (primary, retry, SOC, elastic rungs, restoration sub-solves), and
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
cleared its per-point marks. All three, and the three `perturb_*` fields, are folded into
`SqpCounters::diagnostics` fields of the same names (the trace's `counters.diagnostics.<name>`),
summed over every QP solve the SQP performs (qp-degen D2; until step 9b they were the nested
`qpd` group); a walk a cycle stop ended reaches the SQP as any `kIterationLimit`
(`qp_maxiter_exits`).

`optimal_row_gray_exits` keeps its meaning (a gray-zone exit, counted); under the EXPERIMENTAL
experimental key `qp.strict_row_certificate` that exit is not certified: the terminal certificate is still
read and the walk returns `kInexact` with reason `row_gray` (the reading's own first reason if it
failed on its own), for the SQP's inexact acceptance rule. None of the six is folded into `SqpCounters`; a consumer reads them through the ledger's
per-subproblem `QpCounters`.

**THE PERTURBATION AND CYCLE-PROOF COUNTERS FOLD BY NAME** (flat
since step 9b of the final API round). The six (`perturb_activations`, `perturb_resets`,
`perturb_resumes`, `cycle_events`, `cycle_stops`, `point_memory_holds`) are direct
`SqpCounters::diagnostics` fields, each with the name of the `QpCounters` field it sums, so a field
renamed on one side fails to compile at the fold. They are summed by
`detail::accumulate_cycle_proof_counters` over EVERY QP solve the SQP solver performs: the primary
solve, the retry re-solve, the second-order-correction re-solve, each elastic-ladder rung, and each
restoration sub-solve (which folds its own). The per-subproblem ledger (`SolveRecord::counters` in
`core/ledger.h`, a whole `QpCounters`) sees only the primary engine's solves, so its sum is a lower
bound on the SQP field; the difference is the SOC, elastic and restoration QPs. The face-refinement
solves (`refine_on_face`) run no walk and contribute 0. The other walk groups (`zero_motion_*`,
`dep_*`, `ride_*`) are not folded and still reach a consumer through the ledger alone.

The final API round (`docs/qp-subproblems.md`, "Second-order evidence") appends four, all
`Index`, to `SqpCounters::diagnostics`: `qp_second_order_certified`, `qp_second_order_convex`,
`qp_second_order_indicated`, `qp_second_order_unverified` -- the public SQP iteration records
(history, callback, trace) whose `qp_second_order` carries that label, counted when the record is
pushed, so an attempt no record follows is not counted. A restoration phase's records are folded
in (`detail::fold_qp_second_order_counters`), so each equals the number of trace `iter` lines,
depths 0 and 1 together, with that label. `qp_second_order_certified` is 0 in 0.2.0 (no
producer). Reporting only: no solver decision reads them. `TerminalCertificateCounters` is
unchanged.

**The aggregate is no longer "`Index` fields (and one `bool`)" alone**, and has
not been for some time: `SqpCounters` carries four `double`s and two enums
(`start_level_used`, a `StartLevel`, and `restoration_sub_status`, a `RestorationSubStatus`). A CATEGORICAL reading is a legitimate counter here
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

*(Re-derivation.* The field shipped as a bare `SolveStatus`
defaulting to the enum's zero, `kOptimal`, with absence left to the count. That
made a never-restored solve report `optimal` for a sub-solve it never ran -- a
legal success value doing duty as an absence, which the review called a consumer
hazard, so it was withdrawn. The replacement has the SAME underlying type
and therefore the same width, so no pin below moves: 50 fields then, `sizeof` 856 then,
and the only trace byte that changes is this key's own value on a solve that
never restored, which now reads `"not_run"` instead of `"optimal"`.)

FOUR OF THESE ARE PINNED AGAINST A MACRO TABLE, not merely declared:
`SsnCounters`, `IpqpCounters` and `SqpCounters` (and, until step 9b, `QpdCounters`) each carry an `X()` list used to
serialize them, and an aggregate-arity `static_assert` beside it fails to
compile if a field is added without an entry in its declaration position
(`detail/core/aggregate_arity.h`; the arity pins are in `src/trace/json_lines_trace_sink.cpp`, and the offset-order asserts
are at `solver_counters.h:959`, `:1494`, `:1556` and `:2876`). A field added to
one of those four therefore cannot silently miss the trace.

---

The per-component status log and the note on what the shipped IPM default makes live are
engineering history: [notes/2026-12-counters-history.md](notes/2026-12-counters-history.md).
The contract of each counter is the generated [counters-reference.md](counters-reference.md).

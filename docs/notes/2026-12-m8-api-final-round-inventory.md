# M8 final API round: the public-surface inventory since the name freeze

Status: ANALYSIS for the final API round. Nothing in this note changes code. Base: `origin/m8` at
`4e4100ac7` (Merge PR #37, qp-degen, 2026-12-11). Freeze point: `6d10c70f9` (2026-11-06, "docs(m8-b8):
riders evidence (r2)"), the last commit of the B1-B8 break window. CHANGELOG's 0.2.0 entry calls this
point "the names freeze", and AP-5 §0 says "The B1-B8 break froze the public names". This note asks one
question of every public name that has changed since then: is this the name and shape v0.2.0 should
promise? After the tag, each rename or removal costs a SemVer break. Before it, each one is a sed.

**Scope.** The public surface is everything a header under `include/hven/` declares outside
`include/hven/detail/`, plus any `detail` type that a public struct's member reaches. The note also
covers the generated option rows (`docs/options-reference.md`), the counter X-macro tables, and the
trace v1 keys, which are the counter names plus the trace records' members.

**Pending work this round must follow.** Two branches will still change the surface before the tag,
so the round runs after both of them:

- `qp-fallback-removal` (uncommitted in its worktree at `4e4100ac7`) deletes
  `QpCounters::one_step_fallbacks` and `one_step_fallback_verdicts`. It also edits `qp/qp_types.h`,
  `detail/qp/qp_options_fields.h`, `docs/counters.md`, `docs/options-reference.md` and
  `docs/trace-schema-v0.md`.
- `qp-indep` (S0 prototype at `8224e8b8b`; design in `qp-indep-design`,
  `docs/notes/2026-12-qp-independence-test-design.md`) will add a working-set independence option and
  probably its counters. Today it touches only `detail/qp/walk/qp_indep_spike.h`.

Re-run §6's method from `4e4100ac7` to the new head once both have landed, and fold the delta into §1
before starting the work in §4.

---

## 0. Summary

The 62 rows in §1 cover roughly 770 added, changed or removed public names: 161 counter fields, about
200 enumerators, options, result fields and functions, and the rest trace and iteration record members.

| verdict | rows | what they are |
|---|---|---|
| KEEP | 42 | the 17 sanctioned design-round groups (AP-5 G1-G7, G-RB, G-S, AP-4, TR-A..E, RS), plus 25 solver-work additions that already follow the rules (diagnostics counters among them, subject to O3) |
| RENAME | 7 | `StopReason::kRestorationWorkLimit`; the two skipping-phases message kinds; `ElasticEntry`/`ElasticLadderRow`; `qp_dump_dir`; `ssn_lm_sigma_c`/`_exponent`; `elastic_rho0_headroom_rungs`; `dense_factorization` |
| MOVE | 7 | `QpSolveOverrides`, `linear::SolveContext`/`SolveContextScope`/`SolveTally`/`AnalysisTally` to `detail`; the witness reading (option and 26 counters) and the two "Experimental" walk options to `detail`; `row_scaling_power_of_two` to the advanced tier; the PF-2b backend-solve counters to the unstable diagnostics block |
| REMOVE | 3 | `StopReason::kInconsistentEqualities` (retired: no engine produces it); the five QPD arm options, which are off by default and were never adopted; the 14 QPD arm counters that go with them |
| NEEDS OWNER DECISION | 3 rows + 2 cross-cutting | rows B8 (O1), B15b (O2), C11 (O3); O4 and O5 span many rows. Five decisions in all, O1-O5 below |

**The owner decisions (O1-O5).**

- **O1: what users see behind `QpStatus::kInexact`.** The public enum's documentation sends the reader
  to `QpSolution::certificate`, "a detail type for now". `QpSolution` is not reachable from any public
  header (it lives in `detail/qp/qp_problem.h`, and no public header includes `detail/`). So the value is
  visible to users (`SolveResult::qp_status`, `IterationRecord::sqp->qp_status`,
  `ElasticLadderRow::main_status`), but its reason cannot be read. Two ways out:
  - (a) publish a small certificate summary: the failing reason enum, plus the worst row residual and
    the worst stationarity residual;
  - (b) rewrite the documentation so it stands alone, and keep the reason in the trace only.

  Recommendation: (b) now, (a) with the QP-solver API later.
- **O2: experimental and measurement switches in public options.** These are the options that are off by
  default and were never adopted:
  - the five QPD arms `qp.degeneracy_*`;
  - `qp.converged_refinement` and `qp.strict_row_certificate` (both described as "Experimental");
  - `qp.stationarity_witness_reading` ("Non-enforcing", a pure measurement read);
  - `advanced.restoration_slack_reset`;
  - the TU-0 lever `row_scaling_power_of_two`, which sits in the SQP *user* tier.

  The QP ones sit in the SQP user tier, and their descriptions name round codenames ("QPD R1d", "QPD-P").
  Recommendation: remove the QPD arms and their counters. Move the measurement switches behind a
  `detail` testing struct, set by tests and by hven-bench arms only. Keep `restoration_slack_reset` only
  if PR #33's evidence argues for keeping it as a tuning lever.
- **O3: the shape of the v0.2.0 counter contract** (§3). There are 446 SQP-side fields plus 14 IPM fields.
  The owner chooses between (a) a struct split, with a stable core plus an explicitly unstable
  `diagnostics` sub-struct, and (b) a documented stability tier on flat structs (no layout break).
  Inside this decision: whether counter names now come under naming rule O (for example `terminal_cert_`
  becoming `terminal_certificate_`, `qpd` becoming a word). Today B8's exemption keeps counters on "the
  counters contract's name", but every name in question was born after the freeze.
- **O4: trace v1 key spelling and the counters block.** v1 is untagged ("pre-tag correction"). Two
  questions follow.
  - Do the v1 record members get the naming rules before the tag? Today they keep v0-era spellings under
    the trace-key exemption: `wall_s`, `*_time_s`, `col_spread`, `ws_algebra`, `obj_scale`, `me`/`mi`,
    `n_reduced`, `t_s`, `pred_df`.
  - Should the v1 freeze table declare `solve.end.counters` outside the freeze? About 140 counter keys
    were added after GL-0 (PF-2b, RF-1, QPD, witness, terminal_cert, qp_inexact). They are recorded only
    in the superseded v0 document, so the v1 freeze table is already incomplete for that block.
- **O5: three per-iteration shapes, each split per engine.** `IterationEvent` (the callback),
  `IterationSnapshot` (the best iterate and `snapshot()`) and `IterationRecord` (the trace) each carry
  per-engine blocks. Two of those blocks overlap: `IpmIterationInfo`/`SqpIterationInfo` (G5) and
  `IpmIterationRow`/`SqpIterationRow` (TR-A). For example `tr_binding`, `trust_radius`, `qp_status`,
  `verdict` and `regularization_dual` appear in both, and the row adds about 24 more. The owner chooses:
  (a) one engine block shared by the callback and the trace, the callback seeing a prefix; or (b) keep
  the two, with a stated rule ("the callback block is the stable subset; the trace row is diagnostics").

---

## 1. Inventory and verdicts

Most of the post-freeze churn landed directly on `m8`: only PR #36 (qp-terminal-cert), PR #37
(qp-degen) and PR #38 (qp-cert-contract) brought public names in through merges. **CL** and **mig**
say whether `CHANGELOG.md` and `docs/migration-0.2.md` mention the name (hit counts are in the
appendices). Where a commit-message pickaxe matched an older string, the commit below is the true
introducer, corrected by hand.

### 1.1 Sanctioned design rounds (already designed and reviewed; verified, not re-litigated)

| # | names | kind | where | change | CL / mig | verdict |
|---|---|---|---|---|---|---|
| A1 | `StopSource`, `StopToken` (+ `request_stop`, `stop_requested`, `stop_possible`, `token`), `SolveBudget::stop`, `detail::stop_flag` (an inline helper in `core/stop.h`) | type, function, field | `core/stop.h`, `solver/solve_result.h` | AP-5 G1 `58c5ea00b` | yes / yes | KEEP |
| A2 | `StopReason` (replaces `IpmStopReason` and `SqpStopReason`; values `kNone`, `kCallbackStop`, `kStopRequested`, `kException`, `kNonFiniteStart`, `kNonFiniteIterate`, `kEvaluationFailure`, `kStageStalled`, `kRestorationLocallyInfeasible`, `kSubproblemFailure`, `kRestorationRefused`, `kRestorationNonFinite`, `kRestorationNoClaim`, `kRestorationFailed`); `SolveResult::stop_reason`; removes `IpmSolver::last_stop_reason`, `SqpSolver::last_stop_reason` | enum, field | `core/solver_status.h` | G1 `58c5ea00b` | yes / yes | KEEP |
| A3 | `CallbackAction::kStopReturnBest`, `IterationSnapshot`, `snapshot()`, `SolveResult::best_iterate` | enum value, type, function | `solver/iteration_record.h`, `solver/solve_result.h` | G3 `29399d15d` | partial / yes | KEEP |
| A4 | `SolveResult::returned_pre_restoration_point` | result field | `solver/solve_result.h` | G2 `3d6932485` | no / yes | KEEP |
| A5 | `IterationPayload::kConstraints`, `kBoundMultipliers`, `kDefaultIterationPayload`, `IpmIterationInfo`, `SqpIterationInfo`, `IterationEvent::{g, z_lower, z_upper, ipm, sqp, recovering, event_index, row_violation}` (the last two from AP-4 G6/G7) | enum value, type, field | `solver/solve_result.h` | G5 `d4c73489a`, AP-4 G6 `26a5e5969`, G7 `8752eb46e` | partial / yes | KEEP (shape: O5) |
| A6 | `IpmCounters` (14) + `kIpmCountersFieldCount`, `IpmResult::counters`, `IpmPhaseReport` (+10: `filter_resets`, `filter_size`, `funnel_width`, `kkt_factor_status`, `monotone_iterations`, `monotone_switches`, `proximal_regularization_{primal,dual}`, `restoration_{entries,iters}`), `IpmSolveRecord::counters`, `last_ran_phase()`; removes 17 `IpmResult::last_*` and related fields | type, field | `core/solver_counters.h`, `ipm/*` | G6 `0423a7562` (approved C295) | no / yes | KEEP |
| A7 | `IpmConvergence::{stationarity, feasibility, complementarity}` (replace `kkt`, `barrier`); `Ipm/SqpTerminationOptions::acceptable_*_tol`, `divergence_*_tol` (`kkt`/`barrier` become `stationarity`/`complementarity`); `SqpTiming` (`engine_seconds` moved off `SqpResult`); `worker_options` (was `ipm_worker_options`); `SqpResult::timing` | field, type, function | `ipm/`, `sqp/` | G7 `3e609fdec` | yes / yes | KEEP |
| A8 | `ReturnBest {kNever, kOnLimit, kOnAnyNonOptimal}`, `CommonOptions::return_best`; removes `IpmOptions::return_best`, `best_iterate_criterion`, `IpmBestIterateCriterion` (4 values), `SqpOptions::return_best_on_max_iterations` | enum, option | `solver/common_options.h` | G-RB `1f912287c`, `683897c48` | no / yes | KEEP; CHANGELOG line missing |
| A9 | The IPM's restoration-locally-infeasible exit becomes `kInfeasible` (uncertified) | semantics | `core/solver_status.h` | G-S `b456f4a44` | yes / yes | KEEP |
| A10 | `OptionInfo {name, type, default_value, range, tier, doc}`, `OptionTier {kUser, kAdvanced}`, `ipm_option_info`, `sqp_option_info`, `write_options_reference` | type, function | `solver/options_reference.h` | AP-4 G2 `efbcfc43c` | no / yes | KEEP |
| A11 | `IpmSolver::solve(problem, x0, budget)`, `SqpSolver::solve(problem, x0, budget)` | function | `ipm/ipm_solver.h`, `sqp/sqp_solver.h` | AP-4 G4 `2df65c701` | yes / yes | KEEP |
| A12 | `dense_jacobian_structure`, `dense_jacobian_nonzeros`, `dense_lower_hessian_structure`, `dense_lower_hessian_nonzeros` | function | `model/nlp.h` | AP-4 G5 `3f6ae8674` | no / yes | KEEP |
| A13 | `IterationEvent::violation` becomes `row_violation` (and the snapshot's too) | rename | `solver/` | AP-4 G7 `8752eb46e` | no / yes | KEEP |
| A14 | Trace v1. `TraceSink::{on_iter, on_message, on_solve_begin, on_solve_end, on_solve_abort}` replace 13 per-engine hooks (on the sink, `FanOutTraceSink`, `JsonLinesTraceSink` and `ConsoleTraceSink`). New: `IterationRecord`, `IterTraceEvent`, `SolveBeginTraceEvent`, `SolveEndTraceEvent`, `MessageTraceEvent`, `Ipm/SqpSolveBeginInfo`, `Ipm/SqpSolveEndInfo`, `Ipm/SqpIterationRow`, `MessageKind` (replaces `IpmMessageKind`), `MessageSeverity`, `default_message_severity`, `TraceEngine`, `IterationTier`, `DeclaredDiagnosticsTrace`, `ConsoleColor`, `ConsoleTraceSink::Format::{color, timing}` (replaces `wide`), `Verbosity::kDetail`, `JsonLinesTraceSink::kSchemaVersion`. Removed: the v0 event structs, `SqpIterate`, `kAbsentDouble`, `format_iteration_table` + 5 helpers, `SqpSolver::ssn_tier_threads`/`ipqp_tier_threads` | type, enum, function | `trace/`, `solver/iteration_record.h` | TR-A `45a94fefe` and later TR-B..E | partial / yes | KEEP (key spelling: O4) |
| A15 | `dump_counters` | function | `trace/` | TR-E | no / yes | KEEP |
| A16 | `IpmResult::history` (one history shape on both engines) | result field | `ipm/ipm_solver_types.h` | TR-D | yes / yes | KEEP |
| A17 | Header moves (`drivers/` split into `ipm/`, `sqp/`, `solver/`, `trace/`; `qp/qp_options.h`; `core/detail/aggregate_arity.h` moved to `detail/`) | include paths | all | RS-1, RS-2, RS-R1 | no / yes (full map) | KEEP |

### 1.2 Solver-work additions (not designed as API; the main review target)

| # | name(s) | kind | where | introduced | CL / mig | verdict and reason |
|---|---|---|---|---|---|---|
| B1 | `StopReason::kSubproblemIterationLimit` | enum value | `core/solver_status.h` | rf1-c `5ba2828ea` | yes / yes | KEEP |
| B2 | `StopReason::kTrustRegionFloor` | enum value | ″ | rf1-a `404ed66b9` | yes / no | KEEP |
| B3 | `StopReason::kRestorationWorkLimit` (string `restoration_work_limit`) | enum value | ″ | rf1-b2 `a7cd75317` | **no / no** | **RENAME** to `kRestorationStalled`. Its own doc says "the restoration phase stalled", and the verdict is kStalled. "WorkLimit" collides with `SolveStatus::kWorkLimit`, which means `max_factorizations` was reached. Siblings: `kStageStalled`, `kCallerStationarityStalled`. |
| B4 | `StopReason::kRestorationSecondOrderRefuted` | enum value | ″ | ainf-fix `55b61857c` | yes / no | KEEP |
| B5 | `StopReason::kCallerStationarityStalled` | enum value | ″ | stat-guard `cc904318c` | yes / no | KEEP. "Caller units" is the vocabulary the options reference uses, and the meaning does not overlap B2/B3 (a guard refusal stall, not a trust-region or restoration stall). |
| B6 | `StopReason::kInconsistentEqualities` (value 10) | enum value | ″ | TR-A `45a94fefe` (re-homed from `SqpStopReason`) | yes / yes | **REMOVE.** Its doc says "RETIRED: no engine produces it ... kept so the value and name stay stable". Nothing is stable before v0.2.0. Renumbering the values after it is a sub-decision (no ABI is promised, but the trace emits the name string, not the number). `MessageKind::kInconsistentEqualities` is still emitted (`src/sqp/sqp_solver.cpp:9862`): check what that note now means, and KEEP it only if it is live. |
| B7 | `SecondOrderCheckState {kNotRun, kPassed, kLimited, kRefuted}`, `SolveResult::infeasibility_second_order`, `MessageKind::kRestorationSecondOrder`, `SqpTiming::restoration_second_order_seconds` | enum, result field | `core/solver_status.h`, `solver/solve_result.h`, `sqp/` | ainf-fix `623aedbbf`, `55b61857c` | yes / no | KEEP. The field is SQP-only on the shared base; the IPM always reports `kNotRun`, as documented. Add a migration-0.2 line. |
| B8 | `QpStatus::kInexact` | enum value | `core/solver_status.h` | qp-cert-contract `a01a53032` (PR #38) | yes / yes | **NEEDS OWNER (O1).** The value is right. Its doc points at a `detail` type the user cannot reach. |
| B9 | `ElasticEntry {kIpqpFallback, kRefusedCertificate, kVerifiedInfeasible, kWorkingSetTermination}`, `ElasticLadderRow` (13 members) | enum, record | `solver/iteration_record.h` | I17 `997316631` | no (as names) / no | **RENAME** to `SqpElasticEntry`/`SqpElasticLadderRow`. They are SQP-only records, siblings of `SqpIterationRow`/`SqpIterationInfo`, and `SqpElasticRungEngine` names the same ladder. |
| B10 | `QpDumpPolicy {kOff, kFailed, kAll}`, `SqpAdvancedOptions::qp_dump_policy`, `qp_dump_dir` | enum, option | `sqp/sqp_options.h` | I17 `997316631` | yes / no | KEEP the policy. **RENAME** `qp_dump_dir` to `qp_dump_directory` (rule O: abbreviations are expanded). |
| B11 | `SqpOptions::caller_step_limit`, `column_scaling_factor_max` | option | `sqp/sqp_options.h` | I17 `997316631` | yes / no | KEEP |
| B12a | `SqpAdvancedOptions::ssn_lm_sigma_c`, `ssn_lm_sigma_exponent` | option | ″ | TU-0 `30de4d221` | **no / no** | **RENAME** to `ssn_levenberg_marquardt_scale`, `ssn_levenberg_marquardt_exponent` (rule O: `lm` and `sigma_c` are not words, and neither is an engine-formulation symbol a user would know). |
| B12b | `SqpAdvancedOptions::elastic_rho0_headroom_rungs` | option | ″ | TU-0 | **no / no** | **RENAME** to `elastic_rho_initial_headroom_rungs` (rule O: a start value is `<parameter>_initial`; `rho` is allowed as a symbol, `rho0` is not). |
| B12c | `SqpOptions::row_scaling_power_of_two` | option (USER tier) | ″ | TU-0 | **no / no** | **MOVE** to the advanced tier (or REMOVE under O2). It is a tuning lever, off by default and not adopted, and it should not sit beside `row_scaling` in the user tier. |
| B12d | `SqpTrustRegionGrowth {kRatio, kRatioOrFeasibilityStep, kAnyAccepted}` + `trust_region_growth`, `adaptive_dual_regularization_max`, `restoration_elastic_seed`, `ssn_farkas_residual_tol`, `ssn_uncertain_tol` | enum, option (advanced) | ″ | TU-0 | **no / no** | KEEP the names (they follow rules T and O). Add the missing CHANGELOG entry for all nine TU-0 levers. |
| B13 | `SqpAdvancedOptions::restoration_stall_factorizations` | option | ″ | rf1-s1 `cfa600be0` | **no / no** | KEEP. Add a CHANGELOG entry. |
| B14 | `SqpAdvancedOptions::max_restoration_escapes` | option | ″ | ainf-fix `623aedbbf` | yes / no | KEEP |
| B15a | `SqpAdvancedOptions::elastic_funnel_restoration` (default on) | option | ″ | resto-slow `87b1e70d3` (PR #33) | yes / no | KEEP |
| B15b | `SqpAdvancedOptions::restoration_slack_reset` (default off) | option | ″ | resto-slow `87b1e70d3` (PR #33) | yes / no | **NEEDS OWNER (O2).** An off-by-default arm. |
| B16 | `SqpOptions::termination` / `SqpTerminationOptions` (four `acceptable_*_tol`) | option | ″ | rf1-c `5ba2828ea` (G7 names) | partial / yes | KEEP. It mirrors `IpmTerminationOptions` minus `acceptable_iterations`/`divergence_*`, which the SQP does not have. |
| B17 | `QpOptions::degeneracy_repair_key`, `degeneracy_drop_band`, `degeneracy_ratio_band`, `degeneracy_exchange_band`, `degeneracy_perturbation` | option (rows in the SQP USER tier as `qp.*`) | `qp/qp_types.h` | QPD R1a-d, QPD-P (`ac0769db9`, `008f18236`, `95a1e2214`, `ce4287945`, `59b8585ea`) | yes / **no** | **REMOVE** (owner confirms, O2). All default off. `QpdCounters`' doc: "the default path runs independent_working_set without QPD R1a". The descriptions carry codenames "(QPD R1d)", "(QPD-P)". The cycle-proof memory (qp-degen D1) is on by default and reuses the QPD-P perturbation internally: keep that mechanism, drop the switch. |
| B18 | `QpOptions::converged_refinement`, `strict_row_certificate` | option (user tier) | `qp/qp_types.h` | qpc `70e0c9a4c`, walk `83d1de066` | yes / no | **MOVE** to `detail` (a testing struct), or REMOVE (O2). Both are described as "Experimental" and both are off by default. |
| B19 | `QpOptions::stationarity_witness_reading` + `StationarityWitnessCounters` (26) + `QpCounters::witness` + `SqpCounters::witness` + `kWitnessCountersFieldCount`, `kOffsetsWitnessCounters` | option, counter group | `qp/qp_types.h`, `core/solver_counters.h` | QPC-S `d75a4d7aa` | yes / yes | **MOVE** to `detail` (O2). The option is a measurement read ("Non-enforcing: status, point and every other counter are unchanged"). The counters are all 0 unless the option is set, and they are read only by tests and by hven-bench arms. |
| B20 | `QpSolveOverrides::row_accuracy_cap`, `row_accuracy_eq_rows` (and the type itself) | struct field | `qp/qp_types.h` | row-accuracy `7e4ad8717` | yes / no | **MOVE** the whole type to `detail`. Only `detail/` and `src/` construct it (12 detail headers, 31 test files). No public entry point accepts it. It is driver-to-QP plumbing in a public header. |
| B21 | `SqpEqualityBasisReport::negligible_row` | result field | `sqp/sqp_solver_types.h` | ainf-fix `fcbce9f93` | yes / no | KEEP |
| B22a | Linear dense arm: `FactorArm {kSparse, kDense}`, `FactorizeOutcome::arm`, `FactorEvidence::dense_factor_entries`, `InertiaEvidence::numerically_singular`, `DenseSingularPolicy {kReport, kSparseFallback}`, `SymmetricFactor::Options::{dense_singular_policy, max_dense_dimension}`, `SymmetricFactor::Counters::dense_*_count` (8), `kDenseSingular`, `kDenseFallbackAnalyzeFailed`, `SymmetricFactor::factorize_equilibrated`, `retake_on_platform` (public members) | type, field, function | `linear/symmetric_factor.h` | DN-1 `a00f17ba3`, DN-1d `6639aee0c` and riders | **no / no** | KEEP (a real factor-layer capability, and tycho consumes `linear::`). Add the missing CHANGELOG entry. |
| B22b | `SymmetricFactor::Options::dense_factorization` and the engines' `linear.dense_factorization` (type `DensePolicy`) | option | `linear/`, `ipm/`, `sqp/` | DN-1 / DN-3 `f70f37543` | no / no | **RENAME** to `dense_policy` (rule O: a field holding an option enum is the enum's name). Owner may waive this under the "context word" clause; listed so it is decided, not drifted into. |
| B23 | `linear::SolveContext {kOrdinary, kDetector, kPolish, kBorderRefine, kCount}`, `kSolveContextCount`, `SolveContextScope`, `SolveTally`, `AnalysisTally` | type, enum | `linear/symmetric_factor.h` | PF-2b `a1bce3866`, PF-4 `61d43d7d6` | no / partial | **MOVE** to `detail`. These are thread-local instrumentation scopes, constructed only in `src/` and `detail/`. The enumerators name the SQP's internal solve purposes, and only the counters they feed are output. |
| B24 | `MessageKind::kInterruptSkippingPhases` and `kStopRequestedSkippingPhases` | enum value (trace `message.kind`) | `core/solver_status.h` | pre-freeze + G1 `513340af0` | no / no | **RENAME** (merge) to one `kStopSkippingPhases` with `s = callback\|token`. This is how TR-A already folded `interrupt_at_iteration` and `stop_requested_at_iteration` into `stop_at_iteration{s}`. A pre-tag v1 change. |
| B25 | Other `MessageKind` additions: `kRestorationEntered`, `kRestorationExited`, `kRestorationRefused`, `kElasticExhausted`, `kScaledConvergenceRefused`, `kStartPointClamped`, `kStopAtIteration`, `kSubproblemFailure` | enum value | ″ | TR-A/TR-B | partial / partial | KEEP |
| B26 | `IpmIterate::{factorizations, objective_bearing, recovering, rolled_back, soc, step_norm, watchdog}` | record member | `ipm/ipm_iterate.h` | TR-A / G5 | no / yes | KEEP |

### 1.3 Counter groups (each field: Appendix C)

| # | fields | struct(s) | introduced | consumers | verdict |
|---|---|---|---|---|---|
| C1 | all 14 `IpmCounters` fields | `IpmCounters` | G6 `0423a7562` (+G7, DN-1c, DN-3 entries) | 8 in bench/examples, 6 tests-only | KEEP (stable-contract candidates, §3) |
| C2 | `reject_funnel_ceiling`, `reject_f_armijo`, `reject_h_funnel`, `reject_qp_failed`, `reject_other`, `accepted_f_type`, `accepted_h_type`, `rejection_run_histogram` | `SqpCounters` | GL-0 `67df0f370` | hven-bench (`reject_*`) | KEEP (diagnostics) |
| C3 | `backend_solves_{ordinary,detector,polish,border_refine}`, `backend_solve_rhs_*` (4), `backend_solve_refine_*` (4), `backend_symbolic_analyses`, `backend_symbolic_repeats`; `symbolic_analysis_reuses` (also on `QpCounters`) | `SqpCounters`, `QpCounters` | PF-2b `a1bce3866`, PF-4 `61d43d7d6`, `a8cd3005c` | tests only | **MOVE** to the unstable diagnostics block. The names expose `linear::SolveContext`'s internal purposes (`detector`, `polish`, `border_refine`), which a user cannot interpret. |
| C4 | `qp_retry_rung_{shrink,cold,algebra,regularization}`, `qp_retry_replays`, `qp_failure_box_projections`, `trust_region_floor_exits`, `soc_qp_iteration_limits` | `SqpCounters` | RF-1 `404ed66b9`, rf1-b2 `a7cd75317` | tests only | KEEP (diagnostics) |
| C5 | `restoration_second_order_{checks, passed, limited, escapes, refuted_stops, limit_stops, factorizations, jacobian_evals}` | `SqpCounters` | ainf-fix `623aedbbf`, `55b61857c` | tests only | KEEP (diagnostics) |
| C6 | `qp_inexact_accepted_{row_gray, stationarity, complementarity, second_order, main, soc, elastic, face}`, `qp_inexact_refused_{sign, reading, curvature}` | `SqpCounters` | qp-cert-contract `a01a53032` (PR #38) | tests only | KEEP (diagnostics). "gray" is jargon (see the gray/grey note under C12). |
| C7 | `stationarity_polishes`, `stationarity_polish_adoptions`, `hessian_free_kkt_tests`, `hessian_free_certifications` | `SqpCounters` | `cc904318c`, `f851694bd` (PR #37) | tests only | KEEP |
| C8 | `dense_platform_retakes`, `dense_flagged_factorizations`, `dense_singular_refactors`, `dense_shifted_{solve_refusals,k0_fallbacks,terminations}`, `dense_solve_residual_refusals`, `dense_factorizations`, `sparse_{scaled,matched}_retakes`, `sparse_retake_refusals`, `inertia_{suspect,wrong}_verdicts`, `optimal_row_gray_exits`, `certificate_gate_refusals`, `converged_refinement_arms` | `QpCounters` + `SqpCounters` (+ IPM for 2) | DN-1/1c/1d/3, sparse-equil-v4, kopt-1x, qpc | tests only | KEEP (diagnostics). `converged_refinement_arms` goes with B18 if that option moves. |
| C9 | `QpdCounters` (17) + `SqpCounters::qpd` + `kQpdCountersFieldCount`, `kOffsetsQpdCounters`. The 14 arm counters: `repair_order_snaps`, `drop_band_repicks`, `ratio_band_ties`, `ratio_band_repicks`, `band_closing_repicks`, `band_pin_shift_admits`, `band_flag_extra_passes`, `band_closing_passes`, `band_budget_exhausted`, `exchange_band_repicks`, `exchange_leaver_residual_drops`, `perturb_activations`, `perturb_resets`, `perturb_resumes`. The three cycle-proof counters: `cycle_events`, `cycle_stops`, `point_memory_holds` | `QpdCounters`, `QpCounters` | QPD `bb3c216e7` and arms; qp-degen `85b341887` | hven-bench (`qpd`) | **REMOVE** the 14 arm counters with B17 (O2). "qpd" is a round codename. Keep the three cycle-proof counters as `QpCounters` fields and fold them as plain `SqpCounters` fields: no codename-named struct survives. |
| C10 | `StationarityWitnessCounters` (26): `witness_column_local_passes` ... `witness_exit_data_half_refusals` | (see B19) | QPC-S `d75a4d7aa` | hven-bench (`witness`) | **MOVE** with B19 |
| C11 | `TerminalCertCounters` (20) + `SqpCounters::terminal_cert` + the 20 `QpCounters::terminal_cert_*` fields | `QpCounters`, `TerminalCertCounters` | qp-terminal-cert `41d422138` (PR #36), qp-cert-contract `99cbd08e0`, `12595bf69`, `a01a53032` (PR #38) | tests only | **NEEDS OWNER (O3).** The certificate is the production walk's kOptimal contract (unlike C10), so the block stays. The question is whether it is spelled `terminal_certificate`/`TerminalCertificateCounters` under rule O, and whether it sits in the diagnostics block. |
| C12 | Walk ledger additions: `ascent_footprint_{rides, rungs, rung_reverts, ride_refusals, declines}`, `ascent_refusals`, `ascent_saddle_rides`, `dead_end_farkas_certificates`, `dead_end_uncertified_violations`, `one_step_fallbacks`†, `one_step_fallback_verdicts`†, `probe_unverified_restores`, `farkas_rounding_refusals`, `row_accuracy_polish_opens`, `dual_regularization_decreases` | `QpCounters` | footprint `a6fe68c1a`, `5042e815c`; walk `58719a3e1`, `8b20ab991`, `7e4ad8717`; `e55cecded` | tests only | KEEP (per-subproblem diagnostics). † deleted by `qp-fallback-removal`. Spelling note: `dep_grey_rereads`/`dep_grey_reread_dependent` (pre-freeze) against `*_gray_*` (post-freeze). Pick one spelling (`gray`, the post-freeze majority) in the round, if O3 brings counters under rule O. |
| C13 | `payload_ignored` (IPM and SQP) | both | G6 | tests | KEEP |
| C14 | `linear::SymmetricFactor::Counters::dense_*_count` (8) | factor layer | DN-1/1d, dense-gate `6636d7bc9` | tests | KEEP (CHANGELOG missing; see B22a) |

### 1.4 Things checked and found clean

- **Leaking `detail` types.** No public header includes `detail/` (B1 holds). The public headers name
  `detail::` in four places:
  - private members of `linear::SymmetricFactor`/`Factorization` (`detail::FactorSession`,
    `DenseSession`, `DenseShift`), which are not surface;
  - inline helpers whose names a user never spells (`pattern_hash.h`'s FNV constants,
    `candidate_point.h`'s `throw_*`, `core/stop.h`'s `stop_flag`);
  - comments (about 20 in `core/solver_counters.h`, citing `detail::k*` constants and fold functions:
    acceptable, though rule D asks for terse public comments);
  - `QpStatus`'s doc (O1).

  `QpSolution::certificate` and `QpSolution::bound_exports` live in `detail/qp/qp_problem.h:165-207`
  and are **not** reachable from any public struct. `SolveResult::engine_rows_` is private and
  friend-accessed.
- **Trailing underscores.** No public aggregate member has one. `linear::SolveTally` and the other
  classes in B23 keep `name_` on private class members, which is correct.

---

## 2. Flags, by the brief's categories

- **Counters named after internal rounds or codenames.**
  - `SqpCounters::qpd` and `QpdCounters` (C9).
  - `witness_*` (an internal reading's name, C10).
  - `terminal_cert_*` (an abbreviation, C11).
  - `backend_solve*_{detector, polish, border_refine}` (internal solve purposes, C3).
  - `witness_component_only_k4`/`_k8`/`_k16`/`_kinf` (magic scale indices).
  - `qp_inexact_accepted_row_gray`.

  The pre-freeze names `ipqp_fallback_rung_b`, `qn_kwrong_seen`, `qn_nonpd_seen` and `n_seeded` are
  equally opaque. They are in scope for O3 if the round brings counters under rule O.
  No public name contains `rf1`, `d3`, `e2`, `tu0`, `qpc` or `i17`. The codenames sit in option
  *descriptions* (`(QPD R1a)` and the like in four `qp.degeneracy_*` rows), which are generated from
  the registry strings in `detail/qp/qp_options_fields.h`, and in header comments.
- **`detail` types leaking through public structs.** None in members (§1.4). One documentation leak:
  O1.
- **Enum values whose meanings overlap.**
  - `StopReason::kRestorationWorkLimit` against `SolveStatus::kWorkLimit` (B3).
  - `MessageKind::kInterruptSkippingPhases` against `kStopRequestedSkippingPhases` (B24).
  - `StopReason::kInconsistentEqualities`, retired (B6).
  - The five restoration stop reasons (`kRestorationRefused`, `kRestorationNonFinite`,
    `kRestorationNoClaim`, `kRestorationFailed`, plus `kRestorationLocallyInfeasible`/`kRestorationStalled`)
    are distinct and documented: KEEP.
  - `QpStatus::kInexact` against `kNumericalError`: distinct (an answer is kept, with multipliers), so
    KEEP.
- **Option fields that are measurement switches.** `qp.stationarity_witness_reading` (B19),
  `qp.degeneracy_*` (B17), `qp.converged_refinement` and `qp.strict_row_certificate` (B18),
  `advanced.restoration_slack_reset` (B15b), `row_scaling_power_of_two` (B12c). The `qp_dump_*` pair is
  a debugging aid with a real user story (attach a failing QP to a bug report): KEEP in advanced.
- **Missing documentation.**
  - The options reference is generated from the registry, so every option field has a row, and a test
    keeps the file in sync. The QP-only `QpSolveOverrides` fields have no row, which is correct once
    the type is in `detail` (B20).
  - `docs/counters.md` deliberately delegates per-field meaning to the header, and its inventory table
    counts are current (446 SQP-side fields on the qp-degen head). 79 of the 161 post-freeze counter
    names never appear in counters.md, which is consistent with that rule. (That rule is
    superseded by the design note's section 8, revision 2: the field tables become the single
    source, and a generated `docs/counters-reference.md` documents every counter.)
  - `docs/counters.md` §"Per-component status" is a historical log rather than a contract. The round
    should replace it with the stability tier from O3.
  - CHANGELOG is missing entries for: the TU-0 levers (B12), `restoration_stall_factorizations` and
    `kRestorationWorkLimit` (B3, B13), the DN-1 linear-layer additions (B22a, C14), PF-2b/PF-4
    (B23, C3), the `ReturnBest` enum line (A8) and the trace v1 type list (A14; the trace change itself
    is in migration-0.2).
  - CHANGELOG structure: one `## Unreleased` section, then `## 0.2.0`, then eight more
    `## Unreleased - <round>` sections below it. The 0.2.0 entry's line "There is no migration guide"
    is stale: `docs/migration-0.2.md` exists and covers the post-freeze groups; the B1-B8 guide was
    dropped by C201. Consolidate everything into one 0.2.0 entry at the tag.

---

## 3. Counter surface: size, consumers, and the v0.2.0 contract

### 3.1 Size now

These are field counts from the X-macro tables and declarations at `4e4100ac7`, matching
`docs/counters.md`'s inventory.

| struct | fields at the freeze (`6d10c70f9`) | fields now | Δ | nested |
|---|---|---|---|---|
| `QpCounters` (per subproblem) | ~98 | 168 | +70 | `witness` (26) |
| `SsnCounters` | 18 | 18 | 0 | |
| `IpqpCounters` | 43 | 43 | 0 | |
| `QpdCounters` | (none) | 17 | +17 | |
| `StationarityWitnessCounters` | (none) | 26 | +26 | |
| `TerminalCertCounters` | (none) | 20 | +20 | |
| `SqpCounters` direct | 83 | 154 (158 words) | +71 | `ssn`, `ipqp`, `qpd`, `witness`, `terminal_cert`: 278 fields reachable from one `SqpResult::counters` |
| `IpmCounters` | (none; spread over `IpmResult`) | 14 (18 words) | +14 | |
| `linear::SymmetricFactor::Counters` | 5 | 13 | +8 | |

### 3.2 Who reads them

Method: whole-token match of each field name over `tests/` and over `bench/` + `examples/` +
`bindings/`. This is a rough measure: common words such as `factorizations` overcount the bench
column. Out-of-tree hven-bench and tycho were checked separately.

| struct | total | named in bench/examples/bindings | tests only | named nowhere |
|---|---|---|---|---|
| `SqpCounters` | 154 | 40 | 114 | 0 |
| `QpCounters` | ~170 (a regex count; the doc says 168) | 21 | 148 | 1 |
| `SsnCounters` | 18 | 16 | 2 | 0 |
| `IpqpCounters` | 43 | 43 | 0 | 0 |
| `QpdCounters` | 17 | 0 | 17 | 0 |
| `StationarityWitnessCounters` | 26 | 0 | 26 | 0 |
| `TerminalCertCounters` | 20 | 0 | 20 | 0 |
| `IpmCounters` | 14 | 8 | 6 | 0 |

- **tycho** (checkout `48038a2f`, 2026-09-02, still on the pre-B8 surface). Its own code, excluding the
  vendored `dep/hven`, reads exactly two counters: `counters.major_iters` and
  `counters.restoration_iters`.
- **hven-bench** (`a0a2de8`, 2026-12-02). Reads the trace's `qpd`, `witness` and `reject_*` keys.

All other post-freeze counters are consumed only by hven's own tests and by measurement rounds.

### 3.3 How other solvers expose statistics (documentation only)

- **IPOPT.** `Ipopt::SolveStatistics`, reached through `IpoptApplication::Statistics()`, has a dozen
  accessors: `IterationCount()`; `TotalCpuTime()`, `TotalSysTime()` and `TotalWallclockTime()`;
  `NumberOfEvaluations(obj, constr, obj_grad, constr_jac, hess)`;
  `Infeasibilities(dual_inf, constr_viol, varbounds_viol, complementarity, kkt_error)` and its scaled
  twin; `FinalObjective()` and `FinalScaledObjective()`.
  (https://www.coin-or.org/Ipopt/classIpopt_1_1SolveStatistics.html)

  Per-iteration data comes through `TNLP::intermediate_callback(mode, iter, obj_value, inf_pr, inf_du,
  mu, d_norm, regularization_size, alpha_du, alpha_pr, ls_trials, ip_data, ip_cq)`, with
  `get_curr_iterate()`/`get_curr_violations()` for the live point
  (https://www.coin-or.org/Ipopt/INTERFACES.html). Everything else about the internals goes to the
  log, not the API.
- **Knitro.** The callable library exposes about a dozen statistics getters: `KN_get_number_iters`,
  `KN_get_number_cg_iters`, `KN_get_number_FC_evals`, `KN_get_number_GA_evals`,
  `KN_get_number_H_evals`, `KN_get_number_HV_evals`, `KN_get_abs_feas_error`, `KN_get_rel_feas_error`,
  `KN_get_abs_opt_error`, `KN_get_rel_opt_error`, `KN_get_solve_time_cpu`, `KN_get_solve_time_real`
  (Knitro reference manual, "Callable library API",
  https://www.artelys.com/app/docs/knitro/3_referenceManual/callableLibraryAPI.html).
- **SNOPT.** The documented end-of-run summary (SNOPT 7 User's Guide, §8.6 "EXIT conditions", the
  summary after the EXIT/INFO lines) reports: `No. of iterations`, `No. of major iterations`,
  `Penalty parameter`, `No. of calls to funobj`/`funcon`, `No. of degenerate steps` (with percentage),
  `Max Primal infeas`, `Max Dual infeas`, `Nonlinear constraint violn`, plus the objective split. The
  API itself returns INFO, `nS` (superbasics), `nInf` and `sInf`.
  (https://web.stanford.edu/group/SOL/guides/sndoc7.pdf; documentation only, per the source firewall.)

All three promise roughly 10-15 stable statistics, and leave mechanism detail to logs that carry no
compatibility promise. hven currently exposes about 460 fields, all with equal standing.

### 3.4 Recommendation (O3)

**The stable v0.2.0 contract is small and shared by both engines.**

- `SolveResult::iterations`, `wall_seconds`, `stationarity`/`feasibility`/`complementarity`,
  `status`/`stop_reason`.
- `WorkCounters` (the five evaluation counts, plus `factorizations`), which is already shared.
- A core per engine:
  - **IPM:** the 14 `IpmCounters` fields.
  - **SQP:** about 20 fields. `major_iters`, `qp_minor_iters`, `factorizations`, `symbolic_analyses`,
    `steps_accepted`, `rejected_steps`, `soc_steps`, `restoration_entries`, `restoration_iters`,
    `elastic_activations`, `watchdog_restores`, `start_level_used`, `nonfinite_step_rollbacks`,
    `polish_ignored`, `payload_ignored`, `qn_updates`, `dense_factorizations`,
    `scaled_convergence_refusals`, `qp_failures_routed`, `evals_full`.

  This is the IPOPT/Knitro scale. The shared names follow the C295 rule (one name per counter both
  engines have).

**Everything else is declared *unstable diagnostics*.** The values are still exact and documented at
the field (the counters contract's rules are unchanged). But a name may be added, renamed or removed
in any minor release, and the JSON carries it under a `diagnostics` key.

**Two ways to implement it:**

- **(a) Struct split.** `SqpCounters { core...; SqpDiagnostics diagnostics; }` and
  `QpCounters { core...; QpDiagnostics diagnostics; }`. This is a declared layout break. It moves about
  260 test references from `counters.x` to `counters.diagnostics.x`, re-derives the trace goldens,
  and needs a hven-bench reader update. Its advantage is that it is self-enforcing.
- **(b) A stability column.** Add a `Stability` column to the X-macro tables
  (`X(name, absent, kStable|kDiagnostic)`). The JSON writer and the counters page are generated from
  that column, and the layout does not change. Cheap, but enforced only by convention.

My recommendation is (a), because it is the last cheap moment. If the owner wants the round small, then
(b) now and (a) at v0.3.

Either way, the measurement-only groups (C9's arm counters, C10) leave the public surface first, so
neither option has to carry them.

---

## 4. Proposed work list for the final API round

**Precondition.** `qp-fallback-removal` and `qp-indep` have landed. Then re-run §6 from `4e4100ac7`
and add any new names to §1.

**Order.** Decisions first (one owner batch), then the mechanical renames as one sweep, then the
design items. Every item ends with: the options reference regenerated (test-enforced), `docs/counters.md`
counts re-derived, the trace v1 freeze table and goldens re-derived where a key moves, migration-0.2
and CHANGELOG lines, and examples rebuilt. "Files" below is the count of files naming the symbol today.

| step | item | type | touches (src / include / tests / docs files) | tycho blast radius | hven-bench |
|---|---|---|---|---|---|
| 0 | Owner batch: O1-O5 | decision | (none) | (none) | (none) |
| 1 | B3: `kRestorationWorkLimit` becomes `kRestorationStalled` (and the string) | mechanical | 3 / 3 / 5 / 1 | none (tycho has no reference) | status string in the trace: re-key the classifier if it is matched |
| 2 | B6: remove `StopReason::kInconsistentEqualities`; decide the renumbering | mechanical | 4 / 2 / 7 / 2 | none | none |
| 3 | B24: merge the skipping-phases kinds into `kStopSkippingPhases{s}` | mechanical, trace pre-tag | 3 / 2 / 3 / 0 | none | message kind string |
| 4 | B9: `Sqp` prefix on `ElasticEntry`/`ElasticLadderRow` | mechanical | 3 / 3 / 5 / 0 | none | none (the JSON key `ladder` is unchanged) |
| 5 | B10, B12a, B12b, B22b option renames: `qp_dump_directory`, `ssn_levenberg_marquardt_*`, `elastic_rho_initial_headroom_rungs`, `dense_policy` | mechanical | `dense_factorization`: 12 / 13 / 40 / 3; the others about 2 / 2-3 / 6-7 / 1-3 | none (all are post-freeze fields tycho has never set) | arm definitions that set these options |
| 6 | B12c: `row_scaling_power_of_two` to the advanced tier | mechanical (registry tier) | 2 / 2 / 6 / 1 | none | arm path string (`advanced.`) |
| 7 | B20, B23: move `QpSolveOverrides` and `linear::SolveContext`/`SolveContextScope`/`SolveTally`/`AnalysisTally` to `detail` | mechanical (header move + namespace) | `QpSolveOverrides`: 6 / 12 / 31 / 2; tallies: 5 / 4 / 5 / 2 | none (tycho uses `linear::SymmetricFactor`/`FactorizeOutcome`/`InertiaEvidence`, none of these) | in-tree `bench/` only (2 files) |
| 8 | CHANGELOG/migration fill (§2) and consolidation into one 0.2.0 entry | docs | CHANGELOG, migration-0.2 | none | none |
| 9 | O2: remove the QPD arms (B17 + C9's 14 counters; fold the three cycle counters flat); move `stationarity_witness_reading` + C10, `converged_refinement` (+ `converged_refinement_arms`) and `strict_row_certificate` to a `detail` testing struct; decide `restoration_slack_reset` | design + removal | degeneracy: 2 / 7 / 16 / 5; witness: 5 / 5 / 16 / 4; converged_refinement: 3 / 7 / 18 / 5; strict: 2 / 4 / 10 / 4; `qpd`: 5 / 3 / 8 / 3 | none | **breaks the qpd/witness readers**: coordinate, or keep the testing-struct path that hven-bench arms set |
| 10 | O1: `kInexact` documentation that stands alone (or a public certificate summary) | design (small) | `core/solver_status.h` (+ optional new type) | none | none |
| 11 | O3: the counter contract (split or stability column); C11 naming; the gray/grey spelling | design, largest | `core/solver_counters.h`, `src/trace/json_lines_trace_sink.cpp`, about 260 test references under (a), `docs/counters.md` | tycho's two reads (`major_iters`, `restoration_iters`) stay in the core under either option: none | (a) moves keys under `diagnostics`: reader update |
| 12 | O4: the trace v1 key spelling pass, and the `counters` block declared outside the v1 freeze (or every post-GL-0 key added to the freeze table) | design + mechanical | `trace/trace.h`, the `json_lines`/`console` sinks, `docs/trace-schema-v1.md`, goldens | none (tycho does not read the trace) | **re-key every renamed field** |
| 13 | O5: iteration-type consolidation, or a written rationale in `solver/iteration_record.h` | design | `solver/`, `trace/`, examples 09/10 | tycho's callback port (not yet written): cheaper before it starts | none |
| 14 | Re-run this inventory against the final head; tag v0.2.0 | gate | (none) | tycho resumes on the frozen v0.2.0 surface | pin to the tag |

**Overall tycho blast radius.** Tycho has not consumed anything since 2026-09-02 and already faces the
whole 0.2 break (`hven::solvers` to `hven`, `NlpModel`/`NLPSolver` to `Nlp`/`Problem`, and so on).
Every item above lands before tycho resumes, so it costs tycho nothing beyond the port it must do
anyway. The one real external cost is hven-bench (items 1, 3, 9, 11, 12). Bundle those into one
declared reader update.

---

## 5. Notes on method and confidence

- **Name diff.** A universal-ctags dump of every non-`detail` public header at `6d10c70f9` and at
  `4e4100ac7` (kinds class, struct, enum, enumerator, member, function, prototype, variable; scope-
  qualified) gives 772 added and 260 removed qualified names. Counter fields were taken from the X()
  tables plus `QpCounters`' declarations: 148 added X entries, 0 removed, plus 70 `QpCounters`
  members.
- **Attribution.** Each name is attributed to the first commit in `6d10c70f9..origin/m8` whose diff
  changes the name's count in `include/hven` (`git log -S`). This is reliable for distinctive names.
  For short names that already existed elsewhere in the file (`kAuto`, `kNever`, `counters`,
  `history`, `solve`) the pickaxe finds an earlier, unrelated commit. Those are corrected by hand in §1,
  and the appendices keep the raw pickaxe output, marked as such.
- **PRs.** A commit's PR is the merge M among #32-#38 with the commit reachable from M but not from
  M^1. Everything else landed directly on `m8`, as allowed since 2026-12-04.
- **Not done.** No build, no runs. Counter consumer counts are token matches (§3.2 caveat). The two
  pending branches were read from their working trees, not from landed commits.

## 6. Re-running the inventory

```sh
F=6d10c70f9; H=origin/m8   # after the two pending branches land: F=4e4100ac7
git diff -M --stat $F..$H -- include/hven ':!include/hven/detail'
# ctags name diff (one tree per side, git archive into a scratch dir):
ctags --language-force=C++ --kinds-C++=+p-l --extras=-F -x \
  --_xformat='%K|%{scope}|%N|%F' -L <public-header-list>
# counter tables:
awk '/^#define HVEN_[A-Z_]*_FIELDS\(X\)/{m=$2} /^ *X\(/{print m, $0}' include/hven/core/solver_counters.h
```


## Appendix C: every post-freeze counter field

This is the raw `git log -S` attribution against `include/hven/core/solver_counters.h`. "tests files" and "bench/examples/bindings files" count the files in `tests/` and in `bench/`, `examples/` and `bindings/` that name the field as a whole word. The CHANGELOG and migration columns are hit counts. All PR values are direct to `m8` unless given as a number (see §5). For IPM fields that existed under other names elsewhere in the header, the commit shown can precede G6 (`0423a7562`); C1 is the corrected attribution.

| field | struct(s) | commit | PR | tests files | bench/examples/bindings files | CHANGELOG hits | migration-0.2 hits | subject |
|---|---|---|---|---|---|---|---|---|
| `factorizations` | IPM | 5da042122 | direct | 137 | 27 | 3 | 10 | feat(linear,sqp): DN-1c dense-arm condition check for the S |
| `inertia_corrections` | IPM | 3e609fdec | direct | 12 | 1 | 0 | 4 | feat(m8-ap5-g7): the remaining interface symmetry and one s |
| `nonfinite_step_rollbacks` | IPM | 0423a7562 | direct | 10 | 0 | 0 | 1 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `polish_ignored` | IPM | 0423a7562 | direct | 11 | 2 | 0 | 1 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `recovery_depth_histogram` | IPM | 0423a7562 | direct | 9 | 0 | 0 | 1 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `restoration_entries` | IPM | 0423a7562 | direct | 28 | 0 | 1 | 3 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `restoration_iters` | IPM | 0423a7562 | direct | 32 | 0 | 0 | 3 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `soc_steps` | IPM | 0423a7562 | direct | 24 | 9 | 0 | 2 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `start_level_used` | IPM | 3e609fdec | direct | 24 | 6 | 0 | 5 | feat(m8-ap5-g7): the remaining interface symmetry and one s |
| `symbolic_analyses` | IPM | 6639aee0c | direct | 32 | 4 | 0 | 3 | feat(linear,sqp): DN-1d dense singular handling for the SQP |
| `watchdog_activations` | IPM | 0423a7562 | direct | 10 | 8 | 0 | 2 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `dense_factorizations` | IPM+QP+SQP | f70f37543 | direct | 11 | 0 | 0 | 2 | feat(m8-dn3): DensePolicy::kAuto at both engines -- per-eng |
| `dense_solve_residual_refusals` | IPM+QP+SQP | 83c8d3774 | direct | 13 | 0 | 0 | 1 | fix(m8-dn3a): r2 per the review rulings R1-R4, R6-R9 -- two |
| `payload_ignored` | IPM+SQP | 0423a7562 | direct | 12 | 2 | 0 | 3 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| `ascent_footprint_declines` | QP | a6fe68c1a | direct | 2 | 0 | 0 | 0 | fix(walk): the footprint rule reworked to the review's bar  |
| `ascent_footprint_ride_refusals` | QP | 5042e815c | direct | 2 | 0 | 0 | 0 | fix(walk): footprint rider 2 -- the kOk regularized step dr |
| `ascent_footprint_rides` | QP | a6fe68c1a | direct | 2 | 0 | 0 | 0 | fix(walk): the footprint rule reworked to the review's bar  |
| `ascent_footprint_rung_reverts` | QP | a6fe68c1a | direct | 2 | 0 | 0 | 0 | fix(walk): the footprint rule reworked to the review's bar  |
| `ascent_footprint_rungs` | QP | a6fe68c1a | direct | 2 | 0 | 0 | 0 | fix(walk): the footprint rule reworked to the review's bar  |
| `ascent_refusals` | QP | 58719a3e1 | direct | 3 | 0 | 0 | 0 | walk: what exact face steps remove, answered -- the dead-en |
| `ascent_saddle_rides` | QP | 58719a3e1 | direct | 3 | 0 | 0 | 0 | walk: what exact face steps remove, answered -- the dead-en |
| `dead_end_farkas_certificates` | QP | 58719a3e1 | direct | 5 | 0 | 0 | 0 | walk: what exact face steps remove, answered -- the dead-en |
| `dead_end_uncertified_violations` | QP | 58719a3e1 | direct | 3 | 0 | 0 | 0 | walk: what exact face steps remove, answered -- the dead-en |
| `dual_regularization_decreases` | QP | e55cecded | direct | 3 | 0 | 0 | 1 | fix(qp): the release re-admission -- dual_mu one rung down  |
| `farkas_rounding_refusals` | QP | 8b20ab991 | direct | 5 | 0 | 1 | 0 | walk: the add site's exact Farkas certificate is read a sec |
| `one_step_fallbacks` | QP | 58719a3e1 | direct | 4 | 0 | 0 | 0 | walk: what exact face steps remove, answered -- the dead-en |
| `one_step_fallback_verdicts` | QP | 58719a3e1 | direct | 4 | 0 | 0 | 0 | walk: what exact face steps remove, answered -- the dead-en |
| `probe_unverified_restores` | QP | 58719a3e1 | direct | 3 | 0 | 0 | 0 | walk: what exact face steps remove, answered -- the dead-en |
| `row_accuracy_polish_opens` | QP | 7e4ad8717 | direct | 3 | 0 | 1 | 0 | qp+sqp: the row-accuracy cap -- under converged_refinement  |
| `witness` | QP | d75a4d7aa | direct | 33 | 2 | 8 | 7 | feat(counters): StationarityWitnessCounters scaffolding and |
| `drop_band_repicks` | QPD+QP | 008f18236 | direct | 4 | 0 | 0 | 0 | feat(qp): QPD R1b -- angle band in the drop rule |
| `exchange_band_repicks` | QPD+QP | 95a1e2214 | direct | 4 | 0 | 0 | 0 | feat(qp): QPD R1c -- exchange band keeping sigma_min, chang |
| `exchange_leaver_residual_drops` | QPD+QP | 95a1e2214 | direct | 4 | 0 | 0 | 0 | feat(qp): QPD R1c -- exchange band keeping sigma_min, chang |
| `perturb_activations` | QPD+QP | 59b8585ea | direct | 6 | 0 | 0 | 0 | feat(qp): QPD-P -- lazy index-keyed data perturbation (expe |
| `perturb_resets` | QPD+QP | 59b8585ea | direct | 5 | 0 | 0 | 0 | feat(qp): QPD-P -- lazy index-keyed data perturbation (expe |
| `perturb_resumes` | QPD+QP | 59b8585ea | direct | 4 | 0 | 0 | 0 | feat(qp): QPD-P -- lazy index-keyed data perturbation (expe |
| `point_memory_holds` | QPD+QP | 85b341887 | #37 | 7 | 0 | 1 | 0 | qp: the walk's cycle-proof memory (qp-degen D1) |
| `ratio_band_repicks` | QPD+QP | ac0769db9 | direct | 4 | 0 | 0 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with |
| `ratio_band_ties` | QPD+QP | ac0769db9 | direct | 4 | 0 | 0 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with |
| `repair_order_snaps` | QPD+QP | ce4287945 | direct | 4 | 0 | 0 | 0 | feat(qp): QPD R1d -- fixed key on the temporary-vertex repa |
| `band_budget_exhausted` | QP+QPD | ac0769db9 | direct | 5 | 0 | 0 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with |
| `band_closing_passes` | QP+QPD | ac0769db9 | direct | 5 | 0 | 0 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with |
| `band_closing_repicks` | QP+QPD | ac0769db9 | direct | 6 | 0 | 0 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with |
| `band_flag_extra_passes` | QP+QPD | ac0769db9 | direct | 5 | 0 | 0 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with |
| `band_pin_shift_admits` | QP+QPD | ac0769db9 | direct | 3 | 0 | 0 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with |
| `cycle_events` | QP+QPD | 85b341887 | #37 | 7 | 0 | 1 | 0 | qp: the walk's cycle-proof memory (qp-degen D1) |
| `cycle_stops` | QP+QPD | 85b341887 | #37 | 6 | 0 | 1 | 0 | qp: the walk's cycle-proof memory (qp-degen D1) |
| `certificate_gate_refusals` | QP+SQP | 70e0c9a4c | direct | 9 | 1 | 0 | 2 | feat(qpc): converged refinement at the release re-admission |
| `converged_refinement_arms` | QP+SQP | 70e0c9a4c | direct | 6 | 1 | 0 | 1 | feat(qpc): converged refinement at the release re-admission |
| `dense_flagged_factorizations` | QP+SQP | 6639aee0c | direct | 9 | 0 | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP |
| `dense_platform_retakes` | QP+SQP | 9c6059593 | direct | 9 | 0 | 0 | 0 | fix(m8-dn1): the DN-1d riders (C286/C287) -- dense_conditio |
| `dense_shifted_k0_fallbacks` | QP+SQP | ac665e4d0 | direct | 6 | 0 | 0 | 0 | feat(sqp,linear): DN-1d review riders (C283) -- shifted ans |
| `dense_shifted_solve_refusals` | QP+SQP | d10be2f53 | direct | 8 | 0 | 0 | 0 | feat(linear,sqp): DN-1d response as settled by C282 -- equi |
| `dense_shifted_terminations` | QP+SQP | 79afc9211 | direct | 6 | 0 | 0 | 0 | fix(m8): DN-1d r3 (C285) -- a refused shifted answer at an  |
| `dense_singular_refactors` | QP+SQP | 6639aee0c | direct | 9 | 0 | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP |
| `inertia_suspect_verdicts` | QP+SQP | a00f17ba3 | direct | 6 | 0 | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1 |
| `inertia_wrong_verdicts` | QP+SQP | a00f17ba3 | direct | 6 | 0 | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1 |
| `optimal_row_gray_exits` | QP+SQP | f27d07f67 | direct | 9 | 0 | 0 | 2 | fix(m8-kopt-1x): the QP walk's kOptimal promises every equa |
| `sparse_matched_retakes` | QP+SQP | bf978d351 | direct | 8 | 0 | 0 | 1 | feat(m8-sparse-equil-v4): the platform-solve response of th |
| `sparse_retake_refusals` | QP+SQP | bf978d351 | direct | 6 | 0 | 0 | 2 | feat(m8-sparse-equil-v4): the platform-solve response of th |
| `sparse_scaled_retakes` | QP+SQP | bf978d351 | direct | 8 | 0 | 0 | 1 | feat(m8-sparse-equil-v4): the platform-solve response of th |
| `symbolic_analysis_reuses` | QP+SQP | a8cd3005c | direct | 6 | 0 | 1 | 1 | perf(kkt): retain analyzed sessions per KktFactor and refac |
| `terminal_cert_bound` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_bound_exports` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 3 | 0 | 0 | 0 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_cap` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_complementarity` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_gray_returns` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 2 | 0 | 0 | 0 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_inertia_reread_flips` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 4 | 0 | 0 | 0 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_inertia_rereads` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 4 | 0 | 0 | 0 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_inexact` | QP+TERMINAL_CERT | a01a53032 | #38 | 4 | 0 | 1 | 1 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `terminal_cert_reads` | QP+TERMINAL_CERT | 41d422138 | #36 | 6 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_refusals` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 4 | 0 | 0 | 1 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_releases` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 3 | 0 | 0 | 0 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_reprices` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_resolve_adoptions` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 6 | 0 | 0 | 0 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_resolves` | QP+TERMINAL_CERT | 99cbd08e0 | #38 | 4 | 0 | 0 | 0 | feat(qp): enforce the walk's terminal certificate (stage B, |
| `terminal_cert_row_gray` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_row_structural` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_second_order` | QP+TERMINAL_CERT | 41d422138 | #36 | 3 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_sign` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_stationarity` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `terminal_cert_weakly_active` | QP+TERMINAL_CERT | 41d422138 | #36 | 4 | 0 | 0 | 0 | feat(qp): the walk's terminal optimality certificate, as a  |
| `accepted_f_type` | SQP | 67df0f370 | direct | 5 | 0 | 0 | 2 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `accepted_h_type` | SQP | 67df0f370 | direct | 5 | 0 | 0 | 2 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `backend_solve_refine_border_refine` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solve_refine_detector` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solve_refine_ordinary` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solve_refine_polish` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solve_rhs_border_refine` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solve_rhs_detector` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solve_rhs_ordinary` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solve_rhs_polish` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solves_border_refine` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solves_detector` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solves_ordinary` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_solves_polish` | SQP | a1bce3866 | direct | 5 | 1 | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b |
| `backend_symbolic_analyses` | SQP | 61d43d7d6 | direct | 5 | 0 | 1 | 2 | perf(walk): batch the Schur border stack's K0 solves; count |
| `backend_symbolic_repeats` | SQP | 61d43d7d6 | direct | 5 | 0 | 1 | 4 | perf(walk): batch the Schur border stack's K0 solves; count |
| `hessian_free_certifications` | SQP | f851694bd | #37 | 5 | 0 | 1 | 0 | sqp/qp: first-order test without second derivatives at a no |
| `hessian_free_kkt_tests` | SQP | f851694bd | #37 | 5 | 0 | 1 | 0 | sqp/qp: first-order test without second derivatives at a no |
| `qp_failure_box_projections` | SQP | 404ed66b9 | direct | 5 | 0 | 0 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, r |
| `qp_inexact_accepted_complementarity` | SQP | a01a53032 | #38 | 5 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_accepted_elastic` | SQP | a01a53032 | #38 | 5 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_accepted_face` | SQP | a01a53032 | #38 | 5 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_accepted_main` | SQP | a01a53032 | #38 | 5 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_accepted_row_gray` | SQP | a01a53032 | #38 | 5 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_accepted_second_order` | SQP | a01a53032 | #38 | 4 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_accepted_soc` | SQP | a01a53032 | #38 | 5 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_accepted_stationarity` | SQP | a01a53032 | #38 | 4 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_refused_curvature` | SQP | a01a53032 | #38 | 4 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_refused_reading` | SQP | a01a53032 | #38 | 5 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_inexact_refused_sign` | SQP | a01a53032 | #38 | 6 | 0 | 0 | 0 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one a |
| `qp_retry_replays` | SQP | 404ed66b9 | direct | 6 | 0 | 0 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, r |
| `qp_retry_rung_algebra` | SQP | 404ed66b9 | direct | 6 | 0 | 0 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, r |
| `qp_retry_rung_cold` | SQP | 404ed66b9 | direct | 6 | 0 | 0 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, r |
| `qp_retry_rung_regularization` | SQP | 404ed66b9 | direct | 6 | 0 | 0 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, r |
| `qp_retry_rung_shrink` | SQP | 404ed66b9 | direct | 6 | 0 | 0 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, r |
| `reject_f_armijo` | SQP | 67df0f370 | direct | 6 | 0 | 0 | 2 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `reject_funnel_ceiling` | SQP | 67df0f370 | direct | 6 | 0 | 0 | 2 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `reject_h_funnel` | SQP | 67df0f370 | direct | 6 | 0 | 0 | 2 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `rejection_run_histogram` | SQP | 67df0f370 | direct | 6 | 0 | 0 | 3 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `reject_other` | SQP | 67df0f370 | direct | 6 | 0 | 0 | 3 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `reject_qp_failed` | SQP | 67df0f370 | direct | 6 | 0 | 0 | 2 | feat(m8-gl0): globalization diagnostics -- SQP rejections b |
| `restoration_second_order_checks` | SQP | 623aedbbf | direct | 5 | 0 | 0 | 0 | feat(sqp): a restoration certificate of local infeasibility |
| `restoration_second_order_escapes` | SQP | 623aedbbf | direct | 4 | 0 | 0 | 0 | feat(sqp): a restoration certificate of local infeasibility |
| `restoration_second_order_factorizations` | SQP | 623aedbbf | direct | 5 | 0 | 0 | 0 | feat(sqp): a restoration certificate of local infeasibility |
| `restoration_second_order_jacobian_evals` | SQP | 55b61857c | direct | 5 | 0 | 0 | 0 | fix(sqp): the restoration certificate's second-order check, |
| `restoration_second_order_limited` | SQP | 55b61857c | direct | 5 | 0 | 0 | 0 | fix(sqp): the restoration certificate's second-order check, |
| `restoration_second_order_limit_stops` | SQP | 55b61857c | direct | 5 | 0 | 0 | 0 | fix(sqp): the restoration certificate's second-order check, |
| `restoration_second_order_passed` | SQP | 55b61857c | direct | 5 | 0 | 0 | 0 | fix(sqp): the restoration certificate's second-order check, |
| `restoration_second_order_refuted_stops` | SQP | 55b61857c | direct | 5 | 0 | 0 | 0 | fix(sqp): the restoration certificate's second-order check, |
| `soc_qp_iteration_limits` | SQP | a7cd75317 | direct | 4 | 0 | 0 | 1 | feat(rf1-b2): a bounded restoration phase that hands back i |
| `stationarity_polish_adoptions` | SQP | cc904318c | direct | 5 | 0 | 2 | 1 | fix(sqp): the stationarity guard reads each component alone |
| `stationarity_polishes` | SQP | cc904318c | direct | 5 | 0 | 2 | 0 | fix(sqp): the stationarity guard reads each component alone |
| `trust_region_floor_exits` | SQP | 404ed66b9 | direct | 5 | 0 | 0 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, r |
| `witness_bound_sign_flips` | WITNESS | d75a4d7aa | direct | 4 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_clean_passes` | WITNESS | d75a4d7aa | direct | 4 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_column_local_passes` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_component_only_k16` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_component_only_k4` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_component_only_k8` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_component_only_kinf` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_contract_errors` | WITNESS | d75a4d7aa | direct | 7 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_data_half_refusals` | WITNESS | d75a4d7aa | direct | 4 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_exact_passes` | WITNESS | d75a4d7aa | direct | 7 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_exit_data_half_refusals` | WITNESS | d75a4d7aa | direct | 8 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_factorizations` | WITNESS | d75a4d7aa | direct | 3 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_factorization_work` | WITNESS | d75a4d7aa | direct | 2 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_floor_passes` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_magnitude_dependent_passes` | WITNESS | d75a4d7aa | direct | 2 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_numerical_skips` | WITNESS | d75a4d7aa | direct | 7 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_reads` | WITNESS | d75a4d7aa | direct | 7 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_refusals` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_rounding_excused_passes` | WITNESS | d75a4d7aa | direct | 2 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_rowless_refusals` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_scale_floor_binds` | WITNESS | d75a4d7aa | direct | 3 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_scale_relative_sign_refusals` | WITNESS | d75a4d7aa | direct | 3 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_scale_relative_stationarity_refusals` | WITNESS | d75a4d7aa | direct | 4 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_scale_relative_witnessed` | WITNESS | d75a4d7aa | direct | 3 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_sign_refusals` | WITNESS | d75a4d7aa | direct | 4 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |
| `witness_size_skips` | WITNESS | d75a4d7aa | direct | 6 | 0 | 0 | 0 | feat(counters): StationarityWitnessCounters scaffolding and |

## Appendix T: every other added public name (types, enumerators, functions, option, result and linear fields)

This is the raw pickaxe attribution over `include/hven` minus `detail`, and the same caveat applies. Rows marked "(pre-freeze, renamed)" existed at the freeze under the per-engine enums (`IpmStopReason`, `SqpStopReason`, `IpmMessageKind`) that G1 and TR-A unified. Enumerators with short, common names (`ConsoleColor::*`, `ReturnBest::kNever`, `QpDumpPolicy::kAll`/`kOff`, `linear::SolveContext::kCount`, `IpmResult::counters`, `IpmResult::history`, `SolveBudget::stop`, the two `solve` overloads) are attributed in §1, not here. The trace and iteration record members (A14, O4, O5) are listed after the table.

| kind | scope | name | commit | PR | CHANGELOG hits | migration-0.2 hits | subject (pickaxe) |
|---|---|---|---|---|---|---|---|
| class | `linear` | `AnalysisTally` | 61d43d7d6 | direct | 0 | 1 | perf(walk): batch the Schur border stack's K0 solves; count  |
| class | `linear` | `SolveContextScope` | a1bce3866 | direct | 0 | 1 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| class | `linear` | `SolveTally` | a1bce3866 | direct | 0 | 1 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| class | `hven` | `StopSource` | 58c5ea00b | direct | 1 | 2 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| class | `hven` | `StopToken` | 58c5ea00b | direct | 1 | 3 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enum | `hven` | `ConsoleColor` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enum | `hven` | `ElasticEntry` | 997316631 | direct | 0 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| enumerator | `CallbackAction` | `kStopReturnBest` | 29399d15d | direct | 0 | 8 | feat(m8-ap5-g3): best-so-far -- IterationSnapshot, snapshot( |
| enumerator | `ConsoleColor` | `kAlways` | a00f17ba3 | direct | 2 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| enumerator | `ConsoleColor` | `kAuto` | a00f17ba3 | direct | 2 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| enumerator | `ConsoleColor` | `kNever` | a00f17ba3 | direct | 0 | 3 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| enumerator | `ElasticEntry` | `kIpqpFallback` | 997316631 | direct | 0 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| enumerator | `ElasticEntry` | `kRefusedCertificate` | 997316631 | direct | 0 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| enumerator | `ElasticEntry` | `kVerifiedInfeasible` | 997316631 | direct | 0 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| enumerator | `ElasticEntry` | `kWorkingSetTermination` | 997316631 | direct | 0 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| enumerator | `IterationPayload` | `kBoundMultipliers` | d4c73489a | direct | 0 | 2 | feat(m8-ap5-g5): the widened callback payload -- IterationPa |
| enumerator | `IterationPayload` | `kConstraints` | d4c73489a | direct | 0 | 4 | feat(m8-ap5-g5): the widened callback payload -- IterationPa |
| enumerator | `IterationTier` | `kBarrier` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `IterationTier` | `kElastic` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `IterationTier` | `kIpqp` | eaf0822fd | direct | 0 | 0 | feat(m8-ap5-g4): intra-iteration safe points -- the IPM ladd |
| enumerator | `IterationTier` | `kRestoration` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `IterationTier` | `kSsn` | eaf0822fd | direct | 0 | 0 | feat(m8-ap5-g4): intra-iteration safe points -- the IPM ladd |
| enumerator | `IterationTier` | `kWalk` | eaf0822fd | direct | 0 | 0 | feat(m8-ap5-g4): intra-iteration safe points -- the IPM ladd |
| enumerator | `linear::DenseSingularPolicy` | `kReport` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| enumerator | `linear::DenseSingularPolicy` | `kSparseFallback` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| enumerator | `linear::FactorArm` | `kDense` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| enumerator | `linear::FactorArm` | `kSparse` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| enumerator | `linear::SolveContext` | `kBorderRefine` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| enumerator | `linear::SolveContext` | `kCount` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `linear::SolveContext` | `kDetector` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| enumerator | `linear::SolveContext` | `kOrdinary` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| enumerator | `linear::SolveContext` | `kPolish` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| enumerator | `MessageKind` | `kElasticExhausted` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kFactorizationHardError` | (pre-freeze, renamed) |  | 0 | 0 |  |
| enumerator | `MessageKind` | `kFeasibilityStall` | (pre-freeze, renamed) |  | 0 | 0 |  |
| enumerator | `MessageKind` | `kInconsistentEqualities` | 45a94fefe | direct | 3 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kInertiaExhausted` | (pre-freeze, renamed) |  | 0 | 0 |  |
| enumerator | `MessageKind` | `kInterruptSkippingPhases` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kPhaseDiverged` | (pre-freeze, renamed) |  | 0 | 0 |  |
| enumerator | `MessageKind` | `kRankDeficiency` | (pre-freeze, renamed) |  | 0 | 0 |  |
| enumerator | `MessageKind` | `kRestorationEntered` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kRestorationExited` | 45a94fefe | direct | 0 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kRestorationRefused` | 45a94fefe | direct | 0 | 2 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kRestorationSecondOrder` | 623aedbbf | direct | 1 | 0 | feat(sqp): a restoration certificate of local infeasibility  |
| enumerator | `MessageKind` | `kScaledConvergenceRefused` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kSolverInitialized` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kStartPointClamped` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kStopAtIteration` | 45a94fefe | direct | 0 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageKind` | `kStopRequestedSkippingPhases` | 513340af0 | direct | 0 | 0 | fix(m8-ap5-g1): token-stop console kinds, the G1 baseline fr |
| enumerator | `MessageKind` | `kSubproblemFailure` | 45a94fefe | direct | 1 | 3 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageSeverity` | `kNotice` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `MessageSeverity` | `kWarning` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `OptionTier` | `kAdvanced` | efbcfc43c | direct | 0 | 1 | feat(options): public option metadata and the generated opti |
| enumerator | `OptionTier` | `kUser` | efbcfc43c | direct | 0 | 1 | feat(options): public option metadata and the generated opti |
| enumerator | `QpDumpPolicy` | `kAll` | d4c73489a | direct | 0 | 2 | feat(m8-ap5-g5): the widened callback payload -- IterationPa |
| enumerator | `QpDumpPolicy` | `kFailed` | 997316631 | direct | 0 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| enumerator | `QpDumpPolicy` | `kOff` | 0423a7562 | direct | 1 | 0 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| enumerator | `QpStatus` | `kInexact` | a01a53032 | #38 | 8 | 3 | feat(qp,sqp): QpStatus::kInexact and the SQP driver's one ac |
| enumerator | `ReturnBest` | `kNever` | a00f17ba3 | direct | 0 | 3 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| enumerator | `ReturnBest` | `kOnAnyNonOptimal` | 1f912287c | direct | 0 | 4 | feat(m8-ap5-grb): one CommonOptions::return_best (kNever/kOn |
| enumerator | `ReturnBest` | `kOnLimit` | 1f912287c | direct | 0 | 4 | feat(m8-ap5-grb): one CommonOptions::return_best (kNever/kOn |
| enumerator | `SecondOrderCheckState` | `kLimited` | 55b61857c | direct | 0 | 0 | fix(sqp): the restoration certificate's second-order check,  |
| enumerator | `SecondOrderCheckState` | `kNotRun` | 55b61857c | direct | 0 | 0 | fix(sqp): the restoration certificate's second-order check,  |
| enumerator | `SecondOrderCheckState` | `kPassed` | 55b61857c | direct | 0 | 0 | fix(sqp): the restoration certificate's second-order check,  |
| enumerator | `SecondOrderCheckState` | `kRefuted` | 55b61857c | direct | 0 | 0 | fix(sqp): the restoration certificate's second-order check,  |
| enumerator | `SqpTrustRegionGrowth` | `kAnyAccepted` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| enumerator | `SqpTrustRegionGrowth` | `kRatio` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| enumerator | `SqpTrustRegionGrowth` | `kRatioOrFeasibilityStep` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| enumerator | `StopReason` | `kCallbackStop` | 58c5ea00b | direct | 1 | 4 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enumerator | `StopReason` | `kCallerStationarityStalled` | cc904318c | direct | 1 | 0 | fix(sqp): the stationarity guard reads each component alone; |
| enumerator | `StopReason` | `kEvaluationFailure` | (pre-freeze, renamed) |  | 0 | 1 |  |
| enumerator | `StopReason` | `kException` | 58c5ea00b | direct | 0 | 2 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enumerator | `StopReason` | `kInconsistentEqualities` | 45a94fefe | direct | 3 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `StopReason` | `kNone` | 58c5ea00b | direct | 2 | 6 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enumerator | `StopReason` | `kNonFiniteIterate` | 58c5ea00b | direct | 0 | 1 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enumerator | `StopReason` | `kNonFiniteStart` | 58c5ea00b | direct | 0 | 1 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enumerator | `StopReason` | `kRestorationFailed` | (pre-freeze, renamed) |  | 0 | 2 |  |
| enumerator | `StopReason` | `kRestorationLocallyInfeasible` | 45a94fefe | direct | 0 | 4 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `StopReason` | `kRestorationNoClaim` | (pre-freeze, renamed) |  | 0 | 2 |  |
| enumerator | `StopReason` | `kRestorationNonFinite` | (pre-freeze, renamed) |  | 0 | 1 |  |
| enumerator | `StopReason` | `kRestorationRefused` | 45a94fefe | direct | 0 | 2 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `StopReason` | `kRestorationSecondOrderRefuted` | 55b61857c | direct | 1 | 0 | fix(sqp): the restoration certificate's second-order check,  |
| enumerator | `StopReason` | `kRestorationWorkLimit` | a7cd75317 | direct | 0 | 0 | feat(rf1-b2): a bounded restoration phase that hands back it |
| enumerator | `StopReason` | `kStageStalled` | (pre-freeze, renamed) |  | 0 | 3 |  |
| enumerator | `StopReason` | `kStopRequested` | 58c5ea00b | direct | 1 | 5 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enumerator | `StopReason` | `kSubproblemFailure` | 45a94fefe | direct | 1 | 3 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `StopReason` | `kSubproblemIterationLimit` | 5ba2828ea | direct | 1 | 1 | sqp(rf1-c): honest failure-exit labels -- SqpOptions::termin |
| enumerator | `StopReason` | `kTrustRegionFloor` | 404ed66b9 | direct | 1 | 0 | feat(rf1-a): the SQP retry ladder, stagnation projection, ro |
| enumerator | `TraceEngine` | `kIpm` | eaf0822fd | direct | 0 | 0 | feat(m8-ap5-g4): intra-iteration safe points -- the IPM ladd |
| enumerator | `TraceEngine` | `kSqp` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enumerator | `Verbosity` | `kDetail` | 45a94fefe | direct | 0 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enum | `hven` | `IterationTier` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enum | `linear` | `DenseSingularPolicy` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| enum | `linear` | `FactorArm` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| enum | `linear` | `SolveContext` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| enum | `hven` | `MessageKind` | 45a94fefe | direct | 1 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enum | `hven` | `MessageSeverity` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| enum | `hven` | `OptionTier` | efbcfc43c | direct | 0 | 1 | feat(options): public option metadata and the generated opti |
| enum | `hven` | `QpDumpPolicy` | 997316631 | direct | 1 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| enum | `hven` | `ReturnBest` | 29399d15d | direct | 0 | 3 | feat(m8-ap5-g3): best-so-far -- IterationSnapshot, snapshot( |
| enum | `hven` | `SecondOrderCheckState` | 55b61857c | direct | 1 | 0 | fix(sqp): the restoration certificate's second-order check,  |
| enum | `hven` | `SqpTrustRegionGrowth` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| enum | `hven` | `StopReason` | 58c5ea00b | direct | 6 | 14 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| enum | `hven` | `TraceEngine` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| function | `hven` | `default_message_severity` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| function | `detail` | `stop_flag` | eaf0822fd | direct | 0 | 0 | feat(m8-ap5-g4): intra-iteration safe points -- the IPM ladd |
| function | `IpmSolver` | `solve` | e55cecded | direct | 32 | 81 | fix(qp): the release re-admission -- dual_mu one rung down w |
| function | `hven` | `last_ran_phase` | 0423a7562 | direct | 0 | 9 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| function | `linear::AnalysisTally` | `analyses` | 6639aee0c | direct | 2 | 4 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| function | `linear::AnalysisTally` | `repeats` | 61d43d7d6 | direct | 0 | 1 | perf(walk): batch the Schur border stack's K0 solves; count  |
| function | `linear::SolveTally` | `refinement_steps` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| function | `linear::SolveTally` | `rhs_columns` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| function | `linear::SolveTally` | `solves` | a00f17ba3 | direct | 6 | 6 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| function | `SqpSolver` | `solve` | e55cecded | direct | 32 | 81 | fix(qp): the release re-admission -- dual_mu one rung down w |
| function | `StopSource` | `request_stop` | 58c5ea00b | direct | 0 | 1 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| function | `StopSource` | `stop_requested` | 58c5ea00b | direct | 0 | 1 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| function | `StopSource` | `StopSource` | 58c5ea00b | direct | 1 | 2 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| function | `StopSource` | `token` | 58c5ea00b | direct | 4 | 31 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| function | `StopToken` | `stop_possible` | 58c5ea00b | direct | 0 | 0 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| function | `StopToken` | `stop_requested` | 58c5ea00b | direct | 0 | 1 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| function | `StopToken` | `StopToken` | 58c5ea00b | direct | 1 | 3 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| struct | `hven` | `DeclaredDiagnosticsTrace` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| struct | `hven` | `ElasticLadderRow` | 997316631 | direct | 0 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| struct | `hven` | `IpmCounters` | 0423a7562 | direct | 0 | 8 | feat(m8-ap5-g6): IpmCounters and the regrouped IpmResult |
| struct | `hven` | `IpmIterationInfo` | d4c73489a | direct | 0 | 3 | feat(m8-ap5-g5): the widened callback payload -- IterationPa |
| struct | `hven` | `IpmSolveBeginInfo` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| struct | `hven` | `IpmSolveEndInfo` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| struct | `hven` | `IterationRecord` | 45a94fefe | direct | 2 | 3 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| struct | `hven` | `IterationSnapshot` | 29399d15d | direct | 0 | 12 | feat(m8-ap5-g3): best-so-far -- IterationSnapshot, snapshot( |
| struct | `hven` | `OptionInfo` | efbcfc43c | direct | 0 | 1 | feat(options): public option metadata and the generated opti |
| struct | `hven` | `QpdCounters` | bb3c216e7 | direct | 1 | 1 | feat(counters): DECLARED BREAK -- SqpCounters::qpd nests the |
| struct | `hven` | `SqpIterationInfo` | d4c73489a | direct | 0 | 4 | feat(m8-ap5-g5): the widened callback payload -- IterationPa |
| struct | `hven` | `SqpSolveBeginInfo` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| struct | `hven` | `SqpSolveEndInfo` | 45a94fefe | direct | 0 | 0 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| struct | `hven` | `SqpTerminationOptions` | 5ba2828ea | direct | 0 | 1 | sqp(rf1-c): honest failure-exit labels -- SqpOptions::termin |
| struct | `hven` | `SqpTiming` | 3e609fdec | direct | 1 | 1 | feat(m8-ap5-g7): the remaining interface symmetry and one st |
| struct | `hven` | `StationarityWitnessCounters` | d75a4d7aa | direct | 1 | 1 | feat(counters): StationarityWitnessCounters scaffolding and  |
| struct | `hven` | `TerminalCertCounters` | 12595bf69 | #38 | 0 | 2 | feat(counters): DECLARED BREAK -- SqpCounters::terminal_cert |
| variable | `hven` | `kDefaultIterationPayload` | d4c73489a | direct | 0 | 1 | feat(m8-ap5-g5): the widened callback payload -- IterationPa |
| variable | `linear` | `kDenseFallbackAnalyzeFailed` | 53a3b9e87 | direct | 0 | 0 | fix(linear): DN-1 review C270 findings 1, 2, 3, 5, 7, 8 and  |
| variable | `linear` | `kDenseSingular` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| variable | `linear` | `kSolveContextCount` | a1bce3866 | direct | 0 | 0 | feat(counters): per-component backend solve tally (M8 PF-2b) |
| member | `CommonOptions` | `return_best` | 1f912287c | direct | 0 | 7 | feat(m8-ap5-grb): one CommonOptions::return_best (kNever/kOn |
| member | `IpmConvergence` | `complementarity` | 29399d15d | direct | 7 | 7 | feat(m8-ap5-g3): best-so-far -- IterationSnapshot, snapshot( |
| member | `IpmConvergence` | `feasibility` | 632ba77cc | direct | 7 | 16 | fix(ipm): a factorization that left no numerics on a numeric |
| member | `IpmConvergence` | `stationarity` | 29399d15d | direct | 16 | 13 | feat(m8-ap5-g3): best-so-far -- IterationSnapshot, snapshot( |
| member | `IpmResult` | `counters` | 6639aee0c | direct | 18 | 41 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `IpmResult` | `history` | 58c5ea00b | direct | 4 | 9 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| member | `IpmTerminationOptions` | `acceptable_complementarity_tol` | 3e609fdec | direct | 0 | 2 | feat(m8-ap5-g7): the remaining interface symmetry and one st |
| member | `IpmTerminationOptions` | `acceptable_stationarity_tol` | 3e609fdec | direct | 1 | 2 | feat(m8-ap5-g7): the remaining interface symmetry and one st |
| member | `IpmTerminationOptions` | `divergence_complementarity_tol` | 3e609fdec | direct | 0 | 1 | feat(m8-ap5-g7): the remaining interface symmetry and one st |
| member | `IpmTerminationOptions` | `divergence_stationarity_tol` | 3e609fdec | direct | 0 | 1 | feat(m8-ap5-g7): the remaining interface symmetry and one st |
| member | `linear::FactorEvidence` | `dense_factor_entries` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| member | `linear::FactorizeOutcome` | `arm` | 7a95a612d | direct | 6 | 3 | PF-1 review riders: terse contract text for the release re-a |
| member | `linear::InertiaEvidence` | `numerically_singular` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `linear::SymmetricFactor::Counters` | `dense_condition_estimate_count` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `linear::SymmetricFactor::Counters` | `dense_equilibrated_estimate_count` | 6636d7bc9 | direct | 0 | 0 | fix(m8-dense-gate): the dense detector judges the equilibrat |
| member | `linear::SymmetricFactor::Counters` | `dense_factorize_count` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| member | `linear::SymmetricFactor::Counters` | `dense_fallback_count` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| member | `linear::SymmetricFactor::Counters` | `dense_flagged_count` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `linear::SymmetricFactor::Counters` | `dense_retake_count` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `linear::SymmetricFactor::Counters` | `dense_shift_refactor_count` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `linear::SymmetricFactor::Counters` | `dense_singular_count` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `linear::SymmetricFactor::Options` | `dense_factorization` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| member | `linear::SymmetricFactor::Options` | `dense_singular_policy` | 6639aee0c | direct | 0 | 0 | feat(linear,sqp): DN-1d dense singular handling for the SQP, |
| member | `linear::SymmetricFactor::Options` | `max_dense_dimension` | a00f17ba3 | direct | 0 | 0 | feat(linear): the dense arm behind SymmetricFactor (M8 DN-1) |
| member | `QpOptions` | `converged_refinement` | 70e0c9a4c | direct | 3 | 0 | feat(qpc): converged refinement at the release re-admission; |
| member | `QpOptions` | `degeneracy_drop_band` | 008f18236 | direct | 1 | 0 | feat(qp): QPD R1b -- angle band in the drop rule |
| member | `QpOptions` | `degeneracy_exchange_band` | 95a1e2214 | direct | 1 | 0 | feat(qp): QPD R1c -- exchange band keeping sigma_min, changi |
| member | `QpOptions` | `degeneracy_perturbation` | 59b8585ea | direct | 1 | 0 | feat(qp): QPD-P -- lazy index-keyed data perturbation (exper |
| member | `QpOptions` | `degeneracy_ratio_band` | ac0769db9 | direct | 2 | 0 | feat(qp): QPD R1a -- two-pass largest-pivot ratio test with  |
| member | `QpOptions` | `degeneracy_repair_key` | ce4287945 | direct | 1 | 0 | feat(qp): QPD R1d -- fixed key on the temporary-vertex repai |
| member | `QpOptions` | `stationarity_witness_reading` | d75a4d7aa | direct | 2 | 2 | feat(counters): StationarityWitnessCounters scaffolding and  |
| member | `QpOptions` | `strict_row_certificate` | 83d1de066 | direct | 1 | 0 | walk: exact face steps (converged_refinement) and the strict |
| member | `QpSolveOverrides` | `row_accuracy_cap` | 7e4ad8717 | direct | 1 | 0 | qp+sqp: the row-accuracy cap -- under converged_refinement t |
| member | `QpSolveOverrides` | `row_accuracy_eq_rows` | 7e4ad8717 | direct | 1 | 0 | qp+sqp: the row-accuracy cap -- under converged_refinement t |
| member | `SolveBudget` | `stop` | 632ba77cc | direct | 16 | 53 | fix(ipm): a factorization that left no numerics on a numeric |
| member | `SolveResult` | `best_iterate` | 29399d15d | direct | 0 | 18 | feat(m8-ap5-g3): best-so-far -- IterationSnapshot, snapshot( |
| member | `SolveResult` | `infeasibility_second_order` | 55b61857c | direct | 1 | 0 | fix(sqp): the restoration certificate's second-order check,  |
| member | `SolveResult` | `returned_pre_restoration_point` | 3d6932485 | direct | 0 | 5 | fix(m8-ap5-g2): C346 riders -- stop-in-recovery keyed on the |
| member | `SolveResult` | `stop_reason` | 58c5ea00b | direct | 3 | 10 | feat(m8-ap5-g1): the stop token and one StopReason (design G |
| member | `SqpAdvancedOptions` | `adaptive_dual_regularization_max` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpAdvancedOptions` | `elastic_funnel_restoration` | 87b1e70d3 | #33 | 1 | 0 | feat(sqp): an elastic step that cannot pass the funnel reque |
| member | `SqpAdvancedOptions` | `elastic_rho0_headroom_rungs` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpAdvancedOptions` | `max_restoration_escapes` | 623aedbbf | direct | 1 | 0 | feat(sqp): a restoration certificate of local infeasibility  |
| member | `SqpAdvancedOptions` | `qp_dump_dir` | 997316631 | direct | 1 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| member | `SqpAdvancedOptions` | `qp_dump_policy` | 997316631 | direct | 1 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| member | `SqpAdvancedOptions` | `restoration_elastic_seed` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpAdvancedOptions` | `restoration_slack_reset` | 87b1e70d3 | #33 | 1 | 0 | feat(sqp): an elastic step that cannot pass the funnel reque |
| member | `SqpAdvancedOptions` | `restoration_stall_factorizations` | cfa600be0 | direct | 0 | 0 | feat(rf1-s1): the restoration phase's budget is a stall wind |
| member | `SqpAdvancedOptions` | `ssn_farkas_residual_tol` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpAdvancedOptions` | `ssn_lm_sigma_c` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpAdvancedOptions` | `ssn_lm_sigma_exponent` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpAdvancedOptions` | `ssn_uncertain_tol` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpAdvancedOptions` | `trust_region_growth` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpEqualityBasisReport` | `negligible_row` | fcbce9f93 | direct | 1 | 0 | fix(sqp): the equality basis's two-iterate evidence hands th |
| member | `SqpOptions` | `caller_step_limit` | 997316631 | direct | 1 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| member | `SqpOptions` | `column_scaling_factor_max` | 997316631 | direct | 1 | 0 | feat(sqp): I17 -- elastic-ladder diagnostics, caller-unit st |
| member | `SqpOptions` | `row_scaling_power_of_two` | 30de4d221 | direct | 0 | 0 | feat(tu0): expose nine tuning levers as SqpOptions fields an |
| member | `SqpOptions` | `termination` | 79afc9211 | direct | 3 | 6 | fix(m8): DN-1d r3 (C285) -- a refused shifted answer at an e |
| member | `SqpResult` | `timing` | d4c73489a | direct | 0 | 3 | feat(m8-ap5-g5): the widened callback payload -- IterationPa |
| member | `SqpTerminationOptions` | `acceptable_complementarity_tol` | 3e609fdec | direct | 0 | 2 | feat(m8-ap5-g7): the remaining interface symmetry and one st |
| member | `SqpTerminationOptions` | `acceptable_equality_tol` | 45a94fefe | direct | 0 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| member | `SqpTerminationOptions` | `acceptable_inequality_tol` | 45a94fefe | direct | 0 | 1 | wip(m8-tr-a): trace v1 library side -- IterationRecord, shar |
| member | `SqpTerminationOptions` | `acceptable_stationarity_tol` | 3e609fdec | direct | 1 | 2 | feat(m8-ap5-g7): the remaining interface symmetry and one st |
| member | `SqpTiming` | `engine_seconds` | 623aedbbf | direct | 0 | 1 | feat(sqp): a restoration certificate of local infeasibility  |
| member | `SqpTiming` | `restoration_second_order_seconds` | 623aedbbf | direct | 1 | 0 | feat(sqp): a restoration certificate of local infeasibility  |

### Trace and iteration record members added since the freeze

- **`IterationRecord`**: `accepted`, `complementarity`, `f`, `factorizations`, `feasibility`, `f_recovery`, `ipm`, `iteration`, `recovering`, `rolled_back`, `soc`, `sqp`, `stationarity`, `step_norm`, `tested_complementarity`, `tested_feasibility`, `tested_stationarity`, `tier`, `watchdog`
- **`IterationSnapshot`**: `complementarity`, `elapsed_seconds`, `event_index`, `f`, `feasibility`, `g`, `ipm`, `iteration`, `lambda`, `recovering`, `row_violation`, `sqp`, `stationarity`, `step_norm`, `x`, `z`, `z_lower`, `z_upper`
- **`IterationEvent`**: `event_index`, `g`, `ipm`, `recovering`, `row_violation`, `sqp`, `z_lower`, `z_upper` (removed: `depth`, `mu`, `phase`, `radius`)
- **`IpmIterationInfo`**: `alpha_dual`, `alpha_primal`, `inertia_corrections`, `line_search_trials`, `mu`, `phase`, `regularization_dual`, `regularization_primal`
- **`SqpIterationInfo`**: `active_set_size`, `cap_binding`, `depth`, `elastic`, `qp_minor_iterations`, `qp_solved`, `qp_status`, `regularization_dual`, `tr_binding`, `trust_radius`, `verdict`, `violation_l1`
- **`IpmIterationRow`**: `alpha_dual`, `alpha_primal`, `alpha_scale`, `barrier_objective`, `eval_exceptions`, `feasibility_eq`, `feasibility_ineq`, `first_rejected_trial`, `inertia_corrections`, `line_search_trials`, `max_multiplier_eq`, `max_multiplier_ineq`, `merit`, `merit_penalty_1`, `merit_penalty_2`, `mu`, `perturbed_pivots`, `phase`, `proximal_primal`, `regularization_dual`, `regularization_primal`, `regularization_primal_total`, `theta_first_rejected`
- **`SqpIterationRow`**: `active_lower_sides`, `active_rows`, `active_set_delta`, `active_set_size`, `active_upper_sides`, `cap_binding`, `depth`, `elastic`, `elastic_clamped`, `factorizations_delta`, `f_trial`, `h_lin`, `h_trial`, `ipqp_farkas_corroborated`, `ipqp_least_infeasible_primal`, `ladder`, `mode`, `near_active_rows`, `pred_df`, `qp_factorizations`, `qp_factorizations_total`, `qp_minor_iterations`, `qp_minor_iterations_total`, `qp_solved`, `qp_status`, `regularization_dual`, `restoration_seed_used`, `soc_f`, `soc_h`, `switching_ratio`, `tr_binding`, `trust_radius`, `t_s`, `verdict`, `violation_l1`, `weak_active_rows`
- **`ElasticLadderRow`**: `closed`, `entry`, `exhausted`, `factorizations`, `main_status`, `minor_iterations`, `promises_f`, `reduced`, `rho`, `rho_0`, `rungs`, `rung_status`, `slack_l1`
- **`IpmSolveBeginInfo`**: `acceptable_complementarity_tol`, `acceptable_equality_tol`, `acceptable_inequality_tol`, `acceptable_stationarity_tol`, `inertia_mode`, `initial_mu`, `internal_fixed_rows`, `kkt_dim`, `kkt_nnz`, `max_acceptable_iterations`, `me`, `mi`, `n_reduced`, `obj_scale`, `phases`, `restoration_mode`
- **`IpmSolveEndInfo`**: `convergence`, `counters`, `factor_flops`, `factor_memory`, `func_time_s`, `kkt_analyses_total`, `kkt_time_s`, `misc_time_s`, `phases_ran`, `pre_time_s`, `print_time_s`, `solver_init_time_s`, `total_time_s`
- **`SqpSolveBeginInfo`**: `column_scaling`, `hessian_mode`, `me`, `mi`, `qp_mode`, `row_scaling`, `ws_algebra`
- **`SqpSolveEndInfo`**: `col_spread`, `columns_active`, `convergence`, `counters`, `obj_scale`, `row_scale_max`, `row_scale_min`, `scaled_kkt_residual`, `scaling_active`, `start_level_used`
- **`SolveBeginTraceEvent`**: `engine`, `feasibility_tol`, `ipm`, `max_iterations`, `optimality_tol`, `sqp`, `statistics`
- **`SolveEndTraceEvent`**: `diagnostics`, `engine`, `f`, `infeasibility_certified`, `ipm`, `iterations`, `message`, `returned_best_iterate`, `sqp`, `status`, `stop_reason`, `wall_s`, `work`
- **`MessageTraceEvent`**: `a`, `b`, `engine`, `expected_n`, `expected_p`, `iter`, `k`, `kind`, `ladder`, `n`, `p`, `phase`, `s`, `severity`, `z`
- **`DeclaredDiagnosticsTrace`**: `complementarity`, `feasibility`, `stationarity`
- **`IpmPhaseExitTraceEvent`**: `kkt_factor_status` (removed: `last_kkt_info`)
- **Removed whole** (TR-A): `IpmIterTraceEvent`, `IpmMessageTraceEvent`, `IpmRestorationExitRowTraceEvent`, `IpmSolveBeginTraceEvent` (29 members), `IpmSolveEndTraceEvent`, `SqpIterate` (30), `SqpMajorTraceEvent`, `SqpSolveBeginTraceEvent`, `SqpSolveEndTraceEvent`.

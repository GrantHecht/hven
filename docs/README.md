# hven documentation

This is the index of hven's user documentation. If you have an NLP and want a
solution, read the first section in order and stop; come back to the
references when you need a precise answer.

## Start here

Read in this order.

| Page | What it is |
| --- | --- |
| [getting-started.md](getting-started.md) | Install, the first solve walked through, reading the human trace and the solve summary, warm starts, callbacks and early stop, evaluation failures, limits and budgets, and models without second derivatives |
| [guides/choosing-a-solver.md](guides/choosing-a-solver.md) | Interior-point, SQP, or SQP with a quasi-Newton Hessian: which to try first, the measurements behind that advice and their limits, and what to try when a solve does not finish |
| [../examples/README.md](../examples/README.md) | Ten one-problem programs, each adding one idea to the last; built and run by the test suite, and the reference for the public surface |

## Reference

The contract: what each option, counter, trace record and status means.

| Page | What it is |
| --- | --- |
| [options-reference.md](options-reference.md) | Every option of both engines (common, user, advanced and experimental) with its type, default, range and description. **Generated** from the options registry; a test fails when it drifts |
| [counters-reference.md](counters-reference.md) | Every counter, one entry per field, grouped by tier (core, diagnostics, experimental) with its type and presence. **Generated** from the counter tables; a test fails when it drifts |
| [counters.md](counters.md) | What counters are for: the exactness rules, the core and diagnostics tiers, where each counter group lives, and the curvature-source labels |
| [trace-schema-v1.md](trace-schema-v1.md) | The machine trace (JSON lines): envelope, every record and key, the identities a stream satisfies, the reader contract; section 8 is the human trace and its console column reference |
| [qp-subproblems.md](qp-subproblems.md) | The SQP engine's QP subproblem: its statuses per QP engine, the reasons a QP answer ends `kInexact`, and the rule by which the SQP engine accepts or refuses such an answer |
| [concurrency.md](concurrency.md) | The concurrency contract: what N solvers on N threads may do and may not share, the process-global exceptions, and what is not promised |
| [statuses.md](statuses.md) | Every `SolveStatus` and `StopReason` by engine, what certified and uncertified `kInfeasible` mean, `QpStatus` by producing QP engine with the multipliers each returns, the inexact reason and disposition, and what a status does not guarantee |
| [known-limitations.md](known-limitations.md) | Known gaps in 0.2.0, grouped by the theme of the planned work: globalization soundness, termination and reporting, the QP engine, options and interface, tooling; with what you can do today |
| [assembly-protocol.md](assembly-protocol.md) | Building a problem from pieces (interior-point engine only): the declaration, handles, index maps and claims, the scatter and lock protocol, threading, evaluation failure |

## Guides for a specific use

| Page | What it is |
| --- | --- |
| [guides/snopt-like-configuration.md](guides/snopt-like-configuration.md) | Configuring the SQP engine (first derivatives, damped L-BFGS) to behave like SNOPT, written for a SNOPT-compatible shim: settings, a parameter map, result mapping, and the differences a shim must not hide |

## Formats and keys

Specifications of data hven writes or computes, for tools that read them.

| Page | What it is |
| --- | --- |
| [qp-dump-format.md](qp-dump-format.md) | The `D4QP` text format of the SQP engine's QP dumps: file names, contents, what is not recorded; version 2 written, version 1 still read |
| [pattern-hash.md](pattern-hash.md) | `hven::pattern_hash`, the structural key of a sparse matrix: what it hashes, the combined key over several matrices, the pinned value, and what it does not detect |

## Versions and migration

| Page | What it is |
| --- | --- |
| [../CHANGELOG.md](../CHANGELOG.md) | One entry per change, before and after |
| [stability.md](stability.md) | hven's semantic-versioning rule and the three tiers (stable, advanced or diagnostic, experimental): the option tiers and experimental keys, removed enumerator values, the counter tiers, and the trace's freeze rules |
| [migration-0.2.md](migration-0.2.md) | Moving to the 0.2 interface: one section per change (stop token and `StopReason`, return-best, regrouped results, trace v1 and its key names, one iteration-record shape and what a record describes (12b, 12b-2, 12b-3), the options registry, include paths, retired option values, ...), each as before, after, rewrite |
| [migration/2026-09-m6-api-break.md](migration/2026-09-m6-api-break.md) | The earlier M6 API break: names, the solver interface, the model layer and the trace, before and after |
| [trace-schema-v0.md](trace-schema-v0.md) | The superseded v0 machine-trace schema, kept as the schema of the frozen v0 artifacts |

## The project, for contributors

How hven is designed, tested, measured and built. Not needed to use the
library.

| Page | What it is |
| --- | --- |
| [design-principles.md](design-principles.md) | The standing design principles: the goal, departures and deviations and how they are evidenced, formalization, selectable and experimental alternatives, how a change is judged, honesty of the public surface |
| [testing.md](testing.md) | Running, adding and finding tests; then the design record of the test seams and the golden-numerics rig |
| [measurement.md](measurement.md) | The measurement discipline as executed: asserted vs informational, the serial rule for wall-clock, the co-run protocol, instruction counts, the provenance stamp |
| [ci.md](ci.md) | The CI lanes (Linux, macOS, Windows, coverage), the presets they exercise, and the Apple `UNOBSERVED` discipline |
| [build.md](build.md) | Build notes beyond configure-and-build: the precompiled header, ccache, the MKL threading layer, LTO installs, and the history of the source lists |
| [evidence/README.md](evidence/README.md) | Where measurement evidence lives now that it is out of the tree: the manifest's columns, citations, verifying and obtaining archives |

Everything else under `docs/` is an internal engineering record and is not
part of the user documentation: the dated notes, plans and ledgers in
`docs/notes/`, the migration docket in `docs/dockets/`, the historical
retarget designs (`retarget-design.md`, `retarget-design-sqp.md`), the
consumed-surface audit and its static scan, and agent plans under
`docs/superpowers/`. They keep the names and facts of their own dates.

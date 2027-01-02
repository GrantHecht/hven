# hven — Agent Guidance

## 1. Project overview

hven is a high-performance sparse NLP solver library: an interior-point
engine and an SQP engine sharing common infrastructure (sparse linear
algebra, KKT assembly, the QP engines, warm-start currency). Globalization is
engine-private (`detail/ipm/globalization/`, `detail/sqp/globalization/`), not shared.
Written in C++20, licensed Apache-2.0, under active development.

**The goal is state of the art.** hven is meant to become the open-source solver that outperforms IPOPT on second-derivative problems and replaces SNOPT where only first derivatives are available — a tool that can move engineering and research forward across many fields. It gets there only if it is done properly: correct before fast, no false certificates or flattering labels, claims backed by pre-registered evidence a hostile reviewer cannot pick apart. When a shortcut would weaken that, take the longer road.

Built so far: both engines — the interior-point solver (`ipm`) and the SQP
solver (`sqp`) — with the three QP engines they use (`walk`, `ssn`, `ipqp`,
under `qp/`) and the infrastructure they share: the core vocabulary, sparse
and dense linear algebra, the model contract, KKT assembly, warm-start
currency, the shared solver surface and the trace sinks. Section 2 is the map
of where each lives; `src/CMakeLists.txt` is the authority on what compiles.
The engines were migrated in from the projects they originated in, and that
history is what the two exceptions below are about.

- Namespace: `hven::`
- Public headers: `include/hven/`
- CMake target: `hven::hven`, consumable either via `add_subdirectory`
  (tycho's mode) or as an installed CMake package: `cmake --install`
  produces libhven.a, the vendored lusol-cpp's libhven_lusol.a and, with
  `HVEN_WITH_SPRAL`, libhven_ssids.a and libhven_metis_nd.a (ssids-cpp, metis-nd), the flattened
  headers (hven's own plus its vendored Eigen/fmt), and `hvenConfig.cmake`/`hvenTargets.cmake` under
  `<prefix>/lib/cmake/hven` (or `lib64/` on Linux via GNUInstallDirs), so `find_package(hven)` +
  `target_link_libraries(app hven::hven)` works against an install tree.
  See `scripts/check_install_smoke.sh` for the standalone install/consume
  round-trip.

hven builds standalone with CMake and requires Intel MKL (Linux/Windows)
or Apple Accelerate (macOS) as its sparse linear algebra backend. Its
primary consumer is [tycho](https://github.com/GrantHecht/tycho), a
trajectory design and optimal control library; the interior-point engine
originated in tycho and a companion SQP engine originated in a sibling
project, but both engines' identity in this repository is `hven` — their
origin project names do not appear here.

One bounded exception, permanent by construction: **frozen baseline and evidence CSVs
retain their origin-naming provenance headers verbatim.** A provenance header
records what actually ran — the binary, the invocation, the machine — and a
pinned artifact's bytes are the pin. Rewriting one to satisfy a naming rule
would be a silent pin mutation, which §7 forbids; the exception exists precisely
to prevent a future cleanup pass from "fixing" a pin for cosmetic reasons. These
headers are historical records, not statements about this repository's identity.
Artifacts derived *after* the migrations close carry hven-native headers, so the
exception does not grow.

Outside this exception, the rule holds without exception.

## 2. Repository structure

hven is organised by engine, with shared layers. There are five engines: the NLP
solvers ipm and sqp, and the QP engines walk, ssn and ipqp (under qp/). A
component name X appears in up to four places with one meaning:
include/hven/X/ (public headers), include/hven/detail/X/ (internal headers),
src/X/ (translation units), tests/X/ (tests). A file lives with the component
that owns its concept. Engine-private code lives in the engine. A shared layer
exists when at least two engines include it, or when it is a named bridge
(model's problem forms, the warm-start hand-off types, the shared solver
surface, trace).

```
include/hven/
  hven.h           the umbrella: includes every public header outside
                    experimental/, whose headers are the explicit opt-in to
                    unstable keys
  core/            shared vocabulary: types, errors, statuses, the counters
                    contract, stop token, ledger, pattern hash, version
  linear/          sparse and dense symmetric factorizations (MKL Pardiso /
                    Apple Accelerate, LAPACK dense arm)
  model/           the problem contract: Nlp, Problem, the piece and assembly
                    surface
  qp/              QP subproblem types and IPQP evidence
  warmstart/       the warm-start currency, seeding, the SQP native warm start,
                    the IPM polish extension (continuation lives in detail/sqp/)
  solver/          what both solvers share: CommonOptions, SolveResult,
                    iteration records, step verdicts
  ipm/             the interior-point solver (IpmSolver, IpmOptions, results)
  sqp/             the SQP solver (SqpSolver, SqpOptions, results)
  trace/           the trace-sink interface and the console / JSON-lines sinks
  experimental/    the experimental keys (option_list.h: the key list, core
                    level; options.h: the key tags, solver level); never in
                    the umbrella, may change in any release
  detail/          internals: installed, no compatibility promise
    core/ util/    internal vocabulary; generic utilities
    barrier/       barrier-function kernels and bound sets (IPM + IPQP);
                    kernels, not the mu strategy (see ipm/)
    linear/        backend sessions (MPL-derived files: see §6)
    model/         engine-facing problem forms and bridges
    qp/            QP data; walk/ ssn/ ipqp/ = the three QP engines
    kkt/           KKT systems shared by engines (KktFactor, KktFactorization,
                    assembly, Schur border, inertia regularization)
    warmstart/     crossover ingest, SQP warm state, mesh transfer
    solver/        plumbing both solvers share
    ipm/           IPM internals and mu governors; globalization/ =
                    acceptance, line search, SOC, watchdog, restoration
    sqp/           SQP internals, continuation, predictor; globalization/ =
                    funnel, trust region, SOC, elastic, restoration;
                    quasi_newton/ = Hessian approximations
src/               translation units, mirroring the components. A TU sits in
                    the deepest directory holding every header it implements
                    (so src/sqp/globalization/ exists, while the IPM's
                    globalization bodies live in src/ipm/). One exception:
                    src/sqp/driver/ holds the SQP solver itself (its class is
                    declared in include/hven/detail/sqp/sqp_solver_impl.h), one
                    source file per subject, with their private headers. Its
                    README.md names the file for each step of the method; the
                    layering test fails when a file is missing there.
                    hven_pch.h is the opt-in PCH
tests/             tests/X pins component X's contract, whatever drives it
                    (tests/bench/ = gates for the bench instruments).
                    Fixtures live in X/support/; support/ = fixtures owned by
                    no component; golden_rig/; install_smoke/. Executables: one
                    hven_<dir>_tests per directory, at most one
                    hven_<dir>_seam_tests (sources in tests/<dir>/seam/), plus
                    hven_linear_alloc_tests; tests/CMakeLists.txt is the
                    authority and docs/testing.md the how-to
bench/             benchmark harness and tracked baselines
examples/          one-problem-per-program examples, built and run in CI
bindings/          reserved for the optional Python module (nothing builds yet)
scripts/           gates and instruments (install smoke, export contract,
                    P-SYM, PCH neutrality, census and replay runners)
cmake/             Find* modules, compile options, the package config template
dep/               vendored submodules (Eigen, fmt, lusol-cpp, ssids-cpp, metis-nd)
notices/           third-party license notices (protected: §6)
docs/              engineering documentation; docs/notes/ holds frozen records
```

Layering, for every header and TU: core < util < barrier < linear < model <
qp data < kkt < qp engines < warmstart < solver < {ipm, sqp} public types <
trace < engine implementations. A file includes only its own level or lower
ones; ipm and sqp never include each other. Public headers never include
detail/. The whole order is enforced by tests/core/test_layering.cpp over
include/hven and src/, with an explicit allow-list of known upward pairs (each
a named debt; a stale entry fails the test, a new pair is a design decision).
Public directories and the include root are enforced by
scripts/check_export_contract.sh; every header compiling alone is enforced by
the HeaderSelfContained ctest.

## 3. Build

- CMake >= 3.24, C++20, clang/LLVM toolchain.
- hven is a light project: no heavy template unity builds are needed, so
  ordinary `-j` parallelism (matching core count) is fine for local
  builds. It does not carry tycho's `heavy_compile` job-pool throttling
  because it does not have tycho's multi-GB unity TUs.
- Prefer Debug builds while developing — Debug keeps Eigen's runtime
  asserts active, which catch indexing and bounds bugs that are silent
  in Release. Verify changes in Release before considering them done.

## 4. Code style

Carried verbatim from tycho's conventions:

- Types and classes: `PascalCase`
- Member functions: `snake_case`
- Member variables: `snake_case_` with a trailing underscore — on CLASSES.
  Members of aggregate/POD structs (counters, settings, iterate rows, event
  structs) are bare `snake_case`, as in tycho (owner ruling 2026-09-04:
  hven's naming scheme is tycho's)
- Free functions: `snake_case`
- Compile-time constants: `kPascalCase`
- Macros: `HVEN_UPPER_SNAKE`

Run clang-format with the repo's `.clang-format` config before
committing.

Error handling rules (boundary validation and exception discipline):

- Library code never calls `exit()`.
- Library code never prints a diagnostic it doesn't also fold into the
  thrown exception's message (`throw std::invalid_argument(fmt::format(...))`).
- Library code never constructs an exception without throwing it.
- Validate sizes and bounds at API boundaries. Eigen's own asserts are
  compiled out under `NDEBUG` (the Release default) and must never be
  the only guard against an out-of-bounds access.

## 5. Translation-unit structure

hven makes deliberate use of separate translation units — it is not
header-only the way pure-template libraries are, and it is less
header-heavy than a from-scratch header-only design would be — but
never at measurable runtime cost. This is decided per component, not
applied as a blanket rule:

- Concrete, non-template classes get declarations in public headers and
  implementations in `src/` `.cpp` TUs. This applies to `linear/`'s
  backend classes, the dense factor, the model contract's non-template
  layers, the evaluation engine's orchestration, and settings /
  diagnostics / ledger / printing code generally.
- Per-element hot paths that depend on inlining and templates stay
  header/templated, with explicit instantiation over the closed type
  set (double, plus the fixed sparse types) where the type set is
  closed. Orchestration, drivers, options, printing, and instrumentation
  live in `.cpp` TUs regardless of how hot the surrounding loop is —
  what matters is whether the *specific* code depends on inlining
  through a template parameter to be fast.
- Runtime neutrality is proven, not presumed. Any TU boundary drawn
  through migrated engine code must be verified by a compile-flags diff,
  a counter/corpus bit-identity check, and a benchmark comparison before
  it ships. Build-side benefit is judged on parallel wall-clock and peak
  RSS, not serial CPU-time; runtime neutrality is judged on the
  benchmark comparison. A boundary that costs measurable runtime is
  reverted or redrawn — the "never at measurable runtime cost" clause
  always outranks the "use separate TUs" clause.
- When migrating existing engine code into this structure, migrate
  first (as-is, preserving bit-identity), then rationalize TU structure
  as a separate, separately-verified step. Do not mix "move" and
  "restructure" into one unverified step.

## 6. Governance

These rules bind every agent and tool working in this repository, with
no exceptions:

- **SNOPT source firewall (absolute).** No SNOPT source, headers, or
  decompiled material may be read or incorporated into this repository,
  by any agent or tool, under any circumstance.
- **MKL iparm changes require labeling and validation evidence, not
  blocking human review** (owner ruling, reiterated 2026-08-20; the
  explicit-human-review form of this rule predated hven and the SQP
  proof of concept and is retired). Any change to the Pardiso `iparm`
  surface must carry an `IPARM-SURFACE` label on its commit, cite the
  validation evidence that justifies it, and pass the tycho-lane review
  when one is in scope. The owner spot-checks at their discretion; their
  sign-off is not a merge gate.
- **MKL redistribution terms are sensitive.** Flag any change touching
  MKL integration or redistribution for manual review.
- **Reading other solvers' source.** Reading other solvers' source is allowed,
  including GPL/LGPL solvers such as PIQP, QPALM and IPOPT, as a reference for
  understanding algorithms and behaviour. Their code is never copied, translated
  line by line or vendored into this repository. Ideas are reimplemented in
  hven's own words and structure, and the source is cited in a comment or note.
  The rule against GPL dependencies is unchanged; LGPL dependencies are still a
  last resort.
- **Never fabricate Apple/Accelerate values.** A value that has not been
  observed on real Mac hardware is recorded as `UNOBSERVED`, never
  zero-filled or interpolated. Absent evidence is reported as absent.
- **`notices/` is protected.** Never modify or delete an existing entry
  in `notices/`; only add new entries when a new dependency is vendored.
  The one exception: append-only deviation records inside a derived
  file's own entry — the sanctioned test-seam deviation recording that
  §6's instrumentation rule itself mandates — may be appended to;
  existing text and prior records may never be altered or deleted.
- **Instrument at the boundary by preference, not by prohibition.** Test
  hooks belong in the Apache-2.0 adapter file that owns the contract logic
  around a backend session, not inside the MPL-derived session file itself
  (`hven/detail/linear/pardiso_session.*`, `accelerate_session.*`, and any
  future file derived the same way): an observation taken at the boundary is
  one a consumer could have made too, and a derived file stays a clean diff
  against its upstream. **Deviate when the work needs it, and say why** — a
  fact that leaves no trace outside the function producing it cannot be seen
  from the boundary, and refusing to look would trade a real coverage gap for
  a tidy file. A deviation must be minimal, `#ifdef`-gated, proven to cost the
  production build nothing (byte-identical object, no symbol in the library),
  recorded in `notices/`, and argued in `docs/testing.md`, which lists every
  sanctioned deviation in full. There are two today.

## 7. Measurement discipline

- Counters are the asserted currency of correctness and performance
  claims; wall-clock timings are informational only.
- Quoted wall-clock numbers are single-threaded unless stated otherwise.
- Concurrent MKL solvers spin-wait catastrophically against each other, so
  any measurement that ASSERTS wall-clock — a benchmark, a timing baseline,
  a throughput or build-time comparison — must serialize its suite: one
  solve at a time, alone on the machine. Nothing produced any other way is
  a quotable timing.
- A replay asserting only deterministic per-process columns — counters,
  statuses, and residuals computed at a fixed thread count — may co-run.
  Residual-class columns are exempt from that determinism: MKL's kernels
  are address-sensitive, so a residual can differ in its last digits
  between two processes running identical code at `MKL_NUM_THREADS=1`,
  and cross-process agreement on them is asserted by a calibrated
  near-ulp gate rather than by byte equality — counters and statuses
  remain exact.
  Such columns are scheduling-invariant at `MKL_NUM_THREADS=1`, and
  contention can only push a cell toward a budget/deadline outcome, never
  toward a false success or a false value. The terms are fixed: one
  process per pinned PHYSICAL core (SMT siblings left idle),
  `MKL_NUM_THREADS=1` in every process, and wall-clock from such a run
  stays informational — it is never quoted as a measurement and never
  compared against a serial timing. Wall-clock-DEPENDENT statuses —
  deadline-truncated outcomes — are not scheduling-invariant and must run
  solo, or co-run only with their full budget honored.
- A deviation observed under a co-run is a candidate, not a regression.
  Re-run the deviating cell ALONE, under the serial rule above, and
  reproduce the deviation before calling it one.
- **Conservative NOT-REACHED rule** (owner-approved; measurement kit `wall.rule = "conservative-not-reached"`). The rule is defined for (baseline, arm) pairs only. The baseline runs under the solo rule above in baseline-only ensemble legs listed in the round's `[wall] baseline_legs`, each declared before the legs that use it and loaded as hash-bound inputs. A co-run wall of the other arm, on a pair whose baseline cell walled solo-confirmed, is final and unconfirmed: the pair is NOT-REACHED on both sides, and every reader discloses it per pair (`unconfirmed=<arm>`). The only error this admits is a missed reached row. For solved-count, cost, sum-p, robust-loss and geomean readers it is a missed gain, a bias against the change. For identity checks and event-counting checks (certificates, solver exceptions, reference failures, endpoints, counters that must be zero) it would be a missed observation, so those legs use the solo rule; the kit's `hvb check` enforces this by reader class. Every other wall is re-run alone before it counts, including on cells the corpus declares exclusive. Stored results are reused only from governed sources, re-derived from the source leg itself. A non-baseline row measured before the round's freeze is never reused. Every reuse is journalled with its provenance and cited by every verdict.
- A co-run protocol is declared in the evidence artifact it produces — the
  tiering rule, the widths, and the pinning — so a reader knows the
  conditions the counters were taken under.
- Every benchmark artifact carries a provenance stamp (toolchain,
  hardware, date, commit).
- Evidence is not committed to the tree: each new evidence directory goes
  to the evidence archive and gets a row in `docs/evidence/MANIFEST.tsv`
  (`docs/evidence/README.md`). Results of closed-source or licensed
  solvers (SNOPT and the like) are internal only and never published.
  A file a test reads is a fixture under `tests/`.
- Intentional breaks of a pinned/reproduced value are declared and
  re-derived explicitly — never silent.
- The library, its tests, and its bench compile under **one uniform flag
  regime** (owner ruling, 2026-08-15): TU boundaries are drawn for code
  quality and build efficiency, not to preserve bit-identity against an
  existing census baseline, and the runtime-neutrality bar above is
  unchanged by that. The unification and the re-derivation of every
  flag-sensitive pin, battery artifact, and census baseline it moves are
  one **declared event** — phase C's task U0 — governed by the protocol
  above, not an exception to it. See
  `docs/notes/2026-08-15-m3-phase-c-plan.md` §0 and §6 U0.
- **One exception to that regime: strict floating point** (owner ruling,
  2026-12-19). Strict floating-point code lives in the strict directories,
  `src/strict_fp/` and `tests/qp/strict_fp/`: every `.cpp` under them
  compiles with no fast-math-class flag and no contraction, and nothing
  outside them does, except the vendored library targets `lusol`
  (`dep/lusol-cpp`) and, with `HVEN_WITH_SPRAL`, `ssids` (`dep/ssids-cpp`) and
  `metis_nd` (`dep/metis-nd`). Today's members: the QP kernel's certificate
  translation units `fp_outward.cpp`, `rank_certificate.cpp` and
  `descent_certificate.cpp` (`src/strict_fp/qp/kernel/`); the exact Farkas
  recheck's summation `src/strict_fp/qp/walk/exact_sum.cpp`; and the test
  files `test_rank_certificate.cpp`, `test_descent_certificate.cpp` and
  `test_lusol_smoke.cpp` (`tests/qp/strict_fp/`, which must reproduce the
  arithmetic bit for bit). Their correctness arguments assume IEEE binary64
  round-to-nearest evaluation, one operation at a time, without
  contraction or reassociation. `cmake/hven_strict_fp.cmake` builds these
  targets, and its configure-time check fails if one loses its strict
  options or strict code is compiled any other way. Adding a file to a
  strict directory needs the same owner approval, with one standing
  approval (owner, 2026-12-19): a further certificate module of the QP
  kernel, and the test file that checks it, may be added without a separate
  request; this list is updated with it. Anything outside that category
  still needs the owner's approval.

## 8. Process rules for agents

- Never run `git add -A` or `git add .` on a tree another agent may be
  concurrently mutating. Stage with explicit pathspecs.
- Builds are serialized against source edits — do not edit source files
  while a build of that source is in flight, and do not start a build
  while another agent's edits to the same tree are in progress.
- Reviewers do not modify the tree they are reviewing.
- Sweep and benchmark runners own their own compute/time budgets — no
  unbounded cells that can run indefinitely or contend with other
  concurrent work.
- Delegated implementation work carries an explicit context budget: give
  a subagent the task, the interfaces it touches, and the binding
  constraints — not the session's accumulated history — and retire an
  agent whose context has grown past usefulness rather than pushing it
  through one more round.
- **Test-seam convention for fault paths no real backend takes, and for
  internal state no boundary observation can reach**: the instrumentation
  preference and the terms on which it may be deviated from live in §6; the
  mechanism is documented in full in `docs/testing.md` — a narrow
  `HVEN_TESTING`-gated point in the Apache-2.0 adapter file that owns the
  contract logic around a backend session (e.g.
  `src/linear/symmetric_factor.cpp`), with `HVEN_TESTING` defined
  target-wide on a standalone test executable that recompiles those TUs a
  second time and does not link `hven::hven`, so the production library and
  the ordinary `hven_<component>_tests` executables are never touched by it.
  Use this convention for any new need rather than inventing another; `docs/testing.md` also records why each
  existing injector is or is not faithful for scenarios beyond the one it was
  built for, and lists every sanctioned inside-the-session-file deviation with
  its reasoning and its cost evidence.

## 9. Design principles

Binding on every change; full text and reasoning: `docs/design-principles.md`.

- Every component carries its method's guarantee: convergence, finiteness / no
  cycling, no false "optimal" or "infeasible". The guarantee is the goal.
- When a defect traces to a choice that departs from the class norm, ask first
  whether to keep the choice, not how to patch around it. Before designing,
  state what comparable solvers do (source or papers, under §6's licence rules).
  A departure without evidence is a recorded debt with its settling experiment.
- Sort every deviation from a method's theory: breaks a guarantee with no
  measured gain → conform; may keep it → prove it, keep only if no worse;
  trades it for a measured gain → keep, label truthfully, add a safeguard that
  restores the guarantee in the limit. No theory exists → develop it.
- Formalize every in-house formalizable decision in Lean (`proofs/lean/`): no
  `sorry`, no new axioms, statement faithfulness reviewed separately from the
  proof. Nothing in-house is called stable or optimal before its proof.
- Every selectable strategy is first-class, judged against its own theory.
  Experimental is a transit state: promotion criterion, test, removal on
  failure, register reviewed at every milestone close; removed options leave
  a tombstone.
- Hard gates: zero wrong answers, and an unchanged option-off path. Otherwise
  judge the net over the corpus, preferably a perturbed ensemble (§7 governs
  measurement). Never edit the oracle or gates that judge your own change.
- The docs are the user contract. Never publish closed-source solver results here.

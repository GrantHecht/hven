# Testing hven

This page has two parts. **Run, add, find** is the current reference: how the tests are laid out
and built, and what to edit to add one. **History and design record** (everything after it) is the
test-seam convention's design page and the dated narrative of each seam, the guard tests, the
golden rig and the pinned-artifact rules. It keeps the target names and numbers of its day wherever
it says so; where the two disagree, Run, add, find is right.

## Run, add, find

**Layout.** `tests/<dir>/` pins component `<dir>`'s contract, whatever drives it (core, linear,
model, kkt, qp, warmstart, solver, trace, ipm, sqp; `bench/` pins the bench instruments). Fixtures
live in `tests/<dir>/support/` and are included from the tests root (`"qp/support/ssn_fixtures.h"`);
`tests/support/` holds fixtures no component owns. Bench headers are included as `"bench/<h>.h"`
(repository root, `INCLUDE_BENCH`). Fixture basenames are unique across all `support/`
directories (the configure refuses a repeat). Sources in `tests/<dir>/strict_fp/` are compiled
strict floating-point (CLAUDE.md section 7; `cmake/hven_strict_fp.cmake`). Also here: `golden_rig/` (below) and `install_smoke/`
(a standalone consumer of an installed package, driven by `scripts/check_install_smoke.sh`).

**Executables.** One `hven_<dir>_tests` per directory, at most one `hven_<dir>_seam_tests` (its
sources are `tests/<dir>/seam/*.cpp`; the directories with one are linear, kkt, qp, solver, ipm and
sqp), `hven_linear_alloc_tests` and `hven_qp_alloc_tests` (each replaces global `operator new`, so it needs its own process).
`tests/CMakeLists.txt` defines the helpers; `<build>/hven_test_membership.txt` lists which
executable each source landed in.

**Run one component.** `cmake --build build --target hven_qp_tests`, then
`build/tests/qp/hven_qp_tests --gtest_filter='SsnEngine.*'`; or through ctest,
`ctest --test-dir build -R '^SsnEngine\.' -j4` (ctest names are `Suite.Test`; `ctest -N` lists them).
`ScaleF7Slow.*` suites are excluded from ctest registration and run directly with a gtest filter.

**Run the suite in parallel.** `ctest --test-dir build --parallel 4` (CI uses one process per core,
`docs/ci.md` "Tests in parallel"). A test that writes a file uses a name no other test uses; one that
asserts or budgets wall-clock time is registered `RUN_SERIAL`; one that builds in the build directory
takes the `hven_compile_fail_nested_build` lock. The executables link `tests/support/gtest_main.cpp`,
not `GTest::gtest_main`, so that parallel processes write separate XML reports.

**Add a test.** Put `tests/<dir>/test_<subject>.cpp` (named after what it pins) in the directory of
the component whose contract it pins, and add the file name, sorted, to the source list in
`tests/<dir>/CMakeLists.txt`. A source in no executable, in two, or claimed but missing fails the
configure. A test file includes what it uses: there is no unity batching.

**Add a seam test.** Only for a fault path no backend takes or state no boundary observation can
reach; read "Where instrumentation goes" below first. Put the file in `tests/<dir>/seam/` and list it
in that directory's `hven_add_seam_executable` (`WHOLE_LIBRARY` takes the library from
`hven_testing_library`, compiled once with `HVEN_TESTING` and shared; a narrow seam names its few
`LIBRARY_SOURCES`). The configure refuses a seam source outside `seam/`, an ordinary source inside
it, a seam that links `hven::hven`, and an ordinary executable that defines `HVEN_TESTING`.

**Which list to edit.** Ordinary test: the `_hven_<dir>_sources` list. Every
ordinary suite builds and runs on Windows; the one exclusion is `tests/bench`'s three runner-driving
sources (`test_bench_dump`, `test_corpus_cells`, `test_crossover_legs`), recorded absent there with
the reason: the bench binaries they drive (`hven_sqp_corpus`, `hven_sqp_crossover`) are POSIX
fork/exec/waitpid/prctl programs that are not built on Windows (RS-6b).
Seam test: the `hven_add_seam_executable` call. Header self-containment needs no list: every header
under `include/hven` gets a generated TU (`HeaderSelfContained`). Layering (`Layering.*`,
`tests/core/test_layering.cpp`): a new directory is placed in `classify()`; an upward include is a
named debt in `kAllowed`, an upward forward declaration one in `kKnownForward`.

**Compile flags.** All test targets take the project's flags (CLAUDE.md section 7). One rule per
directory: ipm, model, solver and trace build at `-O1` in Release (`RELEASE_O1`), the others at the
project's level; no per-file overrides.

**Gates that are not unit tests.** `scripts/check_install_smoke.sh` (install, consume, one TU per
public header), `scripts/check_export_contract.sh`, `scripts/check_pch_neutrality.sh`, and the
golden rig below.

# History and design record

Everything below is the design record. Paths of test sources that moved at RS-R1 are updated;
target names are those of the day unless stated.

## The test-seam convention (design record)

hven has two sparse backends (MKL Pardiso, Apple Accelerate), and both
have at least one fault path a real backend cannot be made to take from
any fixture this repository can build: MKL will not genuinely refuse a
symmetric indefinite `factorize()` (static pivot perturbation gets
through everything tried), and Accelerate's inertia query has no known
input that provokes a failure independent of a successful factorization.
Both paths matter — the per-backend evidence contract exists specifically
to make these paths honest — so they need executable coverage, not just
inspection. This page is the ONE place the convention that covers them is
designed; every backend/component that needs a fault-injection seam
should use it rather than inventing another.

## Where instrumentation goes: a preference, with an escape

Both backend session implementations
(`hven/detail/linear/pardiso_session.h`/`.cpp`,
`hven/detail/linear/accelerate_session.h`/`.cpp`) are MPL-2.0-derived files
(from Eigen's PardisoSupport and AccelerateSupport modules respectively —
see the notice at the top of each). The two backend ADAPTER files that own the
contract logic AROUND each session (`src/linear/symmetric_factor_mkl.cpp`,
`src/linear/symmetric_factor_accelerate.cpp`) are ordinary Apache-2.0 hven
files.

**Prefer boundary instrumentation. Deviate when the work needs it, and say
why.** The default is the adapter boundary, for two reasons that are about
engineering rather than licensing: an observation taken there is one a
consumer could in principle have made too, and a derived file stays a clean
diff against its upstream. A hook inside a session file is a deviation that
has to earn itself — but it is a deviation, not a violation. Where the fact
being observed leaves no trace outside the function that produces it, the
boundary has nothing to watch and refusing to look would trade a real
coverage gap for a tidy file.

The rule for deviating is the same rule as for everything else here: do it
where the work needs it, keep it as small as it can be, prove it costs the
production build nothing, and write down why the boundary could not carry it.

### The sanctioned deviations, in full

**One, today.** `PardisoIparmObserver`'s did-the-write-execute fields, recorded
at the guarded parameter-array writes inside `FactorSession::analyze`
(`src/linear/pardiso_session.cpp`) — originally the two `ordering` /
`weighted_matching` sites, later extended knob-by-knob to every guarded write
in that function, most recently the two writes the don't-write-state
amendment (`docs/notes/retarget-design-sqp.md` §2) turned conditional:
`max_refinement_iters` (iparm[7]) and `pivot_perturb_exp` (iparm[9]). Those
two invert the usual polarity — their DEFAULTS are written values (0 / 8), so
the default-Options act pin asserts the flags TRUE with the exact legacy
values (the byte-identity proof that the amendment changed nothing for
existing consumers), and the `std::nullopt` case asserts them FALSE. They are
also the original ambiguity in its strongest form: `pardisoinit`'s own
defaults for both entries (2 / 8 on the linked MKL) are exactly what a
skipped write leaves behind — for iparm[9] the skipped write and hven's own
written default (8) even coincide in value — so no after-the-fact read can
ever settle whether the write ran.

*Why the boundary cannot carry it.* The claim under test is
don't-write-by-default: at `Options::ordering == kBackendDefault`, hven must
not touch `iparm[1]` at all. The boundary can only read the array afterwards —
and on some MKL versions `pardisoinit`'s own default for that entry equals one
of the three non-default values `Ordering` can request (3, on the version this
repository currently links). On such a version "left it alone" and "wrote
exactly that value" produce identical arrays, so no after-the-fact read can
distinguish them and the rule falls back to inspecting an `if`. The fact that
is missing is whether a statement *executed*, and a statement that did not
execute leaves its trace nowhere but where it isn't.

*What it costs.* Two `#ifdef HVEN_TESTING` lines per write site. Verified, not
asserted: compiling `pardiso_session.cpp` with the production flags before and
after the change yields a **byte-identical object file**, and `nm` finds no
observer symbol anywhere in `libhven.a`.

*What it buys.* The default-case test asserts `ordering_was_written == false`
— a version-independent claim no backend default can make vacuous — and the
non-default tests assert `true` plus the value, so the false assertion cannot
pass for want of a live observable. Mutation-checked: inverting the guard in
`pardiso_session.cpp` makes the default-case test fail on exactly that
assertion **while every value-level assertion still passes**, which is the gap
in one line.

The `notices/eigen-mpl2.txt` entry for that file records the modification.

**Two, today.** `PardisoIparmObserver`'s `post_pardisoinit_*` fields, recorded
at one capture site inside `FactorSession::analyze`
(`src/linear/pardiso_session.cpp`), immediately after the `pardisoinit()` call
and before anything else in that function — including that same function's
own phase-11 (symbolic analysis) backend call — touches the array. Originally
the `iparm[10]`/`iparm[33]`/`iparm[18]` trio; the don't-write-state amendment
(`docs/notes/retarget-design-sqp.md` §2.4) extended the same capture site with
`iparm[7]` and `iparm[9]` — the two entries whose new don't-write states
inherit `pardisoinit`'s values — for the load-bearing
`BackendDefaultPremise` canary that pins what those states actually inherit.
Phase C added `iparm[17]` to the same site, for the mirror-image reason: that
entry is written *unconditionally* by `analyze()`, and the §11 ledger row 7
argument that the write is delta-free rests on `pardisoinit` already having
put `-1` there.

*Why the boundary cannot carry it.* The fact under test is what `pardisoinit`
itself defaulted `iparm[10]`/`iparm[33]`/`iparm[18]` (and now
`iparm[7]`/`iparm[9]`/`iparm[17]`) to, on this linked MKL.
That fact is not stable to the end of the function: this session's own
phase-11 call was observed, empirically, to overwrite `iparm[33]` and
`iparm[18]` with its own output before `analyze()` returns, so a read taken at
the adapter boundary afterward — the approach this project uses for
`ordering_iparm()`/`weighted_matching_iparm()` just above — sees phase 11's
output for those two entries, not `pardisoinit`'s value. `iparm[17]` is
unreachable from the boundary for a second, independent reason: `analyze()`
writes it unconditionally, so a boundary read reports hven's own `-1` back to
itself and would pass whatever `pardisoinit` had done. There is no safe
unconditional `FactorSession` accessor that could answer this from outside
the function either: by the time `analyze()` returns and any caller could
ask, the fact the caller would be asking about is already gone (see
`FactorSession`'s own doc comment, `include/hven/detail/linear/pardiso_session.h`,
on why `ordering_iparm()`/`weighted_matching_iparm()` are not a model for
these three).

*What it costs.* Seven `#ifdef HVEN_TESTING` lines at one capture site (four
at the original extension, two more for `iparm[7]`/`iparm[9]`, one more for
`iparm[17]`).
Verified, not asserted: from a clean `ce423ec` checkout and from the working
tree with this change applied, built with the identical build directory and
toolchain (`git stash`/`git stash pop` to isolate the two source states
without reconfiguring, `linux-clang-release` preset, `ninja hven` — the
production CMake target, which never defines `HVEN_TESTING`), both
recompiled translation units come out byte-identical: `pardiso_session.cpp.o`
(the file the hook lives in) and `symmetric_factor_mkl.cpp.o` (recompiled
only because it includes the touched headers), matching SHA-256 and `cmp`
both ways. `nm --defined-only`'s full symbol listing of the resulting
`libhven.a` is identical before and after, byte for byte — no symbol of any
kind is added anywhere in the library. The `iparm[7]`/`iparm[9]` extension
re-ran the identical proof shape against its own baseline: the shipped
`pardiso_session.cpp` compiled with production flags (no `HVEN_TESTING`),
with and without every newly added `#ifdef HVEN_TESTING` block stripped,
yields a byte-identical object, and `nm --defined-only` on `libhven.a`
still lists no observer symbol of any kind. The `iparm[17]` extension re-ran
that same proof once more against its own baseline, with the same result:
`pardiso_session.cpp.o` and `symmetric_factor_mkl.cpp.o` byte-identical
(matching SHA-256) with and without the added line under production flags,
and `libhven.a`'s `nm --defined-only` listing unchanged byte for byte.

*What it buys.* `tests/linear/seam/test_fault_injection.cpp`'s
`BackendDefaultPremise.MklPardisoinitLeavesScalingAndCnrAtZero` asserts
`pardisoinit`'s own `iparm[10]`/`iparm[33]` defaults on the linked MKL are
exactly 0 — the premise `docs/notes/retarget-design.md`'s effect-parity disposition
for those two entries relies on — and records, without asserting, `iparm[18]`'s
`pardisoinit` default as durable evidence for the divergence
`Options::collect_factor_mflops` already documents by hand
(`include/hven/linear/symmetric_factor.h`).

The `notices/eigen-mpl2.txt` entry for that file records this modification too.

### A third deviation, CONSIDERED AND DECLINED (2026-09-14, M6)

**There are still two.** The `FactorSession` throw seam proposed at M6
(`docs/notes/2026-08-m6-ledger.md:4301-4307`, `:4329-4331`) was considered later in M6
and **declined** (`docs/notes/2026-09-m6-w6-plan.md`). This note records the decision, its reasoning and what measures the
property instead, so the proposal is retired with evidence rather than
forgotten.

*What it would have been.* A `#ifdef HVEN_TESTING` point able to force a throw
from **inside** `MklThreadScope`'s lifetime, so that the scope's restore-on-
unwind could be observed through a real backend call. The notes' name for the
site, "`FactorSession::call`", matches no member; the site is
`FactorSession::run_phase`, `src/linear/pardiso_session.cpp:132-134`, where the
scope is constructed on the line before `::pardiso` — which is to say, **inside
the MPL-derived session file**.

*Why it was declined.* Three reasons, in order of weight.

1. The standing argument at "What it deliberately does NOT cover" below already
   settles it: that line is covered from the outside, and reaching in would buy a
   deviation for a line the boundary already watches. Nothing about the tree has
   changed to reopen that.
2. The "How to use it for a new fault path" checklist's own first step refuses
   the improvisation: a failure reachable only from inside a session is a
   **raise-it** case, not a this-convention-applies case.
3. It is not needed for the property. Since M6 the class itself lives in
   the Apache-2.0 header `include/hven/detail/linear/thread_scope.h` and is
   directly constructible, so the destructor's behaviour on an unwind can be
   measured **at the class**, with no session, no seam and no derived file
   touched at all.

*What measures it instead.*
`ThreadScope.TheCallersOverrideIsRestoredWhenAThrowUnwindsTheScope` in
`tests/linear/seam/test_fault_injection.cpp`: a throw raised inside a live
`MklThreadScope` and caught outside it, with MKL's thread state read **before**
(the caller's own override), **inside** (the count the scope applied) and
**after** (the caller's override, back), through both readings MKL offers —
`mkl_get_max_threads()` and the setter's own return value. A sibling,
`AnUnengagedScopeWritesNothingWhenAThrowUnwindsIt`, covers the count-0 case, so a
destructor that wrote unconditionally would not pass for want of a distinguishing
arm. Mutation-checked: a destructor changed to restore on a normal exit but
**not** on an unwind (`engaged_ && std::uncaught_exceptions() == 0`) fails
exactly that one test while the other three `ThreadScope` tests keep passing —
which is the gap, in one line.

*What is NOT claimed by it.* It does not prove that a throw ORIGINATING inside
`FactorSession::run_phase` unwinds correctly, because no such throw exists:
`::pardiso` is a C entry point and no statement sits between the scope's
construction and the call. That half remains true by construction, as the block
comment above those tests says in as many words.

### One target, two, or three (four since M7: `hven_sqp_seam_tests`, below)

The sentence under "The shape" below says `HVEN_TESTING` is defined "target-wide,
on exactly one CMake target". **That is stale, and has been since the IPQP tier
seam landed. There are now THREE** (two recorded 2026-09-14, M6, plan §0
J.4, A15; the third added 2026-09-21, M7). `tests/CMakeLists.txt` says so
in its own words — "EXACTLY THREE TARGETS IN THIS TREE DEFINE HVEN_TESTING" —
and the three definition sites are `hven_fault_injection_tests`,
`hven_ipqp_seam_tests` and `hven_qp_walk_seam_tests`.

Nothing about the convention moves with the count. All three are standalone
executables, all three recompile the sources they instrument a second time, and
**none links `hven::hven`** — which is the property that matters, because it
is what keeps the production library and every ordinary test binary untouched by
the macro. Read the paragraph below as "on exactly three CMake targets", with
`hven_ipqp_seam_tests`'s and `hven_qp_walk_seam_tests`'s own sections further
down for what each of them instruments and why neither needs a deviation.

Three targets is also not three more *deviations*: the sanctioned-deviation
count above is two, both in `pardiso_session.cpp`, and both the IPQP tier seam's
hook and the walk seam's hooks sit in Apache-2.0 files this repository wrote.

## The shape

`hven/detail/linear/fault_injection.h` declares, for each backend, a small
`static inline` struct under `hven::linear::detail::testing`, entirely
guarded by `#ifdef HVEN_TESTING`:

- `FactorizeFaultInjector` (both backends) — `active`, `injected_backend_code`.
  Originally MKL-only, where no fixture can provoke a numeric failure at all;
  extended to Accelerate, where the failure is reachable in principle on real
  hardware but not from any fixture here, and where its consumer — the
  interior-point engine's zero-filling evidence projection on a failed
  factorization — needs it provoked deterministically and by specific status
  code. Same scope on both: faithful only on a session that has never
  factorized successfully (see the declaration's own comment). Its consumers
  now include the ORDERED failed-factorize evidence pin
  (`docs/notes/retarget-design-sqp.md` §7.2):
  `FailedFactorizeEvidencePin.InertiaReportsNonObservedAfterAFailedFactorize`
  (`tests/linear/seam/test_fault_injection.cpp`, one backend-neutral body compiled
  per platform) pins that `inertia()` reports non-`kObserved` after a FAILED
  factorize — the contract clause the SQP reuse gate's usable-numerics
  conjunct rests on — within exactly that faithful scope; the deeper
  succeeded-then-fails scenario stays inspection-only as below.
- `AnalyzeFaultInjector` (both backends) — `active`, `injected_backend_code`.
  Faithful in every scenario: the failure is raised before the freshly built
  session replaces the live one, so a failed analysis leaves the engine
  exactly as it was — which is what `analyze()`'s own contract promises on a
  real backend failure. It exists because the adapters reject every
  malformed-input case as a caller error before the backend sees it, leaving
  the symbolic phase's own reordering/sizing failures unreachable from any
  fixture; the consumer is the interior-point engine's
  record-the-status-and-continue behavior on that path.
- `DenseFactorizeFaultInjector` (both backends; M8 DN-1d) — `active`, `pass`,
  `illegal_argument`. With the last one set the skipped attempt throws the
  `BackendError` of an illegal LAPACK argument, which no input of this surface causes;
  the consumer is `KktFactorization::refactorize()`, which must let it pass. Otherwise: once
  `pass` dense attempts have run since it was armed, each later dense attempt in
  `SymmetricFactor`'s shared dense dispatch (`factorize()` and
  `factorize_equilibrated()`) is skipped, the dense session's numerics are dropped
  (`DenseSession::drop_numerics()`), and the attempt is read as exactly singular.
  Faithful under BOTH singular policies (M8 DN-1d r2): a real exactly singular
  attempt also leaves the dense session without numerics (`DenseSession::factorize`
  drops them before it factors), so under `kSparseFallback` the platform session
  takes the factorization, where `FactorizeFaultInjector` can fail it, and under
  `kReport` the outcome is `kBackendError`/`kDenseSingular` with nothing solvable --
  exactly the real outcomes. (Before r2 the skipped attempt left the session's old
  numerics in place, which only `kSparseFallback` never read.) Consumers (the IPM
  ones below under `kSparseFallback` through the seventh seam since M8 DN-3b, and
  the IPM's production-policy routes under `kReport` through `IpmDenseReportSeam.*`;
  see "A seventh seam" below): the IPM
  dense guard's failed re-run (DN-1b review F8;
  `IpmDenseGuardSeam.AFailedGuardReRunEndsTheSolveWithoutItsStep` in
  `hven_ipm_seam_tests`), which no real backend reaches; the IPM's
  no-numerics routing (`IpmNoNumericsSeam.*` and
  `BothStrategies/IpmNoNumericsRestorationSeam.*`, same file and target: armed
  from a later pass on a `kAlways` solve, with `FactorizeFaultInjector` failing
  the platform session that never factorized -- its faithful scope -- every
  factorization from that pass on leaves no numerics, which is what a backend
  refusing every rung of the inertia-correction ladder looks like. The injected
  code is chosen per platform so that each kind is reached on each backend: a
  numeric refusal (Pardiso -4, Accelerate `SparseFactorizationFailed`) takes the
  exhausted-inertia dispatch in the un-evaluable dispatch's order -- an
  acceptable-tier iterate outside restoration stops `kAcceptable` first (never
  inside it: a restoration row's residuals are the subproblem's), then the
  elastic re-centre of an active nested phase, then restoration entry when
  configured, and with none of them available the solve ends `kNumericalError`
  (stop reason `kNone`), without throwing, at the step solve, at the PROBE
  predictor's solve and at the guard's failed re-run; a hard backend error (Pardiso -1, Accelerate
  `SparseInternalError`) ends `kNumericalError` at once, restoration never
  entered. "At the committed iterate" holds with `return_best` off; with it on,
  the best recorded iterate is returned and flagged. The restoration recovery
  case disarms both injectors from the iteration callback once restoration has
  begun; every later dense attempt is then a real one, so that stays inside the
  faithful scope. THE SPARSE ARM IS NOT FAITHFULLY INJECTABLE for any of this:
  on a sparse solve the platform session's initial factorization succeeds, and
  failing a later one is the succeeded-then-fails scenario this injector does
  not model; the sparse arm runs the same alg_impl code after `factor_impl`,
  which is inspection-only there); the SQP response's last
  resort (`QpDenseArm.FactorizeCheckedRetriesOnceThenRetakesOnThePlatform` in
  `hven_qp_seam_tests`: both equilibrated attempts read as failed; the retake
  is the platform session's own factorization); and the IPQP's exactly singular
  read (`IpqpSeamTest.AnExactlySingularDenseFactorIsANumericReadNotASymbolicFailure`
  in `hven_qp_seam_tests`: every attempt exactly singular, which no assembled IPQP
  system reaches -- the tier regularizes both blocks).
- `DenseSolveFaultInjector` (both backends; M8 dense gate) — `active`,
  `skip`, `scale`, `max_numerics`; read-outs `numerics_wounded`,
  `solves_wounded`. A WOUNDED DENSE FACTOR. Hooked in `SymmetricFactor::solve()`
  and `solve_single()` of both adapters, after the dense session's solve (the
  platform session's solves are never touched): once `skip` dense solves have
  passed untouched, the next one wounds the numerics it ran on -- the dense
  session's `(session_id, epoch)`, which names one set of numerics -- and every
  solve through those numerics from then on, refinement solves included, has its
  answer multiplied by `scale`: the answer a factor of `K / scale` would give, a
  broken factor no detector flagged. Up to `max_numerics` distinct sets are
  wounded (default 1, `-1` no limit); later numerics are healthy. THE WOUND
  MUST NOT CONTRACT for a refusal fixture: keep-while-falling refinement maps an
  answer's error `e` to `(1 - scale) e`, so `0 < scale < 2` is healed and tests
  nothing; the default `-1` (a sign flip) and any `scale >= 2` leave every
  refinement step no better than the last. A contracting wound has one use, and
  it is deliberate: telling WHERE a gate sits (on the first solve, or after
  refinement). WHY: after the M8 dense gate no correct dense factorization's
  answer misses the normwise backward error 1e-8 (design note
  `docs/notes/2026-11-m8-dense-gate-design.md` section 3), so every dense solve
  gate's refusal branch and its consumer's response is otherwise unreachable.
  FAITHFUL FOR every gate's verdict and the consumer's response: both read only
  the answers and `K`. NOT FAITHFUL FOR the factorization's own evidence --
  inertia, the detector's flag and the shift marker are the real `K`'s, which a
  real broken factor need not report; no fixture asserts on them under a wound.
  Consumers: the walk's shifted refusal (one wound: a suspect rung and recovery;
  every factor wounded: the exhausted ladder's terminal exit), the border path's
  shifted-K0 fallback to the eliminated path, and the border verdict gate's
  placement (`QpDenseArmWound.*` in `hven_qp_seam_tests`); the SSN tier's
  unshifted and shifted refusals and its proximal ladder
  (`SsnDenseSolveWound.*` in `hven_qp_seam_tests`); and the IPQP tier's dense
  solve check by site (`IpqpDenseSolveSeamTest.*` in `hven_qp_seam_tests`),
  which carried a private wound of its own in `ipqp_engine.cpp` from M8 DN-3a
  until this one replaced it. Both hooks are `#ifdef HVEN_TESTING` in the
  Apache-2.0 adapters (helper and call sites alike); no session file is
  touched, so no `notices/` entry.
- `InertiaQueryFaultInjector` (Accelerate) — `active`, `injected_rc`.
- `PardisoIparmObserver` (MKL) — `last_ordering_iparm`,
  `last_weighted_matching_iparm`, the per-knob did-the-write-execute pairs
  (including `max_refinement_*`/`pivot_perturb_*` for the two don't-write
  states), plus the unrelated `post_pardisoinit_*` fields
  (`post_pardisoinit_matrix_scaling_iparm`, `post_pardisoinit_cnr_iparm`,
  `post_pardisoinit_factor_mflops_request_iparm`,
  `post_pardisoinit_refinement_cap_iparm`,
  `post_pardisoinit_pivot_perturb_iparm`,
  `post_pardisoinit_factor_nnz_request_iparm`) described under "A canary
  for a design decision's backend-default premise" below. NOT a fault
  injector — see "A read-only variant" below.
- `ThreadCountObserver` (MKL) — `recorded`, `last_applied_num_threads`. Also
  a read-only observer rather than an injector, and the one that needs no
  deviation at all: it is taken purely at the adapter boundary. See
  "Observing what a backend call is about to apply" below.

The header compiles to **nothing** unless `HVEN_TESTING` is defined, so
`#include`-ing it from a normal build is provably inert — there is nothing
left for the preprocessor to keep. Each adapter's one call site checks its
injector with an `#ifdef HVEN_TESTING` guard:

```cpp
int backend_code;
#ifdef HVEN_TESTING
if (detail::testing::FactorizeFaultInjector::active) {
    backend_code = detail::testing::FactorizeFaultInjector::injected_backend_code;
} else
#endif
{
    backend_code = session_->factorize(A);
}
```

`HVEN_TESTING` is defined **target-wide, on exactly one CMake target**:
`hven_linear_seam_tests` (`tests/linear/CMakeLists.txt`; `hven_fault_injection_tests` before RS-6a), a standalone
executable that:

- recompiles the platform's own session TU (`pardiso_session.cpp` /
  `accelerate_session.cpp`) completely UNTOUCHED — no macro, no branch, the
  identical source the production `hven` library compiles;
- recompiles the platform's own adapter TU (`symmetric_factor_mkl.cpp` /
  `symmetric_factor_accelerate.cpp`) a **second time**, as its own object,
  with `HVEN_TESTING` defined;
- does **not** link `hven::hven`.

Not linking `hven::hven` is not just tidiness — it is required. Both this
target's freshly-compiled adapter object and `libhven.a`'s own object
define `hven::linear::SymmetricFactor`'s and `Factorization`'s methods;
linking both into one binary would be a duplicate-symbol error. The consequence is
also the point: the production `hven` library target, and every ordinary test executable
(which links it), never see `HVEN_TESTING` and are compiled exactly as they
would be if `fault_injection.h` and `hven_linear_seam_tests` did not
exist. `hven_linear_seam_tests` is registered with `gtest_discover_tests`
like every ordinary executable — it is a normal, separate ctest executable, not a
special-cased build step.

## Why several injection points, not one mechanism copy-pasted

The injectors are NOT interchangeable, and the difference is why each lives
where it does:

- **`InertiaQueryFaultInjector` (Accelerate) is faithful in every scenario.**
  `SparseGetInertia` is a side-effect-free query against an
  ALREADY-successful factorization. Overriding its return code changes
  nothing about the session's own state — only what the query is reported
  to have found. This is why `evidence_of()` in
  `symmetric_factor_accelerate.cpp` calls `SparseGetInertia` directly
  against `session.native_factorization()` (a getter `FactorSession`
  exposes for exactly this reason) rather than caching the result inside the
  MPL-derived session at `factorize()` time: keeping the call site in the
  adapter is what makes it interceptable at all without touching that file.

- **`AnalyzeFaultInjector` (both backends) is faithful in every scenario.**
  The failure is raised INSTEAD of the session's symbolic call and BEFORE the
  freshly built session replaces the live one, so a failed analysis leaves the
  engine exactly as it was — which is precisely what `analyze()`'s own contract
  promises on a real backend failure, and what makes the next `analyze()` an
  ordinary one. Nothing about an existing session is touched, because nothing
  about an existing session has been replaced yet at that point.

  The SQP's platform-solve retake sessions (M8 r2, `detail/kkt/kkt_factor.h`) are ordinary
  `SymmetricFactor`s, so arming it while K's own pattern is already analyzed fails exactly the retake session's
  analysis -- the scenario I1 of the r2 review names (a BackendError out of a retake must be a failed retake, not an
  escaped exception): `QpPlatformRetake.AFailedRetakeLeavesThePlatformNumericsDisarmed` (in place and by request, both
  tiers). Faithful for the same reason: the retake session is left as it was.

  It is read at a second site in each adapter (M8 review finding):
  the dense arm's fallback FORK, in place of the fork's symbolic phase and before
  the fork replaces anything. Faithful there for the same reason; it is the only
  way to reach that branch, which `factorize()` reports as `kBackendError` with
  `backend_code == kDenseFallbackAnalyzeFailed` instead of throwing
  (`DenseArmFallbackFault.AFallbackForkWhoseAnalyzeFailsIsReportedNotThrown`), and,
  under `kReport`, the fork of a `retake_on_platform()` after a flagged dense
  factorization kept its numerics: the failed fork drops them, so nothing is
  solvable after the failed call
  (`DenseArmFallbackFault.AFailedRetakeAfterAFlaggedFactorLeavesNothingSolvable`).

- **`FactorizeFaultInjector` (both backends) is faithful in ONE scenario only:
  a session that has never previously factorized successfully.** The injector
  SKIPS the real `session_->factorize(A)` call entirely rather than
  overriding its result, so the session's own `has_numerics_`/`epoch_` (both
  owned by the MPL-derived `FactorSession`, never touched by this hook) are
  left exactly as they were. On a session that has never succeeded, that
  means "still never succeeded" — indistinguishable from a real first-time
  failure for every observable the coverage test asserts (no epoch bump,
  `kUnavailable` inertia, refused solves/share). On a session that HAS
  previously succeeded, the same trick would be dishonest: the real session
  would still report `has_numerics() == true` underneath the fabricated
  failure, which does not match what a real refactorize failure does (real
  Pardiso invalidates `has_numerics_` *before* attempting phase 22,
  regardless of outcome). Testing that deeper "succeeded, then a later
  factorize fails" scenario faithfully would require either a hook inside
  the MPL session file or a fully virtual session interface — both
  considered and rejected (see "Alternatives considered" below). It stays
  **inspection-only**, exactly as the in-code factorize-failure disclosure already
  disclosed; the code comment at `FactorizeFaultInjector`'s declaration
  states this scope limit explicitly so a future editor does not assume more
  coverage than exists.

  The same injector is read at a second site in each adapter (M8): the
  dense arm's fallback, where an exactly singular dense attempt hands the
  factorization to the platform session. It is read there and not on the dense
  attempt, which stays real. It is faithful there in the same one scenario: the
  fallback session is a fresh fork on its first factorization
  (`tests/linear/seam/test_fault_injection.cpp`'s `DenseArmFallbackFault`). A reused
  fallback session that has succeeded before is outside that scope.

  The scope limit is not as narrow in practice as it first reads, because
  `analyze()` FORKS: every `analyze()` starts a fresh session. A consumer whose
  compute path is analyze-then-factorize — the interior-point engine's is —
  therefore reaches the injector on a never-succeeded session on every call,
  however many successful factorizations preceded it, so a test may establish
  real evidence first and still inject faithfully afterwards.

  M8 uses it OUTSIDE that scope, on purpose, and says so: a `KktFactor` keeps
  retained analyzed sessions and refactorizes into one when its pattern returns
  (`kkt_factor.h`, THE RETAINED ANALYSES), so the injected failure lands on a session
  that HAS succeeded (`tests/qp/seam/test_qp_retained_analyses.cpp`). What that test
  asserts is the `KktFactor`'s response, not the session's state: after a
  `kBackendError` outcome the adapter reports the same `(session_id, epoch)` whether the
  failure is real or injected (the epoch does not advance on a failure), and that stale
  pair is what the discard must remove. The numerics left underneath differ -- invalid
  after a real failure, the previous ones still inside the session after an injected one
  -- and the injected state is the stricter case: a stale pair that still solves is the
  hazard the discard closes.

## A read-only variant: observing internal state instead of injecting a fault

Not every gap this seam closes is a fault path. `PardisoIparmObserver`
(added for the ordering/weighted_matching write-nothing-by-default review
finding) covers a different kind of untestable claim: a
guarded write inside the MPL-derived session file
(`FactorSession::analyze`'s `if (cfg_.ordering.has_value()) iparm_[1] = …`
and its `weighted_matching` twin) that behaves identically whether the
guard is present or entirely deleted, for every observable a normal
plumbing test can reach — a solve is correct and counters read 1/1/1 either
way. The guard's own correctness was previously guaranteed by inspection
only, exactly like `FactorizeFaultInjector`'s deeper scenario above.

The fix is structurally the same seam, used for observation rather than
injection, in two layers. At the BOUNDARY: `SymmetricFactor::analyze()` (MKL
adapter), under `#ifdef HVEN_TESTING`, records what
`FactorSession::ordering_iparm()` / `weighted_matching_iparm()` actually
returned right after a REAL, unmodified `analyze()` call — those two accessors are themselves ordinary,
unconditional, non-test-gated `FactorSession` API (like `num_pos_eigs()`
and friends), so adding them is production surface, not a test hook; only
the act of recording their result into `PardisoIparmObserver` is
`HVEN_TESTING`-gated. `tests/linear/seam/test_fault_injection.cpp`'s
`PardisoIparmObservation` suite then asserts:

- at default `Options`, the recorded values equal a FRESH, independent
  `pardisoinit()` call made directly in the test (never a literal
  constant — see the test file's own comment on why hven's actual MKL
  version currently makes `iparm[1]`'s default coincide with one of the
  three non-default `Ordering` values, which would make a naive "assert
  != some literal" check meaningless on this box);
- at each non-default value, the recorded value equals the amendment's own
  fixed contract constant (`Ordering`: 0 / 2 / 3; `weighted_matching`: 1),
  which is a spec commitment, not a version-fragile assumption, so a literal
  is correct there.

And at the WRITE SITE, for the half the boundary cannot reach: the
`*_was_written` / `*_written_value` fields described under "the sanctioned
deviations" above. The default case asserts both flags FALSE — the write did
not execute — and each non-default case asserts its own flag TRUE with the
value, so the FALSE assertions cannot pass for want of an observable. This is
what makes the ordering half's coverage version-independent instead of
contingent on the linked MKL's `pardisoinit` default differing from the
option's value.

Mutation-checked: inverting either `if` guard in `pardiso_session.cpp` makes
the corresponding default-case `PardisoIparmObservation` assertion fail while
every other test in the suite (including the plumbing tests in
`test_symmetric_factor.cpp`) keeps passing — confirming this observer, and
only this observer, is what gives the don't-write-by-default rule executable
teeth. On the MKL currently linked, the assertion that catches it is the
`*_was_written` one and not the value comparison, which is precisely why that
field exists.

## Observing what a backend call is about to apply

`ThreadCountObserver` (MKL) is the seam's simplest use and the one that
takes no deviation whatsoever: both of its records are made in the adapter
(`symmetric_factor_mkl.cpp`), in the shared `run_solve` bodies, immediately
before the session's own `solve()` is called, and both read the count
through `FactorSession::config()` — ordinary, unconditional, non-test-gated
session API. Only the recording is `HVEN_TESTING`-gated.

It exists for `SymmetricFactor::set_threads`, whose contract is that a
mid-life thread change reaches SUBSEQUENT backend calls without rebuilding
the session or dropping the symbolic analysis. The second half of that is
plain public-API coverage (`test_symmetric_factor.cpp`'s
`ANewThreadCountKeepsTheAnalysisTheSessionAndTheNumerics`: session id,
epoch, analyze counter, and a working refactorize/solve after the setter).
The first half has no public observable at all — a thread count is licensed
to reassociate arithmetic, not to change a result, and MKL exposes no query
for the thread-local override in force. `SymmetricFactor::threads()` does
read a live session's STORED count back (it reads through to the session, so
a co-owner's `set_num_threads` is visible through it), but a count that is
stored is not a count that was APPLIED: nothing outside reports what a backend
call actually ran at, which is the whole of what this observer records. So
without it the first half would rest on inspection.

What it deliberately does NOT cover, and why that is acceptable: the final
link, from the session's stored count to `mkl_set_num_threads_local`, is one
unconditional line inside the MPL-derived session file (a `MklThreadScope`
constructed in `FactorSession::run_phase`; since M6 the CLASS itself
lives in the Apache-2.0 header `include/hven/detail/linear/thread_scope.h`, and
only its use site is in that file). Reaching in there would be a deviation bought
for a line that is already covered from the outside by
`test_symmetric_factor.cpp`'s
`APerInstanceThreadCountRestoresTheCallersOwnThreadLocalOverride`, which
proves the scope engages and restores around a real backend call. The
boundary carries everything else, so the boundary is where it stays.

## How to use it for a new fault path

1. Confirm the fault path lives in an Apache-2.0 file this repository wrote —
   an adapter file, or a layer above it such as the IPQP tier — and not a
   session file (MPL-2.0). If the failure can only be reached from inside the
   session, this convention does not apply as-is — raise it rather than
   improvising a session-side hook.
2. Add a small `static inline`-member struct to `fault_injection.h`, guarded
   by `#ifdef HVEN_TESTING`, following the two existing ones' shape — or, if
   the consumer lives above the linear layer, to that layer's own seam header
   on the same terms (`hven/detail/qp/ipqp/ipqp_fault_injection.h` is the worked
   example; do not put a consumer's injector into a lower layer's header).
3. Wrap the ONE call site with the same `#ifdef HVEN_TESTING` / `active`
   check pattern shown above. Keep the branch as small as the two existing
   ones — a local variable substitution, not a re-implementation of the
   surrounding logic.
4. Add the test to `tests/linear/seam/test_fault_injection.cpp` (or a sibling
   file compiled into the same target), gated by whichever platform macro
   selects the right backend (`#if !defined(__APPLE__)` / `#if
   defined(__APPLE__)` — the same guard the two existing halves of that file
   use).
5. State explicitly, in both the injector's doc comment and the test, what
   scenario the injection is and is NOT faithful for. An injector that skips
   a real call is faithful only where the skipped call's absence is
   indistinguishable from a real failure on every observable being asserted
   — work that out per fault path, do not assume it transfers.

## A second seam, one layer up: the IPQP tier's inertia read

`hven/detail/qp/ipqp/ipqp_fault_injection.h` is the same convention applied above
the linear layer, and it is the first use of it outside `linear/`. It declares
five `static inline` structs under `hven::detail::testing`, entirely
guarded by `#ifdef HVEN_TESTING`:

- `IpqpInertiaEvidenceInjector` — `active`, `on_iteration_reads`,
  `on_final_read`, `skip_first`, `max_injections`, `evidence`, `injections`.
  Substitutes the `hven::linear::InertiaEvidence` the interior-point QP tier
  *reads* for a factorization that really ran. The factorization itself is
  untouched: the backend session, the factor and `KktFactorization::info()` are
  all exactly what the real call produced. `skip_first` and `max_injections`
  together make an injection WINDOW (M6): a fault injected
  forever can only ever be observed at a terminal state, so a window is what
  lets a fixture pin what the tier does AFTER the reading comes good again —
  which quantity a recovery step was built from, how many factorizations a
  bounded re-route spends before it gives up.
- `IpqpInertiaReadObserver` — `active`, `reads`, `final_reads`, `last`,
  `last_final`, `last_injected`. NOT an injector; a read-only observer, the
  `PardisoIparmObserver` arrangement one layer up.
- `IpqpFirstIterateObserver` (M6) — `active`, `captures`, and a verbatim
  copy of the first iterate's `x/s/ye/yi/zl/zu` plus its `mu`. NOT an injector.
  `IpqpResult` publishes only the FINAL iterate, so the staged-split ingest
  proof could compare two stagings only through a zero-repair invariant; with
  the first iterate in hand the pin is bitwise. FAITHFUL without qualification:
  it copies state the solve really holds and changes nothing.
- `IpqpStepObserver` (M6) — `active`, `steps`, `min_step_inf`,
  `res_at_min_step`, `met_target_at_min_step`, `last_step_inf`, `last_res`.
  NOT an injector. Gate 9's per-step form. WHAT IT MEASURES (as corrected in review): the EXECUTED iterate update — `max` over the primal blocks
  scaled by the step's own `alpha_p` and the dual blocks scaled by `alpha_d`,
  exactly the quantity `w.x += alpha_p * w.dx` and its five siblings apply —
  beside the regularized residual at the iterate the step was taken from, and
  the WHOLE stopping rule's verdict there (§5.5's warm-trust guard included).
  The raw Newton direction would not establish the fixed-point property at all:
  a collapsing `alpha` with a large `d` is a vanishing update that a
  direction-norm pin passes. Measured on the six fixtures, min `||alpha d||inf`
  runs 2.5e-07..2.6e-05 against a `1e-12` floor. WHAT IT DOES AND DOES NOT
  CATCH, measured: a build with the step scaled by `1e-16` fails the pin on all
  six fixtures, while the mechanism-4 mutation T4b ran (`build_rhs(rho_sched +
  rho_dem, …)`) does NOT — re-measured under the executed-step form, its
  smallest update on those six is 4.9e-07, so that freeze shows as a budget
  escape with ordinary-sized steps, not as a vanishing one. The pin covers the
  vanishing-step class only, and `IpqpStepObserver`'s own doc comment says so.
- The IPQP tier's dense solve check is wounded through the linear layer's
  `DenseSolveFaultInjector` (above; `IpqpDenseSolveSeamTest.*`). Its private
  `IpqpDenseSolveInjector` (M8 DN-3a), which multiplied every solve of a
  `solve_system` call inside a window by `scale`, was replaced by it later:
  the adapter's wound persists over the numerics rather than a call, which is
  what a broken factor does, and the four site fixtures read as before.

Both T9 observers hang off their own `#ifdef HVEN_TESTING` call sites in
`src/qp/ipqp/ipqp_engine.cpp` rather than riding `evidence_for_read`: they observe
different facts at different points in the iteration, and guarding the call
site as well as the body is what keeps the production build free of even an
empty call.

**Why a second header rather than a row in `fault_injection.h`.** That file is
the LINEAR LAYER's seam — everything in it lives in
`hven::linear::detail::testing` and is consumed by the two backend adapter TUs.
This one is consumed by `src/qp/ipqp/ipqp_engine.cpp` and is about the tier's own
reading of an already-computed factorization, not about a backend call. A
`hven` injector inside a `hven::linear` header would make the linear
layer's seam header depend on a consumer above it. The CONVENTION is the shared
thing, and it is followed exactly.

**The per-thread contract (FIX-ROUND 1).** Every piece of `QpWalkObserver`
state has THREAD storage duration. The reason is not tidiness: with
process-global state, two overlapping instrumented `QpEngine::run` calls share
one arming flag, one solve counter, one record buffer and one current-record
pointer, so one solve can push into the other's buffer, disarm the other's
capture, or leave `current` pointing at a stack record belonging to the other.
That is an unsynchronized data race, which is undefined behaviour, and undefined
behaviour is not something the hooks' own read-only discipline can recover — so
before this change the honest answer to "can a hook alter a CONCURRENT solve's
behaviour?" was **yes**. Per-thread storage makes it no. `QpEngine`'s own header
contract (one engine is used sequentially) is what makes per-thread the right
granularity: an engine is never shared across threads, so a thread's observer
describes exactly the solves that thread ran.

What that obliges a fixture to do: **arming, `reset()` and reading `records` are
all per-thread**, and a thread that captures must copy its records out before it
exits — the storage is gone when the thread ends, and no other thread can reach
it. `QpWalkSeam.TwoEnginesOnTwoThreadsOneArmedOneNot`,
`...TwoEnginesOnTwoThreadsBothArmed` and `...ArmingOnOneThreadIsInvisibleOnAnother`
run the case: two engines, two threads, problems of deliberately different widths,
each thread's answer compared bit for bit against its OWN single-threaded
unobserved baseline, each thread's solve counter required to read 1 (a shared one
would read 2), and each armed thread's trace required to be complete and to
contain only records its own problem could have produced.

**FIX-ROUND 2 forces the overlap those two fixtures are about.** As written in
FIX-ROUND 1 they only CREATED two threads close together, and a valid scheduler
may run them one after the other — each pre-fix worker resetting, solving,
copying out and resetting again before the other starts, with every assertion
passing on the broken observer. Both threads now block at a two-party start gate
until both have built their problem and constructed their engine, and the
problems are 96 and 48 variables rather than 24 and 2, so the solve the gate
releases them into lasts long enough (milliseconds, in both configurations) for
the two `QpEngine::run` calls to be in flight together.

**What that still cannot promise, stated plainly.** The defect is a DATA RACE on
process-global state. A data race is undefined behaviour, and no ordinary
assertion can promise a particular symptom from one: on the PRE-fix observer
these two fixtures are probabilistically red, not deterministically red. The
gate makes the racing case HAPPEN; it does not make the consequence of the race
deterministic. `...ArmingOnOneThreadIsInvisibleOnAnother` is the deterministic
arm of the same claim — thread creation orders the main thread's arming before
the worker's read — and it depends on no scheduling luck at all.

**There is no ThreadSanitizer preset in this tree.** `CMakePresets.json` carries
`linux-clang-release`, `linux-clang-debug`, `linux-clang-coverage`,
`macos-clang-release` and `windows-clang-release`, and nothing under `cmake/`
adds `-fsanitize=thread`. The fixtures therefore run under the ordinary two
configurations and assert the OBSERVABLE consequences of separation rather than
a sanitizer verdict. Said here rather than left to be inferred by a reader who
expects one. **REGISTERED for the milestone close (FIX-ROUND 2): add a TSan
preset and run this seam's suite and the concurrent-solve suites under it.**
Deliberately not done in this round — a new preset is a build-configuration
change with its own gate evidence, and it is the only thing that would turn the
two fixtures above from probabilistically red into certainly red on a
regression.

**One record per pass, QUALIFIED.** The scope's destructor emits on every exit
the loop body has, so the count of records equals the count of passes ENTERED —
for a capture that was not TRUNCATED (`max_records` reached:
`QpWalkObserver::truncated`) and in which every record's storage was
successfully allocated (`QpWalkObserver::allocation_failed`). Both flags are
reported, and a measurement that asserts the per-pass correspondence must check
both. The earlier unqualified wording was wrong in exactly those two cases.

**Registered, not fixed here: every OTHER observer and injector on this seam
still carries the process-global pattern.** Checked as part of FIX-ROUND 1 and
recorded so it is not rediscovered as a surprise. `IpqpInertiaEvidenceInjector`,
`IpqpInertiaReadObserver`, `IpqpFirstIterateObserver` and `IpqpStepObserver`
(`hven/detail/qp/ipqp/ipqp_fault_injection.h`), and `FactorizeFaultInjector`,
`AnalyzeFaultInjector`, `DenseFactorizeFaultInjector`, `DenseSolveFaultInjector`,
`InertiaQueryFaultInjector`,
`PardisoIparmObserver` and
`ThreadCountObserver` (`hven/detail/linear/fault_injection.h`), all declare their
state as `static inline` with no `thread_local` and no synchronization. None of
their fixtures runs two instrumented solves concurrently today, so none is
racing in practice; the exposure is identical in kind to the one fixed here and
would become real the moment a concurrent fixture is written against any of
them. Deliberately left alone in this round — a behaviour-neutral storage-class
change to five fault injectors is its own task with its own P-SYM evidence.

**THE VERDICT SITES READ THEIR EVIDENCE ONCE (FIX-ROUND 2).** Both of them —
`eliminated_candidate`'s and `border_inertia_verdict`'s — used to call
`factor.inertia()` twice on a pass: once for the production verdict and once for
the trace. On MKL that is a reread of fields the session already cached, but
Accelerate's accessor makes a genuine, independently fallible `SparseGetInertia`
call, so the second call was a BACKEND QUERY the seam had added, and the trace
could in principle record evidence other than the evidence the gate compared. It
is now one call into a local that both consumers read, inside the
`#ifdef HVEN_TESTING` arm, with the `#else` arm carrying the production
statement verbatim. **The COUNT of backend inertia queries is not observable
from any existing seam in this tree** — `InertiaQueryFaultInjector` substitutes
a return code and carries no counter, and it is Accelerate-only — so that count
is not asserted by a fixture; the single-read property is asserted BY
CONSTRUCTION, and the construction is two `#ifdef` arms with one textual
`inertia()` call each. Inventing a counting seam for it was considered and
rejected as out of proportion to the claim.

What IS asserted, by
`QpWalkSeam.TheBackendsInertiaAccessorAnswersTheSameThingTwiceOnThisPlatform`,
is the premise the traces taken under the old two-call form rest on: on the
backend this build links, two successive `inertia()` calls on one factorization
agree in every field, so those traces' inertia columns equal the evidence their
walks' verdicts were computed from and no re-trace is owed. That is a
measurement on THIS platform and is explicitly not a claim about Accelerate,
where the second call is a real query that can fail on its own.

**It needs no deviation, and adds no `notices/` entry.** The hook is ONE
function (`evidence_for_read`) in `src/qp/ipqp/ipqp_engine.cpp` — an Apache-2.0 file
this repository wrote — at the single line where the tier reads
`KktFactorization::inertia_evidence()`. No session file is touched and nothing
MPL-derived is involved, so the two sanctioned inside-the-session-file
deviations listed above are still the only two. Every reading the tier acts on
(the inertia gate's, the Wächter–Biegler ladder's, and the §2.2 item 4
certification read's) passes through that one function, which is what makes one
hook sufficient; the `final_read` argument separates the two KINDS of read
because §2.2 gives them different policies.

**Why it is needed.** M6 task 4 could pin neither terminal inertia state the
IPQP specification's evidence-failure policy is written for:

- a terminal **PERTURBED**-pivot report — MKL's static pivot perturbation fires
  on matrices the ladder's own `delta` growth resolves before any terminal
  reading, so no legal subproblem reaches the ladder's ceiling still perturbed;
- an `InertiaEvidence::State` other than `kObserved` — no MKL path declines to
  report inertia at all, and the `kUnavailable` case the specification names is
  an **Accelerate** path. Under CLAUDE.md §6's never-fabricate rule that arm
  stays UNOBSERVED until real Mac hardware runs it; what the seam pins is the
  POLICY the tier applies when it is told that state, which is a different and
  checkable claim.

Without the seam, §2.2's evidence-failure policy — a step at a conservative
`rho` floor plus a whole-solve certificate downgrade — is code no fixture can
reach.

**What it is deliberately NOT able to do.** It cannot fake a FAILED
factorization. That state is read off `KktFactorization::info()`, which this
injector does not touch, and faking it here would produce a scenario no backend
can present: a successful factor whose status says otherwise. The
failed-factorization path keeps its own seam one layer down
(`FactorizeFaultInjector`), and the tier's classification reads the two apart
(`InertiaRead::kFactorFailed` vs `kUnreadable`) precisely because §2.2 gives
them different remedies.

**Faithfulness is per scenario, not per injector, and the two halves differ.**
The convention's rule ("state explicitly what scenario the injection is and is
NOT faithful for") applies here as it does one layer down:

- **`kQueryFailed` / `kUnavailable` are faithful end to end.** The scenario IS
  "a real factor whose inertia could not be reported", so leaving the factor
  untouched and changing only what the query returns reproduces it exactly.
- **An OBSERVED reading with different counts, or carrying a perturbed-pivot
  report, on a factor that is really convex and really unperturbed, is NOT a
  backend end-to-end witness.** That evidence is deliberately inconsistent with
  the factor the tier holds, which no backend would produce. Those fixtures are
  POLICY AND CLASSIFICATION witnesses — they pin what the tier does with a
  reading of that shape (its class, its census bucket, its effect on the
  certificate) — and they say nothing about whether a backend correlates
  evidence with factors correctly. Whether MKL ever reports a terminal
  perturbed reading at all remains, as recorded above, unreachable from any
  legal fixture.

**The target**: `hven_qp_seam_tests` (`tests/qp/CMakeLists.txt`; `hven_ipqp_seam_tests` before RS-6a), a standalone
executable on exactly the same terms as `hven_linear_seam_tests` — it
recompiles the tier's own sources plus the transitive closure they need
(`ipqp_engine.cpp`, `ipqp_kkt_layout.cpp`, `kkt_factorization.cpp`,
`sqp_options.cpp`, `ledger.cpp`, `pattern_hash.cpp`, `enum_names.cpp`, and the
platform's session + adapter TUs) with `HVEN_TESTING` defined target-wide, and
does **not** link `hven::hven`. Its tests live in `tests/qp/seam/test_ipqp_seams.cpp`
and it is registered with `gtest_discover_tests` like every other ctest
executable.

**Cost to the production build: measured zero.** `src/qp/ipqp/ipqp_engine.cpp` was
compiled twice from the same path with the project's own Release command — once
as shipped, once with the `#include` and the `#ifdef HVEN_TESTING` block
textually removed — and the two objects are **byte-identical** (388864 bytes,
`cmp` clean, re-verified 2026-09-01 after M6 changed this TU
again (R1 completion: `evidence_for_read`'s result now also feeds the
`ipqp.iter` trace, an unconditional call outside the `#ifdef` block, so the
byte count moved but the seam's own claim did not); clang 22.1.8, the
project's own Release command for this TU, compiled twice from the same path
so no embedded source path can differ. The recorded size moves with the TU --
343336 bytes at the T5 measurement, 346344 at T4b round 1, 346696 at T4b's
subsequent rounds through M6 -- and what the check asserts
is the CMP, not the number).
`nm -C libhven.a` reports no `IpqpInertia*` symbol. The production library and
every ordinary executable are therefore exactly what they would be if this seam did not
exist.

## A third seam, on the ACTIVE-SET WALK: the per-minor observer

`hven/detail/qp/walk/walk_trace.h` is the same convention applied to
`QpEngine`'s primal active-set walk, and it is the READ-ONLY variant of it
throughout — there is no injector in this file and nothing in it can change a
decision. It declares, entirely under `#ifdef HVEN_TESTING` and in
`hven::detail::testing`:

- `QpWalkObserver` — `active`, `solves`, `capture_solve`, `max_records`,
  `truncated`, `allocation_failed`, `records`, plus the per-solve block
  (`capturing`, `solve_index`, `warm`, `n`, `me`, `mi`, `max_iter`,
  `incoming_ws_signature`, `incoming_ws_size`, `exit_status`), the `current`
  record pointer and the `eqp` scratch (`QpWalkEqpEvidence`). Static, like every
  other observer on this seam, because the engine is reached through a deep call
  chain and a fixture reads what it recorded after the solve returns — and, since
  FIX-ROUND 1, **`thread_local`**, for the reason set out under "The per-thread
  contract" below.
- `QpWalkMinorRecord` — ONE MINOR ITERATION: the minor index; which branch of
  the walk it took (`QpWalkAction`, which enumerates every `continue`, every
  `break` and the fall-through step, so a reader never has to infer an action
  from the fields around it); the constraint's identity and SIDE; for a drop,
  the ROUTE (`QpWalkDropRoute`: the Dantzig multiplier rule or §4b's
  zero-multiplier probe); `alpha`, `p_inf`, `dx_inf` and the loop's own
  `step_tol`; the ratio test's UNCAPPED minimum and its exact multiplicity;
  the multiplier that drove a drop with the tolerance it was compared against,
  the best violation in the candidate set and the candidate/tie counts;
  whether the step was a negative-curvature RIDE; whether the loop counted the
  pass as degenerate; how many rows `refresh_shifts` admitted inside the pass;
  the working-set SIZE and a 64-bit ORDER-INDEPENDENT SIGNATURE before and
  after; and two cheap norms of the iterate the pass began at. FIX-ROUND 1 adds
  the fields that separate WHY from WHAT: the MAIN pass's inertia verdict with
  the backend's own triple, its derived-zero flag, its perturbed-pivot count and
  the gate's expected inertia; which linear-algebra path produced the direction
  (`QpWalkEqpPath`), whether border mode was entered, whether K0 was rebuilt
  afresh, whether the stack was latched or marked for rebuild, the live border
  dimension and the call's own refinement count; per-pass counter deltas;
  whether §4c's curvature gate was reached and whether it fired, with the
  quotient, its threshold, and pTHp and pTp separately; a GRANULAR ride outcome
  (`QpWalkRideOutcome`, which names the retained-nullspace veto, the flat-slope
  veto and the descent-vs-release-feasibility disagreement that
  `QpEngine::RideOutcome` folds into one `kDeclined`) with the slope, the
  leaving component and both tolerances; on a post-drop pass the released
  constraint's identity and side, `p[released]`, the signed component along it,
  and g^T p; the Dantzig rule's candidate set (`QpWalkDropCandidate`, identities
  and violations only — a predicted post-drop inertia per candidate would need
  one extra factorization each and is deliberately NOT computed); the effective
  primal/dual regularization; and the unregularized free-block stationarity
  residual with its scale and the active-row/equality/pinned-bound residual.
  None of it factorizes or solves anything: it is read from values the loop
  already holds, or computed by a mat-vec into storage the loop never reads.
- `QpWalkMinorScope` — an RAII scope declared at the top of the loop body whose
  DESTRUCTOR emits the record. One declaration therefore covers every exit the
  body has, and a path added later cannot silently stop recording. It holds the
  `QpCounters` by CONST reference — it differences `shift_adds` and, since
  FIX-ROUND 1, `factorizations`, `eqp_refine_steps`, `border_refine_steps`,
  `verdict_refine_steps` and `schur_updates` across the pass — so "this scope
  cannot touch a counter" is a property of the type rather than a promise in a
  comment. Its `push_back` is wrapped in a `try`/`catch`: a throwing allocation
  inside a destructor during unwinding would call `std::terminate`, so the
  failure is swallowed and reported through `QpWalkObserver::allocation_failed`
  rather than allowed to end a solve that would otherwise have completed. That
  is a claim about THE RECORD STORE AND NOTHING WIDER (narrowed in FIX-ROUND 2):
  other observer-only work allocates too — the residual hooks' temporaries and
  the drop rule's copied-and-sorted candidate vector — and a `bad_alloc` thrown
  there propagates like any other allocation failure in the engine. The seam is
  neutral on a failure of the record store; it makes no general no-throw promise
  over every temporary a hook builds. Its
  `snapshot_eqp()` copies the `eqp` scratch into the record the instant the
  walk's OWN `eqp_candidate` returns, before §4b's zero-multiplier probe can
  re-enter the same verdict site for a hypothetical working set and overwrite
  it.
- `qp_walk_ws_signature` / `qp_walk_ws_size` / `qp_walk_token` / `qp_walk_mix`
  — the signature is the sum of SplitMix64-mixed member tokens, which is
  order-independent because addition is commutative and members are unique. A
  token carries the identity in its high bits and the SIDE in its low three, so
  a row `k` never collides with a variable `k` and a variable at its lower bound
  is a different member from the same variable at its upper one. That last
  property is what makes a lower/upper ping-pong visible as a signature change
  rather than as a fixed point.

**Why it is needed.** `QpEngine` has no trace sink at all. Its finest public
instrument is the per-SOLVE `Ledger` record — one `QpCounters` per subproblem —
so the finest public granularity is the subproblem and never the minor. M7
M3a addendum F read exactly that instrument on STEENBRB and YORKNET at
`trust_region_initial = inf` and found the first QP spending its whole iteration cap (4680
and 2560 minors) in what the counters describe as long degenerate active-set
churn. Its formal verdict was MIXED and **cycling proper — a working set
revisited — was not shown**, because SIX different mechanisms produce those same
counters and a per-solve aggregate cannot separate them: zero-multiplier probes
(which `ws_drops` merges with Dantzig drops), an immediate drop and re-add of
the bound just admitted, lower/upper tolerance ping-pong on one fixed or
near-fixed variable, a long crawl through DIFFERENT sets built from the same few
variables, negative-curvature ride blockers (folded into `ws_adds` by that
field's own doc), and a warm working-set hand-off between majors replaying the
same stall. Separating them needs the per-minor record; the addendum registered
the instrument, in these words, as "an `HVEN_TESTING`-gated per-minor
working-set signature on CLAUDE.md §8's test-seam convention".

**Where the hooks go, and why there is no single one.** All of them are in
`src/qp/walk/walk_engine.cpp`, an Apache-2.0 file this repository wrote: the walk loop
(the scope, the action of each branch, the ordinary step's own reading, and —
since FIX-ROUND 1 — the verdict snapshot, the regularization, the residuals, the
released constraint and the curvature gate), `drop_worst`,
`probe_zero_multiplier_drops`, `ride_negative_curvature`, `ride_sign`,
`ratio_test`, and the four EQP-candidate sites (`eliminated_candidate`,
`border_candidate`, `border_solve_or_fall_back`, `border_inertia_verdict`) plus
`rebuild_k0`. There is no ONE function every fact passes through — that is what
distinguishes this seam from `evidence_for_read`, where one hook was enough —
because the facts are produced at four different decision sites and the
functions' signatures are production surface this seam does not touch. The four
outside the loop write through `QpWalkObserver::current`, which the scope sets
and clears, so a hook can never dereference a null record or write into a pass
that is not being recorded.

**It needs no deviation, and adds no `notices/` entry.** No session file is
touched and nothing MPL-derived is involved, so the two sanctioned
inside-the-session-file deviations listed above are still the only two. CLAUDE.md
§6's boundary preference is satisfied on its own terms rather than waived: the
facts recorded here — which branch a minor took, which side of which constraint
it acted on, by which drop route, and what the working set was at that moment —
live inside one iteration of one loop and leave no trace outside the function
producing them. That is the case §6 names when it says a fact a boundary
observation cannot reach is a reason to deviate from the boundary, not a reason
to look away; here the "deviation" is only that the hook is deeper inside an
Apache-2.0 file, which is not a deviation at all.

**Why the `#include` is in `walk_engine.h` rather than in `walk_engine.cpp`.**
Stated here because it is unusual and because a future reader will otherwise
move it. `src/qp/walk/walk_engine.cpp` carries an `assert()` ABOVE the walk loop, and
`assert` materializes `__LINE__` as an immediate operand in a Debug object. An
`#include` at the top of that TU would move that immediate, so the production
Debug object would differ in its INSTRUCTION STREAM — a difference P-SYM
classifies correctly as `__LINE__`-class noise, but a text difference all the
same. Including from the header the TU already includes adds no line to the TU,
and every `#ifdef HVEN_TESTING` block in the `.cpp` sits BELOW that `assert`, so
the instruction stream cannot move. `walk_engine.h` itself contains no `assert`,
no `throw` and no other `__LINE__`-bearing construct. The cost of the wider
inclusion is zero by construction: without `HVEN_TESTING` the header's entire
body is `#ifdef`-ed away.

**What the placement does NOT buy, measured rather than assumed.** It does not
make the Debug object byte-identical, and an earlier draft of this section said
it did. `walk_engine.h` gains a line, so the DWARF line programme of every inline
function defined below the insertion point moves, and the three production
objects that include that header differ in bytes for that reason alone. The
measurement is in `docs/notes/data/2026-09-m7-w2-m3b-minor-trace/gates/psym-derivation.txt`
and the narrowed claim is the one below.

**The target**: `hven_qp_seam_tests` (`tests/qp/CMakeLists.txt`; `hven_qp_walk_seam_tests` before RS-6a), a standalone
executable on exactly the same terms as the two above — it recompiles the walk's
own sources plus the transitive closure they need (`walk_engine.cpp`,
`kkt_factor.cpp`, `kkt_factorization.cpp`, `dense_symmetric_factor.cpp`,
`ledger.cpp`, `pattern_hash.cpp`, `enum_names.cpp`, and the platform's session +
adapter TUs) with `HVEN_TESTING` defined target-wide, and does **not** link
`hven::hven`. Its tests live in `tests/qp/seam/test_qp_walk_seam.cpp` and it is
registered with `gtest_discover_tests` like every other ctest executable.

**What the tests have to prove, and it is not "the observer records
something".** Three things, on six cases — three fixtures (a degenerate vertex
with a zero multiplier, a linearly DEPENDENT working set, and a 24-variable
box-and-rows problem) each run cold and again from a deliberately WRONG seeded
working set, because a cold walk on these problems only ever ADDS and every
assertion about a drop would otherwise pass vacuously:

1. **NEUTRALITY.** With the observer attached, the returned status, x,
   `lambda_e`, `lambda_i`, `z`, `bound_state`, `ineq_active`, `tr_active` and
   every `QpCounters` field are identical to the unattached run — the floats
   compared as BIT PATTERNS, and the counters both field by field (so a failure
   names the quantity) and by `memcmp` over the whole object (so a field the
   list forgets cannot slip through). Asserted on the warm RE-SOLVE as well —
   over every multiplier, the status and the membership, not x and the counters
   alone — because an observer that perturbed border state would show up there
   and nowhere else. Asserted again under CONCURRENCY, per the per-thread
   contract above. This is the whole licence for using the instrument to take a
   measurement whose identity gate is a committed counter row.

   The whole-object `memcmp` arm ignores PADDING, and that is a repair rather
   than a relaxation. Padding is not part of a counter's value, is not required
   to be carried by memberwise assignment, and is not required to agree between
   two objects built on different stacks — which is exactly what the concurrency
   fixtures compare. The padding offsets are determined at RUNTIME, by poisoning
   two buffers with different bytes and default-initializing a `QpCounters` in
   each: the offsets that still differ are the ones no field owns. The
   forgotten-field power is unchanged and is itself asserted — the non-vacuity
   test drives the masked comparison and additionally requires the mask to be
   neither empty (which would mean the arm is back to comparing stack residue)
   nor most of the object. Before this, the arm passed by luck of stack layout;
   it demonstrably failed once the two sides came from different stacks.
2. **FAITHFULNESS** against the loop's own public counters: exactly one record
   per `minor_iters`, numbered from zero, none of them `kUnset`; the
   `degenerate` flags summing to `degenerate_steps`; additions to `ws_adds` and
   `ws_adds_bound`; drops to `ws_drops` and `ws_drops_bound`; `ratio_tied > 1`
   to `ratio_ties`; `drop_tied > 1` to `drop_ties`; `kSuspectEscalation` to
   `suspect_escalations`. The working set one minor ends with is the set the
   next begins with, and the SIZE ARITHMETIC of each pass is asserted exactly —
   with the homotopy's own `shift_adds` term in it, since `refresh_shifts` is
   the other way the set grows and an inequality would have hidden that.
3. **THE SIGNATURE** is order-independent, side-sensitive and
   identity-sensitive, with the empty set hashing to zero, so "nothing pinned"
   is not a hash of nothing.

**Cost to the production build: measured, and stated as three separate
properties because they do not all hold in both configurations.** All 42 objects
of `libhven.a` were compared against the commit before this seam landed, both
arms built in one build directory at one absolute path with `CCACHE_DISABLE=1`.

* **Release** — all 42 objects are **BYTE-identical**, so the instruction,
  relocation and symbol properties hold trivially. P-SYM reports 0 differing
  objects over its 146-object capture universe.
* **Debug** — 39 of 42 are byte-identical. The three that are not are exactly
  the production TUs that include `walk_engine.h` (`walk_engine.cpp`,
  `sqp_solver.cpp`, `ipqp_engine.cpp`), and for each of them, measured one
  property at a time: the **instruction stream is identical** (118072, 118293
  and 87238 disassembly lines), the **symbol table is identical** (3963, 4334
  and 3027 entries), and the **relocation records are identical** — on two of
  them outright, and on `walk_engine.cpp.o` outside `.rela.debug_line`, where the
  3033 differing records have the same symbol, the same type and the same
  addend and differ only in the offset they point at, because the `.debug_line`
  programme they index into grew. P-SYM likewise reports 0 differing objects.
  **The Debug byte difference is debug information and nothing else.**

**FIX-ROUND 1 re-derives all of the above**, because it changes
`src/qp/walk/walk_engine.cpp` and grows `walk_trace.h` again. Its declaration and
its transcripts are in
`docs/notes/data/2026-09-m7-w2-m3b-minor-trace/gates-fix1/`, and the form of the
Debug claim changes: instead of "identical instructions, identical symbols and
identical relocations", which is evidence for "debug information only" without
being closed over the bytes it does not look at, the check hashes EVERY
NON-DEBUG SECTION of every library object before and after and FAILS on any
difference. That fails closed — a changed `.rodata`, unwind datum or padding
byte cannot pass it — and it is run as a guard over all 42 objects in BOTH
configurations, not only over the Debug movers.

`nm -C libhven.a` reports no `QpWalk*` symbol and no `detail::testing` symbol in
either configuration. The numbers above are the derivation in
`docs/notes/data/2026-09-m7-w2-m3b-minor-trace/gates/psym-derivation.txt`, which
was written before the gate chain ran and is what that chain's declared
expectations were transcribed from.

## A fourth seam, on the active-set walk's CERTIFICATE: an injector

`hven/detail/qp/walk/certificate_seam.h` (M7) is an INJECTOR on
the same terms as the walk observer above: declared entirely under
`#ifdef HVEN_TESTING`, included only from inside `walk_trace.h`'s own
`#ifdef HVEN_TESTING` block, per-thread, and exercised only by
`hven_qp_seam_tests`. `QpCertificateSeam` holds an `armed` switch, the
presented `x` and `z`, a `presentations` count and the effective `dual_regularization` /
`feasibility_tol` the certificate ran under; `qp_certificate_present` is its one hook.

**Where, and what it replaces.** One call in `src/qp/walk/walk_engine.cpp`, on the
would-be-`kOptimal` branch, immediately before the certificate's BOUND HALF
reads `x` and `z`. Armed, it swaps in the fixture's pair; the bound test, the
status it assigns and the export that follows are the production statements,
unmodified. Unarmed it returns without touching anything.

**Why it is needed.** The bound half tolerates a positive violation inside the
rows' structural margin and refuses one outside it -- `kNumericalError`
(`certificate_bound_refusals`) since SDL-4, `kInfeasible` before, which on these
feasible fixtures was a false verdict (`QpCertificateSign.BoundHalf*`); a polished point
that fails it falls back to the incumbent (`QpCertificateSign.PolishedPointOffItsBox*`). The walk re-pins every bound
it blocks on, so no natural walk ends slightly outside its box and inside the
margin; without a seam the tolerance-preserving half had no discriminating
fixture, and a predicate that refused ANY positive violation passed every
existing test. The fixtures
(`QpDegeneracyArm.Certificate*`) present the analytic optimum of a three-variable
box QP with one bound violated by an exact `v`, and assert the verdict for `v`
inside the margin, on it, past it, below and at the residue floor, and far
outside, on the lower and the upper side, on both working-set algebras and at two
`dual_regularization`. Each case asserts that the seam fired exactly once.
The sign half (M7 SDL, RDV-5) is asserted through the same hook
(`QpCertificateSign.*`): a lower pin presented at `z = -1.25e12`, an upper pin
wrong-signed, a NaN, and both sides of the `optimality_tol * scale` tolerance; with the
sign half removed, every refusal case comes back `kOptimal` with the presented `z`.

**Cost to the production build.** The hook sits below the TU's one `assert()`,
so no `__LINE__` immediate moves; the header is never opened by a production
compile. Measured in `docs/notes/data/2026-09-m7-w2-e4-certificate/gates-fix1/`:
P-SYM 0 differing objects in both configurations, Release byte-identical, and in
Debug only `walk_engine.cpp.o`'s debug sections move (its own `.cpp` lines below
the hook shifted); `nm -C libhven.a` finds no seam symbol. No `notices/` entry:
no session file is touched.

### The repair-path injector (M8)

`certificate_seam.h` also holds `QpRepairSeam`, on the same terms (`HVEN_TESTING` only, per-thread, read
only by `hven_qp_seam_tests`, no deviation, no `notices/` entry). Two hooks in `src/qp/walk/walk_engine.cpp`:
`qp_post_repair_perturb`, immediately before the successful rank-repair `continue`, moves the iterate along one
equality row's normal to a chosen number of floor units of that row and can mark the pass as having issued the
gray hold; `qp_repair_seam_note_prev`, at the top of every pass, records the hold the pass after the firing
inherited. Unarmed both return at once. What it pins: a repair `continue` must not spend a gray hold
(`QpRdvRankRepair.YorknetQp5RepairDoesNotSpendTheHold*`: the pass after the repair inherits none). What it does
NOT pin, by measurement: on RDV_YORKNET_qp5 the 373 passes after the repair absorb a 6.88x perturbation, so
`YorknetQp5PostRepairGrayRow*` is green on the base engine too (a regression pin); the discriminator for
"a certified gray row is returned to the walk" is the existing certificate seam presenting row 246 at 6.88 floor
units on the first read (`YorknetQp5CertifiedGrayRowIsReturnedToTheWalk*`), red on the base engine (ratio 6.88,
one gray exit counted, the Intel numbers: residual 2.082e-7, row scale 30.26, lambda 0.198474).

### The data half's presentations and its verdict observer (M8)

The same header carries two walk-certificate extensions, on the same terms (`HVEN_TESTING` only, per-thread, no deviation, no
`notices/` entry: no session file is touched).

* `QpCertificateSeam::lambda_e` / `lambda_i`: OPTIONAL multipliers presented with `x` and `z` by the same hook
  (`qp_certificate_present(x, z, lambda_e, lambda_i, eff_opts)`); an empty vector (the reset state) presents nothing.
  They let a fixture fix every input of the certificate (the B-era `QpCertificateData.*` fixtures that used them
  were removed with the data half at 191b6d310; `QpWitnessSeam.C2Guard_*` and `QpWitnessSeam.FX3_*` present
  `lambda_e` now).
* `QpCertificateGateSeam` and its hook `qp_certificate_gate_verdict(true)`, THE EXIT SEAM: one `#ifdef HVEN_TESTING`
  block in `src/qp/walk/walk_engine.cpp` at the walk's single kOptimal site, immediately after
  `status = QpStatus::kOptimal;` (the extracted `terminal_certificate_gate` returned `kNone`). Since the walk-certificate work shipped its first part
  alone (191b6d310) nothing in production refuses there, so the block is the certified-exit verdict: it numbers
  every verdict on the thread (`gate_reads`) and, armed, forces the refusal of the reads whose ordinal is in
  `[refuse_from, refuse_to)` by setting `status = QpStatus::kNumericalError` (the status the bound and sign refusals
  set; every statement after the status is production's). A forced refusal writes NO counter, so `gate_refusals`
  counts forced refusals only (the former `certificate_gate_refusals`, never written, was removed in 0.2.0). The block is hven's own Apache-2.0 code, not
  a session file: no deviation, no `notices/` entry. Its purpose is the SQP fold fixtures (`hven_sqp_seam_tests`,
  `tests/sqp/seam/test_sqp_witness_fold_seams.cpp`, `SqpWitnessFold.*`): a driver folds its walk solves' counters at
  five sites, and the only observation that sees every walk solve whatever site ran it is the walk's own exit, so
  the fixtures attribute exit-seam reads to sites through the `qp.mode` trace event and compare folded totals
  against `gate_reads`; forced refusals drive the cap-retry, elastic and restoration sites.
  Its second knob, `stamp_witness` and the hook
  `qp_certificate_stamp_witness(counters.diagnostics.experimental)` in the same block, adds 1 to every
  `qp.witness_*` experimental counter (and marks it written) at every exit-seam verdict, whether or not the
  reading's key is on (M8): the fold fixtures run with the key OFF, so every witness counter they see is
  pure stamp, and they assert each folded counter equals `gate_reads` at all five sites together. Since step 9a
  the five folds are the experimental store's `+=`, so these fixtures are also what catches a dropped
  QP -> SQP experimental fold.
  `tests/qp/seam/test_qp_witness_seams.cpp` (`hven_qp_seam_tests`, `QpWitnessSeam.*`) holds the walk-level
  fixtures on the same seams: the C2 guard (a point the reverted data half refused is certified kOptimal).

### The stationarity-witness reading's tests and mutation dry run (M8)

`tests/qp/test_stationarity_witness.cpp` (in `hven_qp_tests`, ordinary build, no seam) holds the reading's
fixtures: reading-level ones hand a hand-built exported point to `detail::stationarity_witness_reading` and
read the tier; engine-level ones run `QpEngine` with the experimental key `qp.stationarity_witness_reading` on
(`QpExperimental`) and read the `qp.witness_*` experimental counters through `tests/qp/support/witness_view.h`
(F18 pins neutrality: the `QpSolution` bitwise equal and `QpCounters` equal with `.diagnostics.experimental`
cleared, over both algebras). The partition identity over the HS battery is
`HsBattery.WitnessReadingPartitionIdentityAndNeutrality`. The seam counter
`QpCertificateGateSeam::witness_reads` (HVEN_TESTING) is incremented at the call site, so a seam fixture
(`QpWitnessSeam.WitnessReadsAnchorTheExitSeamCounts`) asserts `witness_reads == gate_reads` and `gate_refusals == 0`
over a run whose every walk had the option on and no forced refusal, and that a forced refusal is read;
`QpWitnessSeam.OptionOffTakesNoReading` asserts the key-off walk takes no reading and writes no witness counter. The exit data-half reading's
fixtures are FX1-FX6 (FX3, engine level, in `tests/qp/seam/test_qp_witness_seams.cpp`).

`tests/qp/witness_mutations/run_mutations.py <build dir>` is the mutation dry run: each mutation is a list of exact
string replacements on a COPY of `src/qp/walk/stationarity_witness.cpp` (an anchor that does not occur exactly once
fails loudly), compiled with the real TU's flags and linked AHEAD of `libhven.a` into a copy of `hven_qp_tests`,
and a mutation is KILLED when at least one of its named killer tests fails under it (SURVIVED otherwise). A
BASELINE run of the unmutated executable comes first and aborts the script if any named killer fails there, so a
kill is never a failure of clean code. The link command is the single `&&`-separated segment of ninja's
`-t commands` output that writes the test executable. Nothing in the tree is modified. Run it alone on the machine.
The exit-reading mutations ME1-ME5 (section 3.5 of the walk-certificate amendment) are listed with their reading-level killers;
FX3 and the five SQP fold-drop mutations of that amendment's section 5 row 8 (named MF1-MF5 there, a name clash with
the flip mutations MF1/MF2 below) need the seam executables and are not run by this runner.
The row-snap mutations (MS*, MF1; per the amendment) and the completeness mutations C3/C4 are completeness or
reading mutations, not soundness ones: a snap only generates candidates, and every verdict is the from-scratch check
of the snapped vector. C3/C4's killers (FH, FR) read the winning candidate, not the tier: stage 2 repairs a stage-1
accuracy loss one solve later, and a fixture on which the tier moves needs a conditioning that makes it move under
rounding too.

### The zero-motion cap's size

`certificate_seam.h` also holds `QpZeroMotionCapSeam`, on the same terms (`HVEN_TESTING` only, per-thread, read
only by `hven_qp_seam_tests`, no deviation, no `notices/` entry). One point in
`src/qp/walk/walk_engine.cpp`: the cap test is ONE unconditional expression,
`independent_working_set && pt_events > HVEN_QPD_ZERO_MOTION_CAP_SIZE(2 (n + mi + pt_repair_rereleases))`, with no
`#ifdef` and no `#line` in the file. The function-like macro is defined at the END of `walk_trace.h` (outside its
`HVEN_TESTING` block, so no line above it moves): without `HVEN_TESTING` it expands to `(derived)`, so the production
statement is the production expression with its short circuit intact; with `HVEN_TESTING` it expands to
`::hven::detail::testing::QpZeroMotionCapSeam::size(derived)`, which returns `cap` when armed (`cap >= 0`) and the
derived 2 (n + mi + repair re-releases) otherwise. Because the file carries no seam preprocessor lines, no line number
in it depends on the seam, and nothing needs re-deriving when lines move (the earlier `#ifdef`/`#else` pair needed a
`#line` directive whose number went stale on every rebase). Cost
evidence: the production `libhven.a` built with the macro is byte-identical to the build before it in Release; Debug
differs from the pre-macro commit only in the line numbers of `walk_engine.cpp.o` below the edit (assert `__LINE__`
immediates and `.debug_line`; the macro form occupies fewer physical lines than the `#ifdef` form that faked the
numbering with `#line`). Against the same source with the macro replaced by `(derived)` textually, the code and data
are byte-identical and only four `.debug_line` column entries on the cap's own line differ (the macro call's column);
`nm` of the library shows no seam symbol. Why it exists: once the cap was sized correctly (design amendment, section 2.5) it is
reached only by rare search QPs whose walks differ between the Release and Debug floating-point regimes, so the
cap's ending of the solve had no fixture that holds in every build. What it pins: `QpZeroMotionCap.EndsTheSolve`
(mutant M-N4-4). What it does NOT pin: the cap's size, which `QpZeroMotionCap.CountsRepairReReleases` pins
on a natural walk (mutants M-N4-1, M-N4-2).

## A fifth seam, in the SQP driver: the equality basis (M7)

`hven/detail/sqp/equality_basis_testing.h` declares
`hven::detail::testing::EqualityBasisSeam`, `#ifdef HVEN_TESTING` only,
with three knobs read at three guarded points in `src/sqp/sqp_solver.cpp` (an
Apache-2.0 file this repository wrote; no deviation):

- `disable_hand_off` — the zero-step hand-off at a suspected inconsistency does
  nothing. It is `SqpEqualityBasis.F9`'s negative control
  (`SqpEqualityBasisSeam.T6WithoutTheHandOffF9IsNotFoundInfeasible`: `kStalled` in
  `kWalk`, where the zero steps repeat one subproblem, and 100/100 majors and
  `kIterationLimit` in the two other `qp_mode`s), so F9's `kInfeasible` is shown to be
  the hand-off's doing.
- `prox_lift_forward_tol` — when positive, an SSN prox-centre lift is accepted only
  if its own (not injected) inflated a-posteriori estimate is `≤` this times
  `‖λ_B‖₂`; a rejected one takes the zero-scatter lift exactly as a lift failing its
  own estimate check does (`SqpEqualityBasisSeam.T7FailedProxCentreLiftIsCountedAndRefusesTheBasis`). It
  is a tolerance override, not an injected result: the estimate compared is the one
  the backend solve produced.
- `warm_probe_forward_tol` — when positive, the warm
  structural probe's projection is accepted only if its own inflated a-posteriori
  estimate is `≤` this (absolute); a rejected one restores the unreduced probe QP,
  which is exactly `reduce()`'s own failure contract (false, `qp` untouched)
  (`SqpEqualityBasisSeam.T8RefusedWarmProbeIsCountedAndDegradesTheWarmLevel`: the
  refusal is counted in `warm_probe_refusals` and `lift_refusals`, and the start
  resolves `kSeeded` where the control resolves `kWarm`, in every `qp_mode`). Like
  `prox_lift_forward_tol` it is a tolerance override on the estimate the backend solve
  produced, not an injected result. It costs production nothing: the copy
  of the unreduced probe exists only under `HVEN_TESTING`. A compute-time `kLift` on
  the probe takes the same counted path without the seam (the probe's split is
  refused before `reduce()` runs).

`sqp_solver.cpp`'s transitive closure is the whole library, so the target,
`hven_sqp_seam_tests`, recompiles EVERY source of the `hven` target a second time
with `HVEN_TESTING` — the sources, include directories and compile definitions
read off the `hven` target itself, the link line the other seam targets' own — and does not link `hven::hven`.
That makes FOUR targets defining `HVEN_TESTING`; the property that matters, no
`hven::hven` link, holds of all four.

## A sixth seam, in the SQP driver: the ladder (M7 ladder round)

`hven/detail/sqp/ladder_testing.h` declares
`hven::detail::testing::SqpLadderSeam`, `#ifdef HVEN_TESTING` only, read at
one guarded point in `src/sqp/sqp_solver.cpp`'s `run_major`, just above the
elastic tier's entry test (an Apache-2.0 file this repository wrote; no deviation).
It ends the TOP-LEVEL driver's next `fail_walk_qps` kOptimal walk subproblems the
way the engine's own N3 exit ends one — `kNumericalError`, multipliers cleared, the
iterate kept, and (by default) `dep_blocker_terminations = 1` — optionally only once
the solve's one restoration has resumed. The restoration sub-driver is touched
only by the two M7 RST knobs below. Two knobs added at M7: `pass_walk_qps` lets that many kOptimal
walk subproblems through before the first forced exit, and a non-empty
`forced_point` makes the forced exit's iterate the step to that point (in the
engine's variables, so its fixtures turn scaling off) -- a walk that stopped
somewhere other than the optimum, which is what the failed subproblem's own step
(`SqpOptions::qp_failure_step`) judges. One knob added at SDL-4: `as_bound_refusal`
stamps the exit `certificate_bound_refusals = 1`, the certificate's bound-half refusal,
whose iterate stands off its box; with an off-box `forced_point` it pins that exit's
elastic route at every `h`, without one its E2-termination routing (the shrink ladder at a
feasible iterate). One knob added at SDL-6: `as_row_refusal` stamps the exit
`certificate_row_refusals = 1`, the certificate's row-half refusal (a structural row
violation with no verified Farkas certificate), routed the same way. One knob added
at M7 RST: `fail_restoration_walk_qps` ends that many kOptimal walk subproblems of
the RESTORATION SUB-DRIVER the same way (no E2 stamp) -- with its companion below, the
only knobs that touch the sub-driver -- so the phase's curvature switch
(`SqpOptions::restoration_curvature == kModelThenRegularized`) has a fixture; the
nonconvex restoration QPs it stands in for (BRITGAS's, NET3's) are far too large for a
unit test. Its companion `exhaust_restoration_elastic` makes that many of
those forced exits read `kInfeasible` instead and ends their elastic ladder unusable, so
the switch's second trigger -- the exhausted tier's nested restoration request, refused
inside a phase -- has a fixture too. A third, `restoration_as_row_refusal`, stamps those forced exits `certificate_row_refusals = 1`, so the rule that a row refusal
on the phase's curvature-switch run takes the switch, not the any-h elastic route, has a
fixture. A companion of `fail_restoration_walk_qps`, `pass_restoration_walk_qps` (RF-1b), lets that many
of the sub-driver's walk subproblems through first, so a phase takes steps (and captures points)
before its curvature switch: the fixture of the rule that the switch run's switch exit hands back
no best point. A fourth, `restoration_capture_limit` (RF-1, the M13 fixture), lets the restoration
order capture at most that many points per solve, counting them in `restoration_captures`: on
a phase whose every iterate improves, the order then holds an earlier point than the phase's
last, which is what tells the sub-driver's best-point hand-back from a last-point one (no
unseamed small model ends a phase at a limit after a captured point worse than its last). It
moves no iterate. The small models the suite does run unseamed do not
reach the switch: `SecondOrderInfeasibleModel` under kSsn at the shipped levers is a
SECOND-ENTRY fixture, not a switch one -- its phase QPs all solve on the exact model, and
`SqpSolverSsnMode.AtTheShippedRestorationLeversThePhaseReEntersWithoutASwitch` pins that
(two entries, zero switches). Two knobs added at the M8 walk cap, read in
`run_elastic_ladder` (any caller, either rung engine): `off_rows_rungs` replaces that
many ladders' final kOptimal rung by the shape the walk's uncapped footprint excuse
returned before the cap -- the original block at the rung's `p_ref` (a zero step),
every slack 0, status kOptimal, the relaxed rows left violated -- and
`report_reads_slacks_only` judges the report's `closed`/`reduced` on the slacks alone,
the verdict before the rung-residual bound. The first pins the bound (such a rung is not
closed); the two together hand the driver a usable zero elastic step at `h > feas_tol`,
which pins the driver's own guard (exhaustion, not KLV's unjudged zero-step accept).
With the cap in place the engine no longer returns that rung, and there is no known
unseamed fixture that reaches either guard (a zero elastic step is `step_norm <=
qp_no_motion_tol`, so a rounding-size usable step could in principle reach the driver's):
they are the second and third layers behind the cap. A third knob, `off_rows_inloop_rungs`,
replaces rungs as the ladder runs rather than the final one, to pin the ladder's own
escalation test (a rung off its rows is not shut).

A fourth knob, `perturb_restoration_walk_step` (zero-step agreement), is read right after the
fail-walk block in `src/sqp/sqp_solver.cpp`: it adds +v to slack column 2 and -v to slack
column 4 of every kOptimal walk step of the restoration sub-driver that the walk itself reads
as no motion (inf-norm within `qp_no_motion_tol`): a noise step, net zero in the penalty
objective, multipliers kept. It stands in for the rounding residue
macOS/Accelerate leaves inside the restoration sub-solve (1.07e-10, runs 43719577164,
43720140103, 43720765090) where MKL leaves exactly 0, which no Linux/MKL build reaches. It is
faithful for one question: whether the driver's zero-step short-circuit agrees with the
kernel's no-motion definition (the step is perturbed after the engine returns it, so it says
nothing about how the walk produces such a step). Fixture:
`SqpLadderSeam.ZeroStepANoiseStepTheWalkReadsAsNoMotionIsAZeroStepToTheDriver`, three QP modes
by both dense arms; it fails with the driver's pre-fix 1e-12 threshold
(`docs/notes/data/2026-11-m8-zero-step/`).

A fifth knob, `replace_optimal_walk_steps` with `replacement_step` (v0.2.2, the trial's box),
is read in the same block, before the fourth: it replaces the step of the next kOptimal walk
answers of the TOP-LEVEL driver's main subproblem by a chosen vector, status and multipliers
kept. It stands in for a step that crosses a variable bound by a chosen amount, which the
engines produce only through their own rounding (so on one platform or build and not another:
on macOS/Accelerate Debug the SSN mode never crossed on `SqpBoxTrials`' regression fixture). It
is faithful for one question: what the driver does with a given step at the trial (the
projection, its counters, the projected-zero-step rules); the replaced step is not a solution
of the subproblem, so it says nothing about the engines. Its elastic twin,
`replace_elastic_answers` (same `replacement_step`, counted in `replaced_elastic_answers`),
replaces the step of the next usable elastic answers of the top-level driver at a violation
within the feasibility tolerance, the one place the driver tests an elastic answer's projection,
multipliers kept; it is faithful for the same question on that tier (the elastic refusal and its
exhausted ladder). Fixtures: `SqpBoxTrialsSeam.*` in
`tests/sqp/seam/test_sqp_ladder_seams.cpp`.

It is an INJECTED result, and faithful for the one question it serves: how the
driver routes a failed QP (L1's refused-request spelling, L3's E2-termination
routing and its `h > feas_tol` guard). The QPs it stands in for are the ones E2-D3
dumped and the engine does not solve (DALLASM's major-1 QP at a feasible point;
READING6's E2 terminations), which no model small enough for a unit test
reproduces. It says nothing about the engine itself: a real N3 exit's iterate is
wherever the walk stopped, the injected one is the solved optimum, so a fixture
reading the iterate after a forced failure reads a better point than the engine
would hand back. Fixtures: `tests/sqp/seam/test_sqp_ladder_seams.cpp`
(`SqpLadderSeam.*`), compiled into `hven_sqp_seam_tests` beside the fifth seam's (the two sources of that executable since RS-6a).
Three more members serve the restoration slack reset (the experimental key `sqp.restoration_slack_reset`, 2026-12),
all read in the restoration sub-driver's reset block in `src/sqp/sqp_solver.cpp`:
`refuse_slack_reset` refuses every reset trial the phase funnel judged acceptable, as the
parent-violation test does for a trial that does not lower the parent's violation;
`reset_judged_h_type` judges the reset trial with a non-positive predicted decrease, so the
funnel reads it as an h-type trial and an acceptance moves the width (no small fixture's phase
step has `pred_df <= 0`: that is a nonconvex phase QP's step); and `reset_refusals` records, per
refusal, the funnel width before the judgement, right after it, and after the refusal is
settled. Faithful for one question: a refused reset must put the funnel's judgement back
(`retract_last_judgement`). Fixture: `SqpLadderSeam.ARefusedSlackResetRestoresThePriorFunnelWidth`
(forced pass: 15 width-moving refusals, all restored; with the `retract_last_judgement()` call
removed it fails on every one of them). The seam changes no production code path: `HVEN_TESTING`
only, and the three members are inert at their defaults.

Five more members serve the optimal-answer guard (v0.2.1): `corrupt_optimal_qps`,
`corrupt_soc_qps` and `corrupt_elastic_rungs` break that many kOptimal answers of, respectively, the
top-level driver's main subproblem (any kernel or tier, not the certified fallback's), its
second-order correction re-solve, and an elastic rung of any caller -- after the kernel returned and
before the driver's guard reads them -- in the way `corrupt_kind` names (1 a NaN step entry, 2 the
step one entry too long, 3 a NaN equality multiplier, 4 the inequality multipliers one entry too
long, 5 a NaN in the step's last entry, an elastic rung's last slack); `corrupted` counts them. No
kernel is known to return such an answer, so it is an INJECTED result, faithful for one question:
what the driver does with an "optimal" answer it cannot use (the failure routing, a failed
re-solve, a rung that did not solve; never a zero-step accept, a model evaluation at a non-finite
point or a commit of the broken multipliers). It says nothing about how a kernel could produce one.
Fixtures: `tests/sqp/seam/test_sqp_optimal_answer_seams.cpp` (`SqpOptimalAnswerSeam.*`); with any
one of the three guard calls in `src/sqp/sqp_solver.cpp` removed, that site's fixture fails for every
kind it injects (Release; the missized kinds partly by an exception out of the solve). Inert at
their defaults; `HVEN_TESTING` only.

Those five reach the guard's LAST DEFENCE (run_major, the correction and the rung, once every
producer has run). The guard itself sits at the SOURCE (v0.2.1 repair: `admit_qp_answer`,
`admit_face_answer`, `admit_ssn_answer`, `admit_ipqp_answer` in
`src/sqp/qp_inexact_acceptance.cpp`), where each kernel's answer enters the driver: at every
kernel call site in `src/sqp/sqp_solver.cpp`, and inside the quasi-Newton lift bridge
(`src/sqp/quasi_newton/qn_lift_bridge.cpp`) in the lifted dimensions, before the un-lift drops the
auxiliary entries. Its injector is `corrupt_at_source` with `source_route` (the walk, SSN, the
interior tier, the cap retry, the certified fallback's cold walk, an elastic rung, the correction,
a face refinement), `source_corruptions`, `source_skip`, `source_lifted` (break it inside the
bridge; kind 6 is a NaN in the last entry of the LIFTED step, an auxiliary of the mixed lift),
`source_in_restoration` (only a restoration sub-driver's answers; the parent keeps
`sub_driver_depth` around the sub-solve) and `source_with_export` (the broken walk answer also
reports one free column at its bound as a certified export). Each call site names its route
(`current_route`, set by the `HVEN_SQP_SEAM_ROUTE` macro just before the kernel call, which the
bridge reads); the macros are empty outside `HVEN_TESTING`. The same faithfulness note holds: an
INJECTED answer, for the question of what the driver does with it -- the route's own `qp.mode`
line, counters and warm data before any consumer, and the solve's end. Fixtures:
`SqpAnswerSourceSeam.*` (same file), one per route; with the bridge's four guard calls removed the
three lifted fixtures fail, with the call sites' removed the seven others fail (the interior tier's
by the engine-invariant `logic_error` it threw before the repair), and with the bound-export take
back removed the walk's warm-data check fails (Release).

Repair round 2 (v0.2.1): a refused answer leaves the state a failed solve leaves, everywhere.
`corrupt_kind` gains 7 (z one entry too long), 8 (a NaN in z) and 9 (bound_state one entry short),
which the guard now refuses (it reads the size of every returned block, the activity included).
`fail_walk_qps`'s forced exit also invalidates the walk's border cache
(`QpEngine::invalidate_hot_state`), as the walk's own N3 exit leaves it -- before this it left a
cache the engine had committed for the answer it then replaced, which no failed walk leaves; the
major's walk engine reaches it through `MajorState::walk_engine`, a member that exists only under
`HVEN_TESTING`. That stand-in is what `ARefusedAnswerLeavesWhatAFailedSolveLeaves` compares a
refused answer against: faithful for the state after the failure (status, multipliers, activity,
iterate, cache), not for what the driver read between the walk's return and the stand-in (the
`qp.mode` line). New fixtures: the lifted face, SSN and interior-point guards
(`MixedLiftFaceRefinement`, `MixedLiftSsn`, `MixedLiftIpqp`), the tier-solved elastic rung
(`TierSolvedElasticRung`), the bound prices and activity
(`WrongSizedOrNonFiniteBoundPricesAndActivity`), the hot handle
(`ARefusedWalkAnswerLeavesNoHotHandle`), the escape line (`IpqpRefusalIsTracedAsItIsCounted`)
and the comparison above. Mutation checks (Release): with the size check on z removed, the bound
prices fixture, the escape-line fixture and the tier rung fail; with the finiteness check on z, or
the size check on the activity, removed, the bound prices fixture fails; with the walk's cache
invalidation removed, the hot-handle fixture fails; with a bridge guard removed, its lifted fixture
fails; with the escape line removed, the two escape-line readings fail; with the tier rung's guard
removed, its fixture fails; with the bound-export take-back removed, the comparison (and `Walk`)
fail. The comparison does NOT see the cache invalidation (its retry's subproblem never matches the
cache's fingerprints): that is the hot-handle fixture's and the unit test
`QpAnswerGuard.ARefusedWalkAnswerIsTheWalksFailedExitInTheAnswerAndTheEngine`'s (tests/sqp), which
reads every field of the refused answer and the next solve on the refused walk against one on a
walk with no trusted cache, and fails with the invalidation or the second-order clearing removed.

Review repairs (v0.2.1). `ARefusedAnswerLeavesWhatAFailedSolveLeaves` now compares EVERY field
of every later row (the iterate row, the `sqp` info and the `sqp` diagnostics), of the answer
(status, stop reason, message, the three point blocks, `g`, `f`, the shared residuals, the work
counters, the convergence readings) and of the warm data (blocks, `ineq_active`, `bound_active`,
the working set, radius, regularizations, hash, hot handle, proximal centre, column factors), and
EVERY counter of the three counter tables (`HVEN_SQP_COUNTERS_FIELDS`, the diagnostics table, the
`ssn`, `ipqp` and `terminal_certificate` tables) plus the experimental block, by name; no counter
differs legitimately on the walk route (the guard charges none), so the expected set is empty.
Mutation (Release): with the guard's call site made to increment
`qp_inexact_refused_residual` on a refusal, the comparison fails. `ineq_active` and `tr_active` of a
refused answer are read by nothing in the driver after a refusal, so no solve-level comparison can
see them: the unit test `QpAnswerGuard.ARefusedWalkAnswerIsTheWalksFailedExitInTheAnswerAndTheEngine`
holds them (both kept by a refusal), and fails with a refusal that sets every `tr_active` or clears
every `ineq_active`.
The interior-point warm carry IS DROPPED by a refused answer (`admit_ipqp_answer`; deliberate and
conservative: the main route drops it after every escape, and on the elastic rungs, where a native
escape of the tier keeps it, a refused answer does not keep it either):
`QpAnswerGuard.ARefusedInteriorPointAnswerDropsTheWarmCarry` reads `warm_carry() == nullptr` after a
refusal and a kept carry after a sound answer, and fails with the reset removed. The other repairs'
fixtures: `QpTerminalCertificate.UnderflowingProductsDoNotHideAResidual` (fails without the
underflow term of the rounding floor), `QpTerminalCertificate.
ATrustRegionHeldColumnReturnsItsBoundMultiplierAsTheResidual` (what the certificate speaks for on a
trust-region-held column; fails if the walk exported the price) and `ExactAccumulator.Value*`
(correct rounding, ties to even, subnormal and overflow, against an `unsigned __int128` reference;
the randomised one and the tie fixture fail against the previous three-digit implementation).

No new target, no `notices/` entry.

## A seventh seam, in the IPM driver: the dense singular policy (M8 DN-3b)

`hven/detail/ipm/ipm_dense_testing.h` declares
`hven::detail::testing::IpmDenseSparseFallbackOverride`, `#ifdef HVEN_TESTING`
only, read at one guarded point in `src/ipm/ipm_solver.cpp`'s
`set_qp_params` (an Apache-2.0 file this repository wrote; no deviation). Since
M8 DN-3b the IPM factors its KKT under `DenseSingularPolicy::kReport` whenever
the dense arm is enabled: a singular dense attempt is reported and the
inertia-correction ladder answers it on the dense arm, so the platform session
never takes a dense-selected factorization. That removes the only faithful
vehicle the no-numerics dispatch's HARD-BACKEND-ERROR route had
(`IpmNoNumericsSeam.AHardBackendErrorEndsTheSolveWithoutRestoration`: a dense
attempt read singular, then `FactorizeFaultInjector` failing the platform
session that never factorized -- its faithful scope; the sparse arm's own
initial factorization succeeds, so it cannot carry the route), and the routes
the DN-1b/DN-1d fixtures pinned through the platform session. While `active`
the IPM keeps `kSparseFallback`, the policy those fixtures were written
against. `tests/ipm/seam/test_ipm_dense_guard_seams.cpp`'s `record_solve` sets it
for every pre-DN-3b fixture (`IpmDenseGuardSeam.*`, `IpmNoNumericsSeam.*`,
`BothStrategies/IpmNoNumericsRestorationSeam.*`) and clears it for the
production-policy fixtures (`IpmDenseReportSeam.*`,
`BothStrategies/IpmDenseReportRestorationSeam.*`: `DenseFactorizeFaultInjector`
alone decides, every refusal is the dense arm's own `kDenseSingular` report,
and the platform injector, though armed, is never reached --
`dense_fallback_count` reads 0). It is faithful by construction: it selects a
policy the factor layer supports and the IPM shipped until DN-3b, and changes
nothing else. Compiled into `hven_ipm_seam_tests`. No new target, no
`notices/` entry.

## An eighth seam, on the stop polls (M8)

`hven/detail/core/stop_poll.h` declares `hven::detail::testing::StopPollSeam`,
`#ifdef HVEN_TESTING` only, inside `detail::poll_stop` -- the one function every
intra-iteration stop poll calls: the IPM inertia ladder between attempts
(`src/ipm/ipm_solver.cpp`'s `factor_impl`) and the minor loops of the walk,
SSN and IPQP kernels (`src/qp/walk/walk_engine.cpp`, `ssn_engine.cpp`,
`ipqp_engine.cpp`). All four are Apache-2.0 files this repository wrote: no
deviation, no `notices/` entry. An armed poll (a token was handed to the solve)
reports its site; the seam counts polls and kernel solves per site and, at the
poll the test names (the N-th of a site, or the K-th poll of the M-th solve),
calls `request_stop()` on the test's `StopSource` just before the poll reads the
flag. No public hook can do this: no user code runs between a poll and the work
it guards (the KKT hook and the iteration callback both run before the
iteration-top poll, which would see the request first). It is faithful by
construction -- the request is the public `StopSource::request_stop()`, made from
the solving thread at a moment a second thread could have chosen. It also records
every site's count at the request, so a test can assert that no kernel polled
again after the stop. Compiled into `hven_solver_seam_tests`
(`tests/solver/seam/test_stop_poll_seams.cpp`, `StopPollSeam.*`). Unarmed, `poll_stop` is
one null test and the seam is not reached.

Two G4 facts need no seam. The SQP check between a major's subproblem build and its
kernel is reached through the model itself: a Hessian evaluation that requests the
stop (`StopPollSeam.T4ATokenStopDuringTheSubproblemBuildEntersNoKernel`). And that
the stop flag is withdrawn from the driver and every QP engine at a solve's exit is
read through `detail::SqpSolverAccess::qp_stop_disarmed`, the existing test access to
the implementation, after each solve the file runs.

## A ninth seam, in the restoration second-order check (ainf-fix v2)

`hven/detail/sqp/globalization/second_order_certificate_testing.h` declares
`hven::detail::testing::SecondOrderCheckSeam`, `#ifdef HVEN_TESTING` only, with three knobs read
at guarded points in `src/sqp/globalization/second_order_certificate.cpp` (an Apache-2.0 file this
repository wrote; no deviation, no `notices/` entry, nothing in the MPL-derived session files):

- `force_large_tier` -- run the sparse (large-problem) tier at any n, so the fault paths below are
  reachable on two- and three-variable fixtures.
- `sparse_fault` -- applied to the `FactorizeOutcome` the check's own `hven::linear` factorizations
  return, AFTER the real call: 1 a backend error status, 2 one perturbed pivot, 3 no perturbation
  evidence at all (Accelerate's shape: the check must then verify by a residual), 4 every projector
  solve returns NaN, 5 one perturbed pivot for a matrix with a zero on its diagonal and no other (a
  backend that replaces such a pivot; a matrix without a zero on its diagonal is read as it is),
  6 one negative pivot too few and one positive one too many.
  Faithful in the sense that matters: the check reads only the outcome struct and
  the solve vector, and each injected value is one a real backend can report.
- `dense_fault` -- the small tier's LAPACK calls: 1 the eigen-decomposition reports info 1 (no
  convergence), 2 its first eigenvalue comes back NaN, 3 the SVD reports info 1. The real call is
  skipped (1, 3) or its output overwritten (2).

Faults 1, 2 and 4, and fault 6 where the true count of negative pivots is exactly m, must leave the
check `kLimited` -- never `kPassed`, never `kRefuted`. Fault 3 may be accepted on a
residual-verified solve, and fault 5 takes its step away from the curved path above 105 variables
only, the one matrix with a zero block that the check still factors
(`tests/sqp/seam/test_sqp_second_order_seams.cpp`, `SqpSecondOrderSeam.*`, in
`hven_sqp_seam_tests`). Cost to production: none; the knobs and their reads are compiled only under
`HVEN_TESTING`, which no production or ordinary test object sees.

## A tenth seam, on a throwing solve (stat-guard re-review fixes)

`hven::linear::detail::testing::SolveThrowInjector` (`hven/detail/linear/fault_injection.h`),
`#ifdef HVEN_TESTING` only, read in `symmetric_factor_mkl.cpp` and
`symmetric_factor_accelerate.cpp` (the Apache-2.0 adapter files: the boundary, no MPL-derived
session file touched, no `notices/` entry). Once `pass` solves have run untouched, every later solve
throws INSTEAD of running, where a real one would and with the type it has there:

- on the sparse arm in place of the session's solve, INSIDE the adapter's `backend_call`, the raw
  `std::runtime_error` a platform session raises. `backend_call` turns it into the `BackendError`
  `core/errors.h` promises, so a caller sees what a real failure shows, and a test fails when that
  translation is missing. The two shared solve bodies hold the read, so a solve through a shared
  `Factorization` handle is reached too;
- on the dense arm at the top of `SymmetricFactor::solve()` and `solve_single()`, the `BackendError`
  the dense session raises itself.

No input this repository can build makes a solve through a healthy factor throw. Nothing of the
backend is touched before the throw, so the factor's state is what a real throwing solve leaves; the
injector is faithful for any consumer that asks only whether, and with what type, the call ended.

It has three consumers:

- the adapter's own translation, the vector and the matrix entry each on its own
  (`tests/linear/seam/test_fault_injection.cpp`, `SolveFailure.*`, in `hven_linear_seam_tests`);
- both engines, at every linear solve of a small problem in turn: the failure leaves `solve()` as a
  `BackendError`, `last_result()` holds the interrupted solve, and the SQP's inner boundary does not
  answer it as a failed subproblem (`tests/solver/seam/test_backend_error_seams.cpp`,
  `BackendErrorSeam.AFailedSolve*`, in `hven_solver_seam_tests`);
- the SQP multiplier polish (`detail::polish_stationarity_multipliers`): a failure of its
  factorization or of ANY of its refinement solves is no proposal and the guard's refusal stands,
  never an exception out of the solve (`tests/sqp/seam/test_sqp_polish_solve_seams.cpp`,
  `SqpPolishSolveSeam.*`, in `hven_sqp_seam_tests`, both dense policies, a throw at each of the
  three solves).

Cost to production: none; the injector and its reads compile only under `HVEN_TESTING`.

## An eleventh seam, in the experimental-options registry: the registry probe (M8 step 7)

`detail/core/experimental_registry.h` gains test-only rows under `#if defined(HVEN_TESTING)`
(`HVEN_DETAIL_EXPERIMENTAL_TEST_KEYS`, `_TEST_OPTIONS`, `_TEST_REMOVED`): a live `test.probe`
(bool), and rows describing a LATER release than the one built (`test.probe_default` whose
default is true, `test.probe_retyped` retyped from bool to double with its old id tombstoned,
`test.probe_removed` tombstoned, `test.probe_integer`). They exist because the production
registry is empty when the interface lands, so without them only the unknown-name refusal is
reachable; with them every refusal of `ExperimentalOptions` (removed, retyped, wrong type, out of
range, wrong engine) has a test that fails when the refusal is deleted
(`tests/solver/seam/test_experimental_registry_seams.cpp`, in `hven_solver_seam_tests`, which
takes the whole library from `hven_testing_library`). The same executable proves that an
ADDITION to the registry moves nothing stable: with the probe rows present the option sizes equal
the production literals and the default options dumps equal the production fixtures byte for
byte. This is a test-seam USE in an Apache-2.0 file, not an inside-the-session-file deviation, and
it costs the production build nothing: without `HVEN_TESTING` the three macros expand to nothing.

A QP-layer probe (`qp.test_probe`, bool, default true, absent false, in the QP table through
`HVEN_DETAIL_EXPERIMENTAL_TEST_QP_OPTIONS`, beside `qp.test_probe_counting`, bool, default false,
the owner of the QP probe counter, and the tombstone `qp.test_probe_removed`) does the
same for the QP dump's version-2 `experimental` line (`tests/qp/seam/test_qp_dump_seams.cpp`, in
`hven_qp_seam_tests`): a recorded key is read by name, a key the dump does not name takes its
`absent` value and not its default, and a tombstoned, unknown or other-layer name refuses. Every
`hven_testing_library` executable sees the probe as a member of `detail::QpExperimental`; the
engines never read it. The `kNoAbsent` rule is reached by handing the reader the library's key
list with the probe's absent value withdrawn (the reader's key-list parameter), because a live
`kNoAbsent` QP-layer row would make every checked-in version-1 fixture refuse in those executables.

The same probe rows carry **the old-object simulation** (`tests/compat/seam/`, in
`hven_compat_seam_tests`, again on `hven_testing_library`): the in-tree proof of the patch rule's
object half before a second release exists. Two consumer TUs are linked into one program.
`old_consumer.cpp` declares the key list of an EARLIER release with the production tag macro
(`test.probe_default`, `test.probe_retyped` as a bool, `test.probe_removed`) and asserts what an
object built against that header sees from the later library: the library's flipped default (its
header carries none), a refusal naming "retyped" and "double" for every typed call on the retyped
key, the removal message for every typed call on the removed one, and an `SqpOptions` it built
validating, resolving and destroying inside the library TUs. `new_consumer.cpp` declares the
CURRENT list (the shared key with an identical definition, the retyped key under its new id and tag
name) and the two TUs hand `SqpOptions` to each other: the mixed old-header / new-header link has
exactly one definition of every type because the library defines no tag. Experimental counters
take part the same way: the counter registry (`detail/core/experimental_counter_registry.h`)
carries test-only rows under the same guard (`HVEN_DETAIL_EXPERIMENTAL_TEST_COUNTER_KEYS`,
`_TEST_COUNTERS`, `_TEST_REMOVED_COUNTERS`): `test.probe_counter_live` (unowned, on a layer no
engine activates), `test.probe_counter_owned` (owned by `test.probe`, on the SQP layer only; the
testing build's `SqpSolver` counts it once per solve body while `test.probe` is on, so removing
the SQP-level activation is caught by a test), `qp.test_probe_counter`
(owned by `qp.test_probe_counting`, a QP-layer test key whose default is false, so no default solve
of the testing build writes a test-only counter; on the QP and SQP layers) and the tombstoned
`test.probe_counter_removed`, in the top slots so no production slot is shadowed. The old TU reads
the shared live counter's written value through its own tag and is refused, with the removal, on
every typed read of the removed one; `ExperimentalCountersSeam.*` (in
`test_experimental_registry_seams.cpp`) covers the activation pass per layer, the folds and the
removal refusals by id and by name. Like the probe it is a use
of the convention, not a session-file deviation; the two sanctioned deviations are unchanged.
The release-time half is outside ctest: `scripts/check_patch_compat.sh` compiles a base tag's
frozen `tests/compat/consumer.cpp` against the tag's installed headers and links it to a candidate
`libhven.a`; ctest runs the same consumer against its own build (`PatchCompat.*`).

## A twelfth seam, on the inertia evidence (0.2.1, `ipm.perturbed_pivot_curvature_test`)

`hven::linear::detail::testing::InertiaEvidenceOverride` (`hven/detail/linear/fault_injection.h`),
`#ifdef HVEN_TESTING` only, read at the end of each adapter's evidence builder
(`evidence_of` in `symmetric_factor_mkl.cpp`, `inertia_evidence` in
`symmetric_factor_accelerate.cpp`: the Apache-2.0 adapter files, the boundary; no MPL-derived
session file touched, no `notices/` entry). After the real report it rewrites what the backend is
said to have reported: the negative count (the positive one is then `dim` minus it, the zero
class empty) and the perturbed-pivot count (a value, or none -- Accelerate's shape). The
factorization, its numerics and its solves are untouched. It reproduces the measured STEENBRC /
STEENBRE state no small fixture produces on demand: MKL Pardiso perturbed pivots and reported
the expected inertia of the perturbed matrix while the true matrix had an extra negative
eigenvalue, and the refined solve of the true matrix gave an uphill direction. Faithful for a
consumer that reads only the evidence and the solve -- the interior-point inertia test and the
curvature test -- and not for a claim about Pardiso's refinement on a perturbed factor (the solve
here is the unperturbed matrix's). Consumer: `tests/ipm/seam/test_ipm_curvature_test_seams.cpp`
(`IpmCurvatureTestSeam.*`, in `hven_ipm_seam_tests`), on min -x^2 over [-1, 2]. Cost to
production: none; the struct and both reads compile only under `HVEN_TESTING`.

## A thirteenth seam, on the sparse solve (0.2.1, `ipm.step_residual_test`)

`hven::linear::detail::testing::SparseSolveFaultInjector` (`hven/detail/linear/fault_injection.h`),
`#ifdef HVEN_TESTING` only, read in `SymmetricFactor::solve()` and `solve_single()` of both
adapters (`symmetric_factor_mkl.cpp`, `symmetric_factor_accelerate.cpp`: the Apache-2.0 adapter
files, the boundary; no MPL-derived session file touched, no `notices/` entry), after the
platform session's solve; dense-arm solves are never touched. Once a numeric factorization with
ordinal `Counters::factorize_count >= from_factorization` has been solved on, the symbolic
analysis it lives in (`Counters::analyze_count`) is wounded: every later sparse solve under that
analysis -- refinement solves and later refactorizations included -- has its answer multiplied
by `scale` (default -1, which no refinement against K can contract), and the next analysis heals
it for good. It reproduces the measured YORKNET state no small fixture produces on demand: MKL
Pardiso, refactorizing into an analysis made at values far from the current ones, perturbed
pivots, reported the expected inertia and returned a step with residual ratio 1, which
refinement could not repair and a fresh analysis did. Faithful for a consumer that reads only
the answers, K and the analysis count -- the interior-point step's residual test -- and not for
a claim about the factorization's evidence (inertia and perturbed pivots are the real K's).
Consumer: `tests/ipm/seam/test_ipm_step_residual_seams.cpp` (`IpmStepResidualSeam.*`, in
`hven_ipm_seam_tests`). Cost to production: none; the struct and both reads compile only under
`HVEN_TESTING`.

## A fourteenth seam, on the QP kernel's basis factorization (0.2.3)

`hven/detail/qp/kernel/basis_factor_seam.h` holds `BasisFactorSeam`: per-thread hooks, compiled only under
`HVEN_TESTING` and read only by `hven_qp_seam_tests` (`BasisFactorSeams.*`, `FactorStorage.*`). They sit in
`src/qp/kernel/basis_factor.cpp`, hven's own Apache-2.0 code around lusol-cpp, where an answer of the LU
library arrives: no deviation, no `notices/` entry.

* `on_factorize(request)` sees every factorization asked for (which LU object, ladder entry, pivoting,
  tolerances) and may answer in the library's place. An injected answer leaves the library's object alone and
  counts as leaving no usable factors.
* `on_solve(kind, output)` may alter the output of a forward, transposed or spike solve.
* `on_update(result)` may alter the outcome, the diagonal or the norm of a column replacement.
* `on_select()` may answer a rectangular pivot selection (a short starting basis, a re-basis) with an overflow
  or an exhausted storage cap.
* `on_positions(positions)` may alter copies of the row order, the column order, the flagged positions and the
  column of the smallest diagonal of a factorization, before they are checked and used as indices. The library
  gives no wrong one that is known; the check keeps such a fault from writing outside an array.
* `on_condition(kappa)` may alter the condition reading `factor_condition()` returns. Finite input can
  make it infinite, but not for a chosen basis only, and no input is known that makes it NaN.
* `refutes()` is asked before a certified reading is made and may answer that it refutes the basis. A reading
  bounds its own error, so no altered solve makes it refute a sound basis.
* `before_factorization(object)` gets the library's object right before each factorization on it. These objects
  keep their storage from one factorization to the next; `FactorStorage.*` overwrites all of it with NaN and
  indices out of range there and compares the solves with undisturbed ones to the bit. The state is reached
  through lusol-cpp's own access for tests (`src/factorization_impl.hpp`, not installed), which the seam test
  alone includes.

**Why it is needed.** The wrapper's reactions depend on answers that finite input gives rarely or not at a chosen
place: all 21 ladder entries overflowing, an unstable factorization at entry k, an overflow in the
rank-revealing factorization alone, a residual that fails on fresh factors, the library's misuse statuses.
**What it is not faithful for:** after an injected update outcome the library's factors are those of the real
update, so a test may read the labels, the flags and the counters, not solve with the factors. What the library
itself does is asserted without the seam, in `BasisLuAssumptions.*`.

The same hooks drive the basis layer above it (`BasisLayerSeams.*`): each reaction to an update outcome, the
rounds of a repair, a re-basis that is given up, and a random run that checks the stated bounds on
factorizations and removals. `FeasibilityKernelSeams.*` drives the feasibility phases with the same hooks: a
refactorization inside a pricing pass, a direction that is never finite, a repair before an iteration, a seeded
start without a factorization, a multiplier that points at a side that does not exist, and a floating-point mode
that foreign code changed inside the solve.

## A fifteenth seam, on the QP kernel's feasibility phases (0.2.3)

`hven/detail/qp/kernel/feasibility_kernel_seam.h` holds `FeasibilityKernelSeam`: per-thread hooks, compiled only
under `HVEN_TESTING` and read only by `hven_qp_seam_tests` (`FeasibilityKernelSeams.*`). They sit in
`src/qp/kernel/feasibility_kernel.cpp`, hven's own Apache-2.0 code: no deviation, no `notices/` entry.

* `after_phase0(x)` may move the point before the first iteration; activities and shifts are then formed at the new
  point.
* `on_end_point(x)` may move the point before the end-point tests read it; activities and shifts are then formed
  at the new point.
* `refuses_superbasic(label)` answers in the basis layer's place that a label cannot become superbasic, which the
  layer does for a broken precondition only.
* `hides_after_release(label)` takes a label off the list of violated sides, once, right after a release.
* `barred_at_return(label)` says at the return to a saved point that repairs have barred a label.
* `on_multipliers(pi, updated)` may change the multipliers of phase 1 after the check of their solve. `updated` says
  whether the factors were updated since they were made.
* `skips_opening()` leaves out the opening of the snapped pairs, as a wrong order of the late steps of phase 1 would.

**Why it is needed.** The final correction, the release of failing rows, the return and the test of the point put
back into its bounds are the answer to rare points. A chosen point off its working rows (phase 0 puts the basic
variables of any start onto them), a refusal by the layer and a column removed twice by repairs between
a release and the return are not known to follow from any input. A failing row that phase 1 does not see after a
release cannot follow from one: its violation is above the limit, half the limit makes it a violated row, and the
rounding error of its activity is below the rest. An error of the multipliers that comes from updated factors is
rounding noise, so what the factorization before a move of the row sides prevents cannot be shown from input.
Nor can the check that the row sides are moved only after the opening was tried: the order of the calls sees to it.
**What it is not faithful for:** `barred_at_return` gives the answer, not the state: the layer's removal counts stay
as they are, so a test may read which way the return went, not what a later repair would do. The errors that the
tests give to `on_multipliers` are larger than any an accepted solve leaves: they show what the rule does, not how
often it is needed.

## A sixteenth seam, on the QP kernel's optimality phase (0.2.3)

`hven/detail/qp/kernel/optimality_phase_seam.h` holds `OptimalityPhaseSeam`: per-thread hooks, compiled only
under `HVEN_TESTING` and read only by `hven_qp_seam_tests` (`OptimalityPhaseSeams.*`, `OptimalityPhaseEnds.*`,
`StepThatRoundsUphill.*`, `OptimalityPhaseCorrection.*`, `OptimalityPhaseSequence.*`, `FinishedPointSeams.*`,
`ReducedSpaceSeams.*`, `JudgedSolves.*`, `StoppedLoop.*`, `RenewedDirection.*`, `SlowNewton.*`, `RefusedStep.*`,
`SideOfALabelPutBack.*`, `ResetBesideAFactor.*`, `Circle.*`, `LabelChange.*`, `WithoutUnits.*`,
`LabelTrial.*`, `NoBoundWithTheThird.*`, `RefusedByTheTrial.*`, `Remembered.*`, `WithoutTheBoundOfTheOthers.*`,
`MayNotJoin.*`, `WithTheRowOfItsColumn.*`, `HeldTogether.*`, `DualRuleSeams.*`, `HeldAgainWithoutAStep.*`,
`AskedNewtonStep.*`, `AskedStepAtABound.*`, `StepWithinNoise.*`, `Ledger.*`, `LedgerOfPhaseOne.*`, `LeastIndex.*`,
`PlaceOfPhaseOne.*`, `SecondChance*.*`, `ReducedExchange.*`, `SpoiledFactor*.*`).
They sit in `optimality_phase.cpp`, `reduced_space.cpp` and `finished_point.cpp` of `src/qp/kernel`, hven's own Apache-2.0 code: no deviation, no `notices/` entry.

* `on_multipliers(pi, updated)` may change the solution for the multipliers after the check of the solve, and
  `on_direction(d, updated)` the direction that is about to be followed. `updated` says whether the factors were
  updated since they were made. `on_refinement(pi)` may change the multipliers of the second solve, which the
  rule by column asks for, before they are compared with the first ones, and `on_second_solve(outcome)` the
  outcome of that solve, so that it has failed. Of the failures of a solve only `kNonfiniteSolve` comes with
  usable factors.
* `on_rates(rates)` may change the rates of a direction, by label, before the ratio test reads them.
* `on_entering(column)` may change the entry of the column that is to replace a basic label, and say that repairs
  have barred it. The choice of the entering label and the update of the factor of the reduced Hessian read the
  altered entry, the exchange of the basis its own: so a test can put that factor alone off.
* `refuses_step()` is asked for each direction that could be followed and may say that it cannot, as if its new point
  were not finite. `refuses_end_point()` refuses the end point where it is tested: after a reset, and where phase 1
  hands over.
* `on_change(change, label)` may alter the exact change of the objective between the two stored points of a step from
  a point that fails the test of the second order. No other step asks for it. `label` is the one that stops the step.
* `refuses_ray()` says that the report on a ray without a side does not stand.
* `on_finished_point(x)` may move a finished point before its tests, `on_caps(tests)` may alter those tests, and
  `on_reading(outcome)` the answer of the basis layer to the reading of the basis, which only a solve that is to
  certify its answer asks for (`KernelOptions::certify_second_order`). `on_free(labels)` may alter the list of
  superbasic labels that the same reading takes from the states.
* `stops(iteration, carried)` is asked before each part of an iteration and may end the loop there, as if the
  reduced Hessian had no bound. `carries()` may name a held label that is from now on the released one, as if it
  had moved to where it stands.
* `is_late()` makes a Newton step the first one that needs the bound of the curvature, and `late_size` says how
  large the largest multiplier was before the step in front of it.
* `without_matrix()` is asked after each run of the loop over the labels that move together, and may take its matrix
  away, as if the reduced Hessian were not positive definite. `without_bound()` does the same with the bound alone.
  `on_bound(factor, kept, basis)` is told before each part of an iteration what is kept of the last bound, and the
  factor and the labels of the basis that it stands beside.
* `holds_back(label)` may keep a label out of the first choice of the labels that move together, so that it has to
  join by itself, and `on_trial(run, label)` may alter what is found for it then. Where several labels join together
  the run is over all of them, and `label` is the first.
* `own_column_ends_with_the_basis` ends the refusal of a label for the error of its own column where the basis changes,
  as every other refusal ends there.
* `ledger` leaves the ledger of releases out, or its refusals alone, `ledger_lines` gives it room for a few lines, and
  `free_releases` says how many releases after a milestone are not read, in both phases: with 0 each one is.
  `refuses(label)` refuses the release of a label as a line would, where the release is read.
* `repeats()` is asked before each part of an iteration and may make it do nothing but ask for another. No input is
  known that goes in a circle there, and the limit that ends one (`rounds_of_an_iteration()`) must be shown to end
  it.

Under `HVEN_TESTING` the solve also counts the rounds of the optimality phase, of which an iteration has at least
one, and throws `std::logic_error` above `4 (iterations + n + m) + 100`: the iteration limit does not end a circle
that counts no iteration, and a test must not hang in one.

**Why it is needed.** A solve that is off by much is caught by its own check, so how far updated factors put a
multiplier off is rounding noise, and what the rule against ends on such factors prevents cannot be shown from
input. The same holds for a rate that is noise on a bound, a step refused at a chosen place, and a column that
repairs have barred just before it is to enter. **What it is not faithful for:** a barred column is an answer,
not the layer's state, as for `barred_at_return` above; and an error in `pi` as large as the tests use is larger
than any an accepted solve leaves, so those tests show what the rule does, not how often it is needed. A stop at a
chosen place shows what is said of the point there, not that the loop would have to stop.

**Paths without a test.** No input is known that takes these, and no hook above leads to them:

* A held label is refused because its curvature has no certified sign, is released, and at the minimizer along its
  line, where the curvature has one, gets the trial that it did not have before. Between the two the labels of the
  factor would have to change so that the sign becomes certain, but each label that joins makes the curvature
  smaller, and its error does not shrink with it. `on_direction` changes only the direction that is followed, not
  the one that is read when a label asks to join.
* With one scale, a label that is released when no other is left has a slope within the tolerance and no sign of its
  curvature, before the second chance. Its multiplier was beyond the tolerance when it was released, so only rounding
  leads there. The same holds where its curvature has a sign and it is refused before it has moved: then it is held at
  its minimizer, and does not go back as by column.
* A label that is released when no other is left stays the last one if new factors are made and the same label is
  released again in the same iteration (`MayNotJoin.TheLastIsStillTheLastOnFreshFactors`). That this holds for no other
  label, and not in a later iteration, has no test. Without either limit such a label would go back once more before the
  second chance, where the solve now ends.
* At the minimizer along its line, where a label gets no bound or finds the factor full, it is held. It is marked as
  one not to be tried again in the same place only if it had been held before and has not moved. No test shows what
  a mark on the others would do. Such a label is wanted again there only if its multiplier is still beyond the limit
  for work: by rounding, or, if it has not moved, because it is within the larger limit up to which a label is kept.
  If the factor is full, its second release ends the solve with `kSuperbasicLimit`; marked, it would be passed over,
  and the end could be `kInexact`. If the factor has room, the second release can make a step; marked, it could cost
  the second chance or, if that is spent, the answer. A false answer is not in danger: the finished point is tested
  without the marks. For a label that is held because another side was added there is a test,
  `ALabelHeldAtAnotherSideIsNotSetAside`.

**Rules without a test of their own.** Tests run this code, but none would fail without the rule:

* The last question before an end is put only to held labels whose multiplier is within the limit up to which a label is
  kept. No test shows what it would do to the others whose refusal still stands. Without that refusal a label asks for
  its place in the factor again: if the factor is full, its second time at its minimizer ends the solve with
  `kSuperbasicLimit`, where it is now held. It would also be released before its turn.
* A held label with whose multiplier the end passes is left out before the ledger of releases is asked. No test shows
  the other order. A ledger that refuses such a label takes no milestone from then on: it stays in force to the end,
  costs its time again, and can refuse later releases.
* A label at a side is released in its order whether or not a trial has refused it. No test shows what the rule for held
  labels would do to it: it would be left as it is where the end passes with its multiplier. The point would still be
  within its limits, but the objective could be larger. If the finished point drops the multiplier of a row that the
  loop still counts, the point could also fail its test (`cert::passing_limit()`).
* The step of a label that is released when no other is left may be dropped for the second chance only before the label
  has moved. No test shows this for one that has moved to a side of a basic label where no column can enter the basis:
  the end is `kBasis`, and without the condition the label would be held and the solve go on.

`hven/detail/qp/kernel/reduced_unit_seam.h` holds `ReducedUnitSeam`, one per-thread switch under the same terms, in
`src/qp/kernel/reduced_hessian_run.cpp`: `every_unit_is_one` forms the bound of the reduced Hessian without units
(`RunInUnits.*`, `WithoutUnits.*`). The factor and the directions have to be the same with and without them, and
that is seen only beside a run without. `compares` forms the bound of every run once more without units, from the
same solutions, and counts the runs in which one of the two alone has a bound. **What it is not faithful for:** the
test of a pivot before a label joins, which then compares mixed numbers: the labels in the factor have the unit 1 and
the new one its own. It is a forecast, and no bound rests on it, but the solve is not always that of a kernel without
units. `compares` does not count a run that ends before the test of the eigenvalue.

`hven/detail/qp/kernel/reduced_reuse_seam.h` holds `ReducedReuseSeam`, per thread and under the same terms, in
`src/qp/kernel/reduced_hessian_run.cpp` and `reduced_start.cpp`. Solutions, matrices and bounds that a run over the
reduced Hessian has formed are taken over by the next one while the factors of the basis stay
(`ReducedReuse`). In a build with `HVEN_TESTING` every run and every column of a first choice that takes something
over is formed again from nothing and compared bit by bit; a difference throws `std::logic_error`. So each seam test
that solves a QP with the kernel is a test of this too. A number of other factors is nearly right as a rule, and no
result would show it. `off` keeps nothing, for whole solves side by side (`ReducedReuseSeams.*`, `OneAfterAnother.*`).
**What it is not faithful for:** `BasisCounters::solves` counts the solves of the second time, and
`BasisCounters::solves_saved` is less by as many; their sum, which the work limit of the certified readings reads, is
that of a production build. Nothing is compared while a test gives the solves other answers
(`BasisFactorSeam::on_solve`), because the second time would get others again.

### The origin of a step (0.2.3)

`SqpLadderSeam::kernel_steps` has one entry for each row of the top-level driver's history: whether the step is
the active-set kernel's (the internal switch `SqpSolverImpl::use_active_set_kernel`), and not the walk's or the elastic
ladder's. For a promoted second-order correction it says whether the correction was the kernel's. The rows of both engines say `kWalk`, the configured mode, and no public record tells them apart;
`ActiveSetKernelDriverSeams.*` reads it. A production build sets the flag on the internal row and has no reader.

## A seventeenth seam, on the QP kernel behind the QpProblem interface (0.2.3)

`hven/detail/sqp/kernel_qp_adapter_seam.h` holds `KernelQpAdapterSeam`: three per-thread hooks, compiled only
under `HVEN_TESTING` and read only by `hven_sqp_seam_tests` (`KernelQpAdapterSeams.*`, `KernelQpAdapterSigns.*`, `KernelQpAdapterModeSeams.*`, and
for what the SQP driver does without an answer of the kernel `ActiveSetKernelDriverSeams.*`, `KernelLastPoint.*`,
`KernelElasticRungs.*`, `KernelCorrections.*` and `KernelRestoration.*`). It sits in
`src/sqp/kernel_qp_adapter.cpp`, hven's own Apache-2.0 code: no deviation, no `notices/` entry.

* `on_result(solve, result)` is called after each solve of the kernel, with 1 or 2 for the solve of the call, before
  anything has been read from the result. It may change the result, or throw as if the kernel had.
* `on_reading(sides_let_go, certificate)` is called after each reading of an answer and may change it.
* `on_start(start)` is called once per call of the adapter, before its first solve, with what that
  solve starts from, and only reads it (`KernelCorrections.*`, `KernelRestoration.*`).

**Why it is needed.** The adapter refuses a step that is twice above the value at 0 where 0 meets every row, a
proof that does not hold on the problem as given, a point far off its rows, a number that is not finite, and
"infeasible" after a point has been found, and it restores its counters and drops the factors when the kernel throws.
No input is known that has the kernel do any of this, and none whose reading fails and then holds after a side was
let go, which the adapter refuses. **What it is not faithful for:** the state behind a changed
result, the basis layer's above all, is that of the solve as it was. So a test may read what the adapter
makes of the result and not how the kernel would go on from there.

## An eighteenth seam, on the SQP driver's inner boundary (0.2.3)

`InnerThrowSeam` (`hven/detail/sqp/inner_boundary_testing.h`) throws from inside one of the calls
that `InnerPlace` names (`inner_boundary.h`): those the SQP driver makes into a QP engine, the
equality basis or the quasi-Newton lift, before the call starts or after it has finished, in the
main solve or in a restoration sub-solve. No small problem makes a sound engine throw at a chosen
place. `tests/sqp/seam/test_sqp_inner_boundary_seams.cpp` throws at each of them and holds that
nothing leaves `solve()`, that the message says so, that no infeasibility is claimed and that a
claimed optimum is the problem's; that a `BackendError` thrown at each of them leaves `solve()`,
unless it is the refusal of a matrix for its numbers (`src/kkt/numeric_refusal.h`); and
that a walk which ended in an exception takes the rungs of the retry ladder that the same walk's own
failure takes. The restoration sub-solve runs the walk, or the active-set kernel where that is on
with no walk behind it, and sets no equality row aside, so it passes nine of the places; the test
holds which. How long the step would have been that an exception
left missing is not known, so the ladder tries a smaller region for it also where the walk's own
failure, with a short step, would not. The seam sits in the Apache-2.0 header that owns the
boundary (`inner_boundary.h`), and a library built without `HVEN_TESTING` has no trace of it.

FAITHFUL FOR: what the driver does with an exception, and the engine state a finished solve leaves.
NOT FAITHFUL FOR: an engine stopped halfway through its own work. The state such an engine is left
in is not constructed here; the boundary does not depend on it, because it discards all of it. Nor
for an exception after a projection of the equality rows: `EqualityBasis::reduce` writes the
subproblem last, and nothing that throws follows, so the tests throw before those calls only.

That a factorization's refusal arrives as one is shown with `FactorizeFaultInjector`, which is
faithful for the FIRST factorization of a session only. A refusal in the middle of a walk on the
sparse arm, after factorizations that succeeded, is not constructed.

## The linear injectors through the public handles (M8)

No new seam: `tests/solver/seam/test_backend_error_seams.cpp` (`BackendErrorSeam.*`),
compiled into `hven_solver_seam_tests`, arms the two existing linear injectors around
a whole `IpmSolver::solve` / `SqpSolver::solve`, to pin the backend half of the
exception contract (`core/errors.h`) end to end: a failure the engine can report
is a status, one it cannot is a `BackendError` that leaves `solve` with the
interrupted solve in `last_result()`. Each use stays inside the scope its
injector is faithful for (above):

- `AnalyzeFaultInjector` -- faithful in every scenario -- fails the interior-point
  engine's initial analysis (a status, `kNumericalError`) and the SQP's KKT
  analysis (a `BackendError` through the handle).
- `FactorizeFaultInjector` -- faithful only on a session that never factorized --
  fails a FRESH solver's first factorization, the interior-point engine's initial
  KKT factorization, which is exactly that scenario. Nothing after it is read: the
  solve ends on the status before a second factorization runs.

## Alternatives considered and rejected

- **Putting the two FAULT INJECTORS inside the session files** rather than at
  the adapter boundary. Rejected — not on principle, but because the boundary
  carries them perfectly well: both injectors substitute the result of a call
  the adapter itself makes, so nothing is lost by intercepting it one frame
  out, and the derived files stay clean diffs against upstream. That reasoning
  is what makes the boundary the preference; it is also what makes the
  did-the-write-execute observable a genuine exception rather than a
  precedent-by-erosion, since there the boundary demonstrably cannot see the
  fact at all.
- **A fully virtual `FactorSession` interface**, letting tests substitute an
  entirely fake session implementing the same interface. This WOULD let the
  MKL "succeeded, then fails" scenario be tested faithfully (the fake
  controls 100% of the session's observable state, including
  `has_numerics()`/`epoch()`). Rejected because it adds permanent
  virtual-dispatch overhead to a call path that is otherwise a direct,
  non-polymorphic call in every build (production and test alike), for a
  gap that is already disclosed and bounded rather than silently wrong,
  and because it would make the two backend adapter files share
  significantly more structure than `src/CMakeLists.txt`'s "the sparse
  engines share no code at all" design currently commits to. If a future
  task needs the deeper scenario tested (or needs the virtual boundary for
  an unrelated reason — e.g. actual runtime backend selection), revisit
  this decision then rather than paying the cost speculatively now.
- **Overriding just the adapter's `backend_code` local after a real,
  successful backend call**, without skipping the call. Rejected: creates an
  inconsistent state (the outcome reports failure while the session's own
  `has_numerics()`/`epoch()` still reflect the real success underneath),
  which would make a "passing" test prove nothing about the real
  invalidation contract. This is exactly why `FactorizeFaultInjector` skips
  the call instead of overriding its result.

## Guard tests: the other half of this repo's cross-backend coverage

Fault injection covers paths no real backend takes. The complementary need —
confirming the evidence-honesty invariants hold against whichever backend a
given build actually links — is covered separately, by
`tests/linear/test_symmetric_factor_evidence_invariants.cpp`: written once,
BUILT to compile and run on both platforms (unlike
`test_symmetric_factor.cpp`, which is MKL-specific and gated
`if(NOT APPLE)`). Linux and Windows CI compile and execute the MKL halves of
the platform-split tests; macOS CI compiles and executes their Accelerate
halves against the real framework, including the Accelerate inertia-query
fault-injection test. The Linux stub lane remains an additional syntax-only
check of the Apple halves. The file asserts properties that hold by
construction regardless of which backend answers them (a present
`perturbed_pivots` is never negative; an absent one implies
`supports_partial_solve() == false`; `zero_is_derived` matches the
per-backend semantics table). The one assertion that needs to know which
backend it is running against uses the standard `__APPLE__` predefined
macro rather than a hand-rolled build option, so there is nothing beyond
`src/CMakeLists.txt`'s own platform split to keep in sync.

A second unconditionally-compiled, internally platform-split file follows
the same convention:
`tests/linear/test_symmetric_factor_pardiso_only_options.cpp` asserts the
construction-time behavior of the two options this file is named for, which
now diverges between them per the backend-neutral ordering mapping
(`hven/linear/symmetric_factor.h`'s own doc comment on `Options::ordering`):

- `Options::weighted_matching`: still Pardiso-only. A non-default value
  (`true`) THROWS `std::invalid_argument` at construction on Accelerate,
  which has no matching analogue, under `#if defined(__APPLE__)`; the
  inverse guard — the same value does NOT throw on the MKL platform, where
  it is a real Pardiso option — runs under `#else`.
- `Options::ordering`: NO LONGER Pardiso-only. Every `Ordering` value now
  maps onto a real Accelerate order method (`kBackendDefault` ->
  `SparseOrderDefault`, `kMinimumDegree` -> `SparseOrderAMD`,
  `kNestedDissection` -> `SparseOrderMetis`, `kParallelNestedDissection` ->
  `SparseOrderMTMetis` with an OS-availability downgrade to
  `SparseOrderMetis` on a host that lacks it), so the Apple half now asserts
  ALL FOUR values are ACCEPTED (never throw) at construction — the mapping
  itself is resolved later, inside `accelerate_ordering_code()`
  (`src/linear/symmetric_factor_accelerate.cpp`) at `analyze()` time, not at
  construction. The MKL-side `#else` half already accepted every non-default
  value (real Pardiso options), and now additionally covers
  `kMinimumDegree`.

This file also covers six more Pardiso-only options plus one
Accelerate-only one, all following the identical throw/no-throw split by
themselves in ISOLATION — three of the six additionally interact with
each other or with `ordering`, and the paragraph right after this list
covers exactly which combinations still throw on MKL (see
`docs/notes/consumed-surface-audit.md` for the backend consumed-surface survey
each option answers):

- `Options::matrix_scaling`, `Options::pivot_strategy`,
  `Options::factorization_algorithm`, `Options::solve_parallelism`,
  `Options::conditional_reproducibility_threads`, `Options::collect_factor_mflops`: Pardiso-only.
  Any non-default value THROWS `std::invalid_argument` at construction on
  Accelerate, under `#if defined(__APPLE__)`; on MKL, under `#else`, a
  non-default value BY ITSELF (against otherwise-default sibling options)
  does NOT throw — but `matrix_scaling`, `cnr_threads`, and
  `factorization_algorithm` each carry a further requirement on other
  options that DOES throw when unmet, detailed next.
- `Options::accelerate_zero_tol`: the inverse case — Accelerate's
  OWN option. A present value does NOT throw under
  `#if defined(__APPLE__)`, and THROWS `std::invalid_argument` under
  `#else` (MKL has no zeroTolerance concept for it to override).

The MKL `#else` half also covers the documented MULTI-OPTION interactions
`symmetric_factor_mkl.cpp`'s constructor validates (see that file's own
Intel-documentation citations): matrix scaling requires weighted matching
on this backend's matrix type (`matrix_scaling == true` without
`weighted_matching == true` throws); CNR mode (`cnr_threads > 0`) requires
`ordering == kNestedDissection` exactly (every other value, including
`kBackendDefault`, throws); the two-level factorization algorithm
requires `ordering` to be `kNestedDissection` or
`kParallelNestedDissection`, and requires both `matrix_scaling` and
`weighted_matching` to stay `false`. These interaction throws only exist
to test on MKL, where the individual fields are accepted at all — a
non-default value of any of the fields involved already throws
unconditionally on Accelerate before an interaction could matter.

Like `test_symmetric_factor_evidence_invariants.cpp`, its Apple half rides
the Accelerate syntax-check lane (`scripts/check_accelerate_syntax_linux.sh`)
and also compiles and executes against the real framework in macOS CI.

### Factor-size evidence's PardisoIparmObserver coverage

`Options::collect_factor_mflops`'s five sibling knobs (`matrix_scaling`,
`pivot_strategy`, `factorization_algorithm`, `solve_parallelism`,
`cnr_threads`) extend `PardisoIparmObserver`
(`hven/detail/linear/fault_injection.h`) with the identical
did-the-write-execute pair the `ordering`/`weighted_matching` amendment
established, at the same write sites inside `FactorSession::analyze`
(`pardiso_session.cpp`). `collect_factor_mflops` itself gets the same
pair, gating iparm[18] alone -- its sibling iparm[17] (the nonzero-count
request) is written UNCONDITIONALLY, every `analyze()` call, with no
Options field and therefore no flag to observe: see
`FactorSession::factor_nonzeros()`'s own doc comment
(`pardiso_session.h`) for why that entry needs no gate at all.
`tests/linear/seam/test_fault_injection.cpp`'s `PardisoIparmObservation` suite
asserts, for each guarded knob: the default-Options case leaves its
`*_was_written` flag `false`, and each non-default value sets it `true`
with `*_written_value` equal to the knob's own fixed contract code
(`PivotStrategy`: 0 / 1 / 2 / 3, EXACTLY Intel's documented iparm[20]
codes; `FactorizationAlgorithm`: 0 / 1; `SolveParallelism`: 0 / 1 / 2,
EXACTLY Intel's documented iparm[24] codes; `matrix_scaling`: 1;
`cnr_threads`: the requested count; `collect_factor_mflops`: iparm[18]
alone). Unlike the original two fields, none of these is independently
known to need the flag to settle an otherwise-ambiguous value-level
comparison on the MKL currently linked — they carry it for the same
symmetry and mutation-resistance reasons the `weighted_matching` field
already does. A companion functional test in the same file exercises the
public-API consequence end to end: `factor_nonzeros` is present after
every successful factorization regardless of `collect_factor_mflops`;
`factor_mflops` tracks that option exactly.
`tests/linear/test_symmetric_factor_evidence_invariants.cpp` carries the
backend-conditional twin of that same check (MKL vs. Accelerate),
following `ZeroClassDerivationMatchesTheBackendContract`'s own
`#if defined(__APPLE__)` pattern — including that `collect_factor_mflops`
itself throws on Accelerate (it is Pardiso-only, unlike the always-on
`factor_nonzeros`/`factor_size_bytes` fields), so that file's coverage of
it is internally platform-split rather than shared, mirroring
`test_symmetric_factor_pardiso_only_options.cpp`'s own convention. This
evidence lives on `FactorizeOutcome`, not `SolveInfo` — it is read at the
same point in the lifecycle as `InertiaEvidence` (right after a
successful numeric factorization), and a solve does not refresh it.

### A canary for a design decision's backend-default premise

`PardisoIparmObserver` also carries the `post_pardisoinit_*` trio — the
second sanctioned deviation above, not a general-purpose `FactorSession`
accessor: `iparm[10]`/`iparm[33]`/`iparm[18]` are captured directly inside
`FactorSession::analyze`, `#ifdef HVEN_TESTING`, right after `pardisoinit()`
runs and before that same function's own phase-11 call gets a chance to
overwrite two of the three. There is no boundary-side equivalent the way
`ordering_iparm()`/`weighted_matching_iparm()` are for the first deviation —
see that file's own doc comment on why no unconditional accessor for these
three entries would answer the right question once `analyze()` has returned.
`test_fault_injection.cpp`'s
`BackendDefaultPremise.MklPardisoinitLeavesScalingAndCnrAtZero`
uses the first two fields to pin a premise a retarget design decision relies
on (`docs/notes/retarget-design.md`): that choosing not to grow the `Options`
surface a write-the-default semantic for `matrix_scaling`/`cnr_threads`
is safe only because pardisoinit already leaves both entries at 0 on the
linked MKL, making "hven doesn't write it" and "the migrating engine
writes 0 explicitly" the same act in effect. If a future MKL version
moves either default, this test fails instead of that equivalence
silently breaking. The third field's value (iparm[18]) is recorded in
the same test via `RecordProperty` and a diagnostic print, not asserted —
it durably reproduces a pardisoinit-default observation this project
previously only made by hand (`Options::collect_factor_mflops`'s own doc
comment, `include/hven/linear/symmetric_factor.h`), without pinning any
decision to it.

The don't-write-state amendment (`docs/notes/retarget-design-sqp.md` §2.4) added a
second, load-bearing canary on the same capture point:
`BackendDefaultPremise.MklPardisoinitDefaultsTheRefinementCapAndPivotPerturbExponent`
asserts `pardisoinit`'s own iparm[7] (full-solve refinement cap) and
iparm[9] (pivot perturbation exponent) values on the linked MKL — the
EFFECTIVE values `max_refinement_iters = std::nullopt` and
`pivot_perturb_exp = std::nullopt` inherit, which the SQP retarget's census
byte-identity depends on. An MKL default move must become a failing test,
never a silent census break. The canary's own first run performed exactly
its job for iparm[9]: the design note predicted 13 (Intel's documented
default for NONSYMMETRIC matrices, mtype = 11), and the value observation —
confirmed by a standalone `pardisoinit` probe outside hven's session code —
shows 8 for mtype = -2 on the linked MKL, matching Intel's documented
symmetric-indefinite default and `docs/notes/retarget-design.md`'s own row for
this entry. The canary pins the observed 8, and the note carries a declared
amendment recording the correction and its evidence
(`docs/notes/retarget-design-sqp.md` §2.4) — a declared re-derivation, never a
silent adaptation.

Phase C added a third canary on the same capture point, closing the one
`pardisoinit`-default premise that had none:
`BackendDefaultPremise.MklPardisoinitAlreadyRequestsTheFactorNonzeroCount`
asserts `pardisoinit` leaves iparm[17] (the factor-nonzero-count request) at
−1 for mtype = −2 on the linked MKL. That is the whole of the §11 ledger row
7 argument (`docs/notes/retarget-design-sqp.md`) for hven's **unconditional**
`iparm[17] = -1` write — the one iparm write gated by no `Options` field, and
one the dissolved seam never made in any phase. Row 7 calls the write
delta-free rather than merely unobserved *because* the backend already
defaults the entry to the same value; if a future MKL moves that default, the
write becomes a live behavioural difference, and this test is what makes that
loud. The pinned value is a two-source observation (hven's own session via
this capture point, plus a standalone `pardisoinit()` probe outside hven's
session code: −1 for mtype = −2 and for mtype = 11 alike, MKL 2026.0.1 build
20260612) — the shape the iparm[9] correction established, applied before
rather than after a prediction could go wrong. What it pins is the *backend's*
default, not the act of hven's write: the two are indistinguishable by value
precisely because they agree, and nothing rests on the act, because an
unconditional write has no don't-write state to be told apart from (contrast
the `was_written` flags `max_refinement_iters`/`pivot_perturb_exp` need).

## Per-backend arms, and the divergence register

The two sections above cover cross-backend *contract* coverage. This one
covers the other case: a test whose subject genuinely reads a different
number on Accelerate than on MKL Pardiso, where neither number is wrong.

**The convention is a per-backend arm, never a widened tolerance.** A pin that
diverges is split under `#ifdef USE_ACCELERATE_SPARSE` (the SQP suite's
predicate; `#if defined(__APPLE__)` in `tests/linear/`, which has no such
option), with each backend asserting *its own observed value*. The MKL
assertion is never relaxed to accommodate the Apple one, and the pair is never
replaced by an inequality or a loosened tolerance that both happen to satisfy
— a range that admits both numbers stops detecting a regression in either. The
`suspect_escalations` precedent is the standing example. Worked instances live
in `tests/sqp/test_continuation.cpp` (303 / 304 factorizations),
`test_hs_sweeps.cpp` (3719 / 3717 minors), `test_hs_battery.cpp` (862/859 vs
861/858 minors) and `test_ssn_engine.cpp` (the weakly-active tie).

**The register.** `docs/notes/2026-08-14-accelerate-divergence-register.md`
records each such divergence: what was observed, where, on what evidence, and
what the test was changed to assert as a result. An entry is not a bug report
— most of them are a trajectory that forked without changing an answer — and
an arm should not be committed without one, because the arm alone records
*that* the numbers differ and never *why the difference is acceptable*.

**Its evidence bar is asymmetric, and deliberately so** (the register states
this in full; repeated here because it governs whether a new arm may be
written at all):

- **Counters, states and lists** carry no machine, thread or configuration
  context, so a count that reproduces across macOS CI runs is committable as
  an asserted per-backend value. A CI run on `github-macos26-arm64` *is* a
  real observation — CLAUDE.md's rule bars invented values, not measured ones.
- **Floats are not.** hven's Accelerate session stores `num_threads` without
  applying it to any backend call, so nothing pins the reduction order on that
  lane. A float row needs two-run byte agreement before it may be committed,
  and a column that fails that bar is **reported, not asserted** on Accelerate
  (register entry M3-3 is the worked case: five `{:.9e}` residual columns
  asserted on MKL, reported on Apple). An unobserved Apple value stays
  `UNOBSERVED` — never zero-filled, never interpolated from the MKL arm.

**The reference build, for route pins** (M7; register M3-8, M3-9, W-1). An
exact *route* pin -- minors, factorizations, `dep_*` / certificate / saddle /
latch counters, the status of a capped or knife-edge fixture -- is a statement
about one build: Linux, x86-64, clang, MKL Pardiso at its AUTO dispatch **on
the derivation box's CPU**. `tests/support/route_reference.h` defines
`HVEN_TEST_ROUTE_REFERENCE` (1 on that build, 0 elsewhere, derived from
`__linux__`, `__x86_64__`, `__clang__`, the absence of `USE_ACCELERATE_SPARSE`,
and `HVEN_TEST_REFERENCE_DISPATCH`). The last is decided at configure time, on
the host that builds the tests: `tests/CMakeLists.txt` `try_run`s
`tests/support/mkl_dispatch_probe.cpp`, which reads the CPU vendor, its
AVX2 / FMA / AVX-512F bits and `mkl_cbwr_get_auto_branch()` and matches them
against the box's signature (`mkl_dispatch_signature.h`: `AuthenticAMD`, AVX2,
FMA, no AVX-512F, auto branch `MKL_CBWR_AUTO` -- MKL names no concrete CNR
branch for that CPU). Only a match is the reference; a probe that fails to
compile or run is off-reference; an unobserved dispatch stays off-reference
until a measurement admits it. The rule exists because MKL picks its kernels
per CPU: CI run 40985070468 passed attempt 1 and failed 39 route cells on
attempt 2 with the same commit, image and `x86-64-v3` binary, on a runner whose
native compile reported AVX-512/AVX10.1 (WX-R13). Configure prints the
verdict (`hven tests: MKL dispatch ... -> REFERENCE` / `OFF-REFERENCE`) and
writes it to `<build>/tests/hven_mkl_dispatch.txt`;
`-DHVEN_TEST_ROUTE_REFERENCE_DISPATCH=OFF` forces the portable arms on any host
(the local proof that they compile and pass). `route_reference.h` refuses to
compile without the definition, so no test target can default to the
reference. The arm shape is
`#if HVEN_TEST_ROUTE_REFERENCE` -- the pin, **verbatim** -- `#else`
`record_off_reference_route(key, observed)` plus the fixture's portable
contract (status in its honest set, the KKT battery if kOptimal, the oracle
objective where convex). Windows MKL is off-reference too: it is a second MKL
*build*, not a second version. This replaces the per-backend counter arm for
this class: no Accelerate or Windows counter is committed for a route, because
a route counter inherits the float nondeterminism that chose the route (M3-8).
A lane-observed counter arm outside the class needs three agreeing lane runs.
`RouteReference.TheReferenceBuildRunsAtMklsAutoDispatch` fails a reference
build run with `MKL_CBWR` set, since a forced CBWR branch invalidates every
route pin, and fails a reference binary run on a host whose dispatch signature
is not the box's (a build carried from the box to another machine); on every
build it records the observed signature as the `mkl_dispatch` gtest property. Reviewers diff the reference arm against its pre-conversion text;
zero changed lines inside `#if HVEN_TEST_ROUTE_REFERENCE`. Design:
`docs/notes/2026-10-m7-wx-ci-design.md`.

**Counts that the last bits decide.** Some readings differ between the reference
host's Release and Debug builds, and what separates the two is the arithmetic
(fused multiply-adds, which the Release flags turn on through the SIMD target),
not the build type. A Debug build given `-march`, or a run under
`MKL_ENABLE_INSTRUCTIONS`, is on the reference host and reproduces neither
column as a whole. A test with such a count asks
`hven::test_support::rounding_column()` (`route_reference.h`): it asserts the
exact count for `kRelease` or `kDebug`, and for `kNone` what the count is there
to guard (the status, a relation between two arms, a budget, or a band with its
width explained). The answer is recorded as the gtest property
`rounding_column`, so a run's XML shows which arm it took.

**A route claim across two processes is a route claim too** (`QpDump.PythonReader`).
The dump self-test (`tests/qp/oracle_harness/qpio_selftest.py`) replays a
fixture once in the version-1 route's process and once, from the version-2 dump
the library wrote, in a fresh process. Its reader/writer claims stay exact on
every platform: the written dump's every solve input (`infinite_bound`, opts,
overrides, `hkc`, the problem and seed sections) is bit-equal to the fixture's.
The equality of the two replays' result files is a route claim: asserted line
for line on the reference build only (the third argument, CMake's
`_hven_reference_dispatch`, the probe verdict behind `HVEN_TEST_ROUTE_REFERENCE`);
off it the `status` line must agree and any other differing line is printed as
`UNOBSERVED-ROUTE`, not failed. Observation behind the rule: on the GitHub macOS
runner (Apple Accelerate, `VECLIB_MAXIMUM_THREADS=1`) the two processes,
replaying bit-equal data, returned different walk counters on
`walk-degen/Aq_CRESC100_m12_soc.txt` (arms `cr` and `on`: `eqp_polish_steps`
13 vs 14, `border_refine_steps` 220 vs 231, same status) at `f651ed1f8` and
again at `6fa60cf3d` (run 49460477885 attempt 2, 2026-12-15; attempt 1 of the
same run passed). 220 pinned repeats on an M1 Pro (Apple clang 21, macOS 27.2)
did not reproduce it; it has not been seen on Linux or Windows.

**Origin entries `D14`–`D19`/`D22` are cited but not readable here.** The SQP
suite arrived carrying citations to four origin notes
(`2026-07-28-accelerate-audit-checklist.md`,
`2026-07-29-accelerate-audit-results.md`,
`2026-07-31-accelerate-second-pass-results.md`,
`2026-08-01-accelerate-register-3.md`) that did not migrate into this
repository. The register keeps its own `M3-n` numbering rather than continuing
the `D`-series, for the reason it states: the origin's highest number is
unknown from inside this tree, so a guessed `D20` could collide. Every
`D`-series citation in the suite now either points at the register row that
succeeds it (`D19` → `M3-2`) or carries an explicit not-migrated marker naming
the comment itself as the citable record, because the observation is quoted
there in full. **A new divergence gets an `M3-n` register row; it does not get
a new `D` number.**

## The migrated SQP suite

`tests/sqp/` is the test suite that arrived with the SQP engine at M3 phase A,
imported at its archived tag and then retargeted onto `hven::linear`. It is
its own CMake target until RS-6a, `hven_sqp_tests` (`tests/sqp/CMakeLists.txt`; since RS-6a only the SQP engine's own
contract lives there, the rest of its sources went to the executable of their component directory), built
under sandbox-matched flags so its pinned trajectories reproduce the numbers
they were derived under; `tests/sqp/support/` carries the parametric problem
families and scale fixtures the pins are built on, shared with `bench/`.

What it asserts, in the currencies this project treats as binding:

- **Counter pins** — majors, QP minors, factorizations, per-phase escalation
  counts — asserted as exact values, per backend where they diverge (above).
  Counters are the asserted currency (CLAUDE.md §7); wall-clock is
  informational and is never asserted.
- **Trajectory pins** — `{:.9e}`/binary64 constants for iterates, objectives
  and multipliers, context-pinned three ways (machine, build configuration,
  thread count) as the float rule below requires.
- **Corpus and battery cells** — `test_corpus_cells.cpp`,
  `test_hs_battery.cpp`, `test_warm_start_battery.cpp` compare against the
  committed artifacts under `bench/baselines/`, byte-strict on every asserted
  column, with any licensed exception named as a single cell rather than a
  widened comparator.

Two standing notes on running it. The suite is green under `ctest`, which
runs **one process per test** — that is the asserted currency. Running the
whole former `hven_sqp_tests` binary (today: `hven_bench_tests` holds the failing test) as a single process fails
`CorpusTask6bPhaseB.TheShippedKSsnConfigurationIsUnmovedByTheFourLevers`
through cross-test in-process interaction; this is pre-existing, was verified
present at the B4 base by stash-and-rerun, and is out-of-contract usage rather
than a regression. And `MKL_NUM_THREADS=1` is the asserted configuration for
every counter and float claim.

**Owed, not yet written: this entry's translation-unit half.** The
header/TU structure of the SQP layer — relocated out of the now-retired
`include/hven/detail/sqp/` and `src/sqp/` by M3 phase C's R-batches, and
today spread across `include/hven/{core,qp,model,drivers}/`,
`include/hven/detail/{kkt,qp,warmstart,globalization}/` and `src/kkt/` — is
still under active decision in that phase (the flag-regime change,
and the TU splits and the PCH-membership/source-count
tripwire), and the entry that describes it is deliberately deferred to those
tasks rather than pre-written against a structure that is not yet ruled.
What is written above is the suite as it stands and does not depend on that
outcome.

## Amending a pinned artifact: sweep its consumers in the same commit

CLAUDE.md §7's rule is that an intentional break of a pinned or reproduced
value is **declared and re-derived explicitly, never silent**. This section
adds the half that rule leaves implicit, and that this project has already
paid for once: *declaring* an amendment is not the same as *landing* it.

**The protocol.** A commit that amends a pinned artifact — a
`bench/baselines/` CSV cell, a golden-rig expected-table row, a pinned counter
or constant in a test — must, in that same commit, sweep every consumer of the
artifact and update or except each one. Three consumer classes, all of which
have to be searched for explicitly, because none of them is found by building:

1. **Direct consumers** — tests that read the artifact and assert its content.
2. **Scorers and derived figures** — anything that computes a summary *from*
   the artifact (a rate, a count of rows in a class, a verdict). These are the
   easiest to miss, because they never quote the amended cell: they quote a
   number derived from it, which moves without ever mentioning why.
3. **Cross-comparisons** — tests that compare the artifact against a *second*,
   frozen artifact. These are the ones an amendment cannot simply propagate
   into: a frozen resweep artifact is evidence and is never edited to match, so
   the comparison takes a **named single-cell exception** that asserts the
   licensed *shape* of the difference, never a widened or skipped comparator.

The sweep is part of the amendment, not follow-up work. An amendment that
declares itself in a commit message while leaving its consumers red has
declared nothing to anyone who was not reading that message.

**The episode this is the repair for.** `a1b42ca` amended
`bench/baselines/2026-08-06-corpus/walk_baseline.csv`'s
`f7_n10000_path_physics` row — a properly adjudicated, properly declared break,
accepted by an execution review that re-derived all four of its grounds. It
landed without the consumer sweep. Three tests consume that baseline, one from
each class above:
`CorpusBaseline.TheCommittedWalkBaselineScoresToItsDocumentedVerdict` (a scorer
— two derived figures moved, DNF rows 11 → 10 and G4 escape rate per QP 0.6667
→ 0.6369, neither of them the amended cell),
`CorpusBaseline.TheReSweptWalkArmIsCounterIdenticalToTheCommittedBaseline` and
`CorpusTask6bRepair.TheWalkArmIsCounterIdenticalAcrossTheD0Repair` (both
cross-comparisons against frozen resweep artifacts that correctly still carry
the pre-amendment content). All three went red **on Linux and macOS**, and
stayed red across several commits until `31e57b0` swept them — updating the two
derived figures by re-scoring the amended file, and giving the two
cross-comparisons a `kGateBAmendedCells = {"f7_n10000_path_physics"}` exception
that asserts the licensed shape (baseline `Optimal`, frozen `dnf_budget`) and
asserts that exactly **one** comparison was excepted, so the exception cannot
widen to cover a real regression. The other 56 cells stayed byte-strict.

The cost of the miss was a multi-commit red window on two lanes for a change
that was correct on its merits. Nothing about the amendment was wrong; only its
reach was under-counted.

**Post-U0 addendum (2026-08-16).** The names above are the ones the episode
had. The flag-unification event re-derived the walk baseline into a new dated
directory — `bench/baselines/2026-08-16-u0-corpus/walk_baseline.csv` is the
baseline of record now, the 2026-08-06 file is frozen evidence, and the sweep
ran with the repoint rather than after it. Two of the three consumers above
changed shape in the process: the first cross-comparison was renamed
`CorpusBaseline.TheReSweptWalkArmIsCounterIdenticalToTheFrozenPreU0Baseline`
and, with the D0-repair twin, converted to **frozen-vs-frozen** — both now read
the pre-U0 baseline through a second define, because the continuity they assert
is a historical claim about origin-era artifacts and the flag unification ended
the live half of it. The scorer still reads the baseline of record, and its
figures were re-derived (unchanged) at the event.

## The golden-numerics rig

`tests/golden_rig/` is the instrument that gates both engine migrations. It
runs a fixed set of traces — each pinning one clause of the frozen linear
interface contract — against `hven::linear` through one abstract
`SeamUnderTest` surface. It was built to prove old-vs-new reproduction against
the two seams `hven::linear` replaced; those two adapters are retired, and
the committed expected tables, derived against them, remain as the regression
record for the native arms.

### Running it

The **native arms need nothing but this repository** and run in `ctest` on
every build, so the harness, the recipes, the comparison engine and the audit
tooling are all exercised continuously:

```bash
cmake --preset linux-clang-release
cd build && ninja && ctest --output-on-failure
```

The old-seam adapters (`seam_psiopt.cpp`, `seam_sqp.cpp`) and their CMake path
options (`HVEN_RIG_PSIOPT_SEAM`, `HVEN_RIG_SQP_SEAM`) have been removed, so the
rig is the native seam only; passages of this section that describe old-seam
arms are historical (they record how the committed expected tables were
derived and what the old seams did).

`MKL_NUM_THREADS=1` matters and is not decoration. Every asserted run pins
threads to one by the mechanism the seam under test possesses; the native arms
do that per-instance **on MKL**. The two old seams' MKL arms (PardisoLDLT
underneath both) have no thread control of their own either, so the rig pins
the process for them (an in-process guard, which the environment variable
backs up for the window before the backend first reads it). The psiopt old
seam's **Apple** arm is the one exception: it DOES have its own control
(`AccelerateLDLTTPP::set_num_threads()`, which resolves to Apple's
`BLASSetThreading` on macOS 15+ -- per-calling-thread, thread-local storage,
binary single-vs-multi semantics rather than an exact count), reported as its
own mechanism (`ThreadPinMechanism::kSeamThreadLocalBinary`) rather than
folded into the MKL arms' process-global one; that arm is UNOBSERVED on every
committed row (never compiled or run), so this asymmetry has not yet mattered
in practice. Every recorded row carries the mechanism and the value it pinned
to.

**On Accelerate the native arm pins nothing, and records that.** hven's
Accelerate session stores `Options::threads` so `adopt()` can round-trip
the options faithfully and applies it to no backend call — the surface calls
per-instance thread control best-effort-absent on this backend rather than
fabricating one. The arm therefore reports mechanism `absent`, value `0`, and
every `native@accelerate` row in `expected/` carries that pair. The reader
still compares a float row only against a run whose own mechanism matches, so
an unpinned row never stands in for a pinned one; what replaces the pin's
protection against thread-count nondeterminism is the requirement that
Accelerate rows reproduce byte-identically across two separate CI runs before
being committed (see the `accelerate-derivation` banner in each table).

One leg deliberately escapes that pin: T8's unasserted smoke leg, whose whole
subject is what happens at more than one thread. It requests an explicit count
above one, which overrides the environment setting either way — **on the native
arms through the seam's own per-instance control (MKL; on Accelerate the count
is stored and applied to nothing, as above); on the SQP old-seam arm through
the rig's process pin (that seam has no control of its own); on the
interior-point old-seam arm through that seam's OWN control — process-global
env on MKL/Linux via the rig pin, and on Apple the version-split mechanism
its adapter reports (thread-local binary on macOS 15+, process-global env
earlier)** — so
the trace measures something real under the invocation above rather than
comparing a run against itself. No other leg does this, and none of T8's
asserted rows come from it.

The three quantities that leg produces (the deviation, the bitwise flag, the
count it used) are emitted with kind `record-only`: each describes a comparison
BETWEEN two thread settings, so no single thread pin describes it, and the
expected-table reader **refuses that kind outright**. Stamped with the asserted
leg's pin they would have read as ordinary pinned rows, and a derivation
following the copy-the-report-rows workflow would have committed a
run-to-run-nondeterministic number at a tight tolerance with the pin-refusal
unable to catch it. They are printed in their own clearly-labelled block of the
report, outside the paste-me section, and carry the smoke leg's own mechanism
and count so the artifact says what was actually measured.

### The report target

`hven_golden_rig_report` runs the same traces in report mode and dumps
observed-vs-expected. Its "observations" block emits each observation as a row
in the committed tables' own CSV format, provenance columns already filled from
the run, so deriving a table is a copy rather than a transcription:

```bash
HVEN_RIG_MACHINE="<a stable name for this machine>" \
HVEN_RIG_REPORT_OUT=rig-report.txt \
MKL_NUM_THREADS=1 ./build-3seam/tests/golden_rig/hven_golden_rig_report
```

Setting `HVEN_RIG_MACHINE` is optional (the run reads the host's own name
otherwise) but worth doing for a derivation run, since that string is what
every derived row's provenance carries.

### Expected tables

One committed CSV per trace, at `tests/golden_rig/expected/<trace>.csv`:
metadata comment lines, then a fixed header row, then one row per (arm,
quantity). The reader enforces the comparison policy rather than leaving each
trace to remember it:

- a row carrying an observed value must carry its full provenance **including
  the thread-pin mechanism and value** — a row without a thread pin is refused
  and the file fails to load;
- a bitwise / 0-ULP kind is **refused in a table**, because bitwise equality
  holds only between two observations of one pinned-thread process run; a trace
  needing that property asserts it against its own second observation instead;
- a float row must state a tolerance;
- the literal `UNOBSERVED` is a legal value meaning nobody has run this arm
  yet. It never compares equal to anything. Every slot for a backend arm this
  project has no hardware for ships as `UNOBSERVED` and is filled only from a
  hardware run;
- a table carrying a committed (non-`UNOBSERVED`) float row must declare the
  build configuration(s) that row is pinned to, in a `# build-config:` metadata
  line — a table with a committed float row and no such line is **refused at
  load**, the same way a row without a thread pin is.

**The derivation's fixed build environment** also includes three preprocessor
definitions that are not part of the `# build-config:` axis (they do not vary
between `Release` and `Debug`, or between any lane this project builds) because
as of the hven M2 interior-point engine migration they are unconditional,
repo-wide, for every configuration: `EIGEN_INITIALIZE_MATRICES_BY_ZERO`,
`EIGEN_DONT_PARALLELIZE`, and `FMT_USE_LOCALE=0` (root `CMakeLists.txt`). The
committed derived tables were revalidated under these definitions — the full
suite (native arms and the three-seam run) passed after the change, with no
row moving — so today's tables remain trustworthy as derived. Because these
three are unconditional rather than declared per-table, a future change to any
of them (removing one, or narrowing its scope to a subset of targets) is a
change to the fixed environment every committed float row assumes, and
requires the same two gates §"What a row has to survive before it is
committed" describes for a build-configuration change — run-to-run and
before/after reproduction, checked before the tables are trusted again — even
though no `# build-config:` line would show it.

**A float expectation is context-pinned three ways, and is asserted only when
all three match: machine, build configuration, and thread pin.** These are
exactly the row's own provenance columns (machine and thread pin, per row) plus
the table's `# build-config:` declaration (build configuration, per table,
since every row in one committed table comes from one derivation run under one
configuration). On a mismatch of any of the three, the row is **not asserted**:
it is reported as `CONTEXT-MISMATCH`, with both the pinned and the observed
context named, and counted in the report's summary — never silently dropped
and never treated as a pass. Counters, states, presence and bool rows carry
none of this risk (an integer count or a named state does not drift with the
machine, compiler, or thread count underneath it) and are asserted
unconditionally, on every machine, in every build configuration, exactly as
before. In practice this means: a CI run on a machine other than the one a
table was derived on — the common case for every lane except the one that did
the deriving — still asserts every counter, state, presence, and bool row
exactly as strictly as ever, and reports (without asserting) the float rows,
which is the correct outcome for a value this project has never claimed is
portable across microarchitectures in the first place.

**The build configuration includes the floating-point mode where the values
depend on it.** The rig's recipes are compiled with `HVEN_FP_MODE`, and on the
collocation chain fast-math rounds some entries of the matrix the other way.
The exact solution keeps its 16 digits, but the backend's rounding error comes
out differently: the computed entries differ by up to 4e-12 relative on one
Mac image and 2e-10 on the Linux box. The six tables on that fixture
(P1, T1, T3, T4, T4b, T8) say so in a `strict-default-rederivation` note. Their
MKL rows were read again when `STRICT` became the default, and the Accelerate
float rows were read again on 2026-12-25. An Accelerate row dated
before that is a fast-math reading, which a `STRICT` Mac build reports as
`CONTEXT-MISMATCH`; a row dated then or later is asserted. What those traces claim in every context is
asserted in every context: the counters, the bitwise clauses, and that the
solution answers its system.

### What a row has to survive before it is committed

Deriving a table is a copy, but not every emitted row is copyable. Two
gates, both learned from the first derivation (2026-08-09) rather than
assumed:

1. **Run to run.** Run the report twice and commit only what reproduced.
   This is the thread pin's proof of work: an unpinned float at nine
   digits is run-to-run nondeterministic, and if the pin is doing its job
   the two runs are identical. On the first derivation they were —
   byte-for-byte, all 1145 rows, including the cross-thread record-only
   block.
2. **Across build configurations.** Run the report from a Release build
   and a Debug build of the same source, at the same thread pin on the
   same machine, and record which rows move. **103 float rows do** — all
   of them solution components and residuals on the collocation-class
   fixtures. Every counter, state, boolean and presence reproduced
   exactly.
3. **Pinned to a context future runs will report.** A row's pin has to
   name the context the runs you want it to assert under will actually
   produce, or it asserts nowhere.

The second gate is the surprising one. Note that only 35 of those 103
actually exceeded their stated tolerance; the other 68 stayed inside it by
luck, which is exactly why the criterion is "did it move", not "did it
fail" — a tolerance-based rule would have committed the lucky ones as
though they were reproducible.

**How the 103 are handled: by narrowing the declared context, never by
widening a tolerance.** A table's `# build-config:` line is table-wide, so
a file containing any Release-only row declares `Release` alone, and the
reader refuses to assert ANY of its float rows under another configuration
— reported as `CONTEXT-MISMATCH`, never silently compared. Seven tables
(P1, T1, T2, T3, T4, T4b, T8) are in that position; the other nine declare
`Release, Debug` because they were shown under both, and narrowing them
too would discard real evidence for the sake of uniformity.

That trade is worth stating in numbers rather than leaving to be
discovered. Pinning those seven to Release alone costs a Debug run its
assertion of **114** float observations in those files (they are reported
instead), and buys **103** rows that previously asserted nowhere at all.
Release is where the derivation and CI both run; Debug still asserts every
counter, state, presence and bool, which is the half of each trace that
carries its structural claim.

**The third gate was learned the hard way, and it is the cheapest one to
get wrong.** The first derivation set `HVEN_RIG_MACHINE` to a hand-chosen
label. That pinned every float row to a string an ordinary `ctest` run
never produces, so the context gate refused all 198 of them on the very
machine they were derived on — the tables looked fully derived and asserted
nothing. Derive with `HVEN_RIG_MACHINE` **unset**, so the machine column
carries what the harness reports on its own. Set it to make a one-off
report easier to read; do not set it when deriving, unless the string you
choose is exactly what the runs you want to assert will report. The same
rule is what makes a CI-derived row work: pin it to the runner CLASS the
job will keep reporting, never to a hostname and never to a moving alias.

A row held back under any of these gates is listed by name in its table's
banner and left `UNOBSERVED`, so a run against it is reported as an
unfilled slot rather than passing silently. No row is held for
run-to-run or cross-run movement today.

**Five rows are held for a fourth reason, worth knowing before deriving on
a new backend: the build-configuration declaration is table-wide, so a
value can be blocked by an arm it has nothing to do with.** Every
Accelerate observation this project has comes from the macOS CI lane, and
there is no macOS Debug lane, so all of them are Release-only. In a table
pinned to Release that is fine. In a table declaring `Release, Debug` — a
claim earned by its MKL rows — an Accelerate float would inherit a Debug
reproduction nobody ran. Those five (`native@accelerate` floats in P6 and
T7) stay `UNOBSERVED`. Narrowing the two files to Release instead would
cost their MKL rows 24 Debug float assertions to gain 5, so the residue is
cheaper than the fix. What closes it properly is a per-arm build
configuration, or a Mac Debug observation — never inheriting the claim.

Trace matrices are **regenerated from recipes** (`tests/golden_rig/recipes.h`),
never copied from either sibling checkout and never read from a file. Each
recipe's provenance string says what it does and does not reproduce from the
fixture its authority names, and the report prints that string beside every
observation.

### The nine-trace reachability ratification

Every recipe was written before either engine was in this repository, against a
naming authority's *description* of a fixture the author could not read. Nine
recipes name a fixture in a sibling checkout that way; the tenth
(`perturbing_singular`) is hven's own and was never in question. Both engines
are now migrated, so on **2026-08-15** each of the nine was compared against the
fixture its authority names and the verdict written into the provenance string
the report prints. Four upgraded; five did not, and *why* they did not is the
more useful half of the result.

| Recipe (traces) | Named fixture, per the authority | Verdict |
|---|---|---|
| `collocation_chain` (T1, T3, T4, T4b, T8) | the F7 corpus cell at ~10⁵ primal variables, first major, empty path window | **STRUCTURE VERIFIED** — `tests/model/support/scale_problems.h`'s `F7CollocationChain` + `bench/corpus_cells.h`. Trapezoidal defect row, state/control coupling, initial-condition block and empty window all match; the 1e-8 regularization matches the engine's own defaults, which had never been checked. Scale still not reproduced: the cell's K has no standalone builder even now. |
| `barrier_chain` (P1, P4) | a brachistochrone KKT from the interior-point corpus at iterations {1, 2, k} | **NOT RATIFIABLE** — the fixture is not here and no migration brought it: its half stayed with the modelling library it needs, and the corpus is problem definitions with no KKT builder. The *mechanism* checks out against the migrated engine (σ = z/d condensed onto the primal diagonal, pattern fixed across rungs). |
| `hs76` (T2) | HS76 with a walk trace and a known admission sequence | **VERIFIED** — `tests/model/support/hs_problems.h`'s `Hs76Model`, entry for entry. The disclaimer was re-checked too: no pinned HS76 minor/factorization counters exist in the migrated tests, so nothing was left unclaimed that could have been claimed. |
| `saddle` (T5a) | the indefinite two-variable fixture from the solver fixture header | **VERIFIED** — `tests/qp/support/ssn_fixtures.h`'s `indefinite_qp()`. Hessian and linear term match; the empty working set is the fixture's own shape. Nuance recorded: the fixture's box makes its minimizer a bound solution, so the configuration factorized here is the interior one — which is the ambiguity the inertia gate exists for. |
| `semidefinite_boundary` (T5b) | "the semidefinite-boundary case from the review fixtures" | **NOT RATIFIABLE — the fixture never existed.** Confirmed on both sides; the phrase occurs only in the authority sentence. This is the T5(b) errata, now corrected at the source (below). |
| `pd_on_face` (T5c) | a clean PD-on-face EQP from the on-face refinement path's accepted case | **NOT RATIFIABLE — the authority named a path, not a matrix.** The path migrated and its accepted arm is under test, but that arm builds its face by hand on a small box QP; there is no committed matrix to have been transcribed. The property (inertia exactly (n_free, m_face, 0)) does check out. |
| `duplicated_equality` (T6, P2, P3) | the interior-point engine's singular-routing fixtures; and, for T6, a rank pre-screen fixture | **NOT RATIFIABLE, on both authorities.** The interior-point suite here reaches singular states by injection on a `diag(2, -3)` probe and has no duplicated-equality fixture; the migrated SQP pre-screen refuses an over-determined face *without factorizing*, so it never forms a KKT to compare against. |
| `active_bound_curvature` (P3 control) | the interior-point engine's active-bound-curvature pin | **NOT RATIFIABLE** — same modelling-library-dependent half; the only `sigma` in the migrated interior-point tests is the objective factor, a different quantity with the same letter. The mechanism checks out against the migrated engine. |
| `brutally_scaled` (T7, P6) | the brutally-scaled feasible fixture from the solver fixture header | **VERIFIED** — `tests/qp/support/ssn_fixtures.h`'s `brutally_scaled_feasible_qp()`, coefficient for coefficient. Its ±3 box is active at the documented solution, so taking both inequality rows into the working set is a stated configuration choice, not the walk's. |

**Tally: 4 verified (3 coefficient-level, 1 structural), 5 not ratifiable.**

**What the five have in common, and what to do about it.** None is a case of a
recipe getting a fixture wrong. Three name fixtures that depend on the modelling
library neither engine migration brought here, one names a code path rather than
a matrix, and one names a fixture that never existed. The recipes were right to
say so at the time and are not changed now; what changed is that the claim
"unverified" has become the sharper claim "unverifiable, for this stated
reason". The three modelling-library cases become checkable only if that layer
is ever migrated; if it is not, they are permanently structural reconstructions
and should be declared so rather than left looking like outstanding debt. The
other two are closed: a path has no matrix to check, and a nonexistent fixture
has been corrected at its source.

**Nothing was changed on either side to make a comparison come out even.** Where
a recipe and a fixture differ, the difference is recorded in the recipe's
provenance and above; no recipe was edited to match a fixture and no fixture was
edited to match a recipe.

#### T5(b) errata

T5's naming authority — the M0 trace-selection note in the archived engine
tree's `docs/notes/` — specifies case (b) as "the semidefinite-boundary case
from the Task-4 review fixtures". **No such fixture exists**, and the
ratification above confirmed it a second time: the phrase matches nothing in the
migrated SQP tree and nothing in the archived tree either. It occurs exactly
once anywhere, in the authority sentence itself.

Disposition: the authority's own T5 entry has been **amended in place** with a
dated erratum — it remains writable until M3 closes, and correcting the
authority is the only fix that survives the note being read again later. That
correction is reproduced here because hven's rig ships and runs without that
checkout, so a reader with this repository and not that one must still be able
to learn the fact from hven alone.

What the trace actually does, unchanged by the errata: `semidefinite_boundary_kkt`
implements the boundary the phrase *describes* — a positive-semidefinite Hessian
with one exactly-zero eigenvalue, assembled with no regularization, so whether
the factorization reports a zero class or perturbs past it is decided entirely
by what the backend does. T5 case (b) records that outcome and asserts nothing
about it, which is the correct treatment for a case whose authority could not be
satisfied as written.

### Traces that fail by design

Two traces assert the unified surface's honesty rules against seams that are
known to break them, so a FAILURE on an old-seam arm is the finding rather than
a defect: it is what a docket entry gets written from. The adapters carry each
seam's real behaviour verbatim precisely so that this can happen — an adapter
that answered the way the new surface would answer would make the failure
silently never occur, which is the one way this rig could look healthy while
proving nothing.

As things stand, `P5` fails on the SQP old seam (it answers a real-looking
zero-filled inertia triple before anything is factorized) and is expected to
fail on the interior-point old seam's Apple arm for the same reason. It passes
on the interior-point seam under MKL, honestly: the counts are genuinely
indeterminate there, so its adapter reports the absence of a defined state
rather than inventing one.

**A fail-by-design needs a control, and has one.** The arrangement has its own
quiet failure mode: if an adapter regresses to smoothing, the trace stops
failing, the suite goes green, and nothing says the finding was lost.
`fail_by_design_control.cpp` asserts the OPPOSITE of what those traces assert —
that the old seam really does produce the dishonest evidence, in the documented
shape — so a regression is loud in one direction or the other and cannot pass
silently. Mutation-checked: restoring the smoothing guard in the SQP adapter
turns `P5` fully green while the control goes red.

**A trace NOT meant to be fail-by-design almost became a third one, and the
near-miss is worth keeping visible.** `T7_BackendParameterSurfaceFloor`
(`traces_sqp.cpp`) is the backend-parameter GOVERNANCE floor, not a
fail-by-design trace — but for one CI review cycle its Apple branch asserted
`perturbed_pivots` absence with no arm gate at all, which would have failed
against the psiopt old seam's Apple arm too (that seam's `evidence()`
fabricates a present `perturbed_pivots` unconditionally, on every arm that
reads it, the exact same fact P5's control below already names). Fixed by
scoping the absence assertion to the `native` arm only
(`traces_sqp.cpp`'s `GetParam().seam == SeamId::kNative` guard): T7 keeps
recording every arm's actual value, but only asserts the contract-honesty
claim about the one arm it is actually a floor for. No new
`FailByDesignControl.*` test was added for this, because none was needed
this time — the fact T7's stray branch would have (re)detected is already
named and guarded by
`FailByDesignControl.PsioptSeamStillZeroFillsItsPreFactorizationInertiaOnApple`
below; a second control asserting the identical `ppivs()` fact through a
different call path would duplicate coverage rather than add any.

**A KNOWN, UNRESOLVED gap of the same shape: `P4_PerturbationEvidencePresenceIsBackendHonest`
(`traces_interior_point.cpp`).** Unlike T7, P4 was not touched by this fix, and it
carries the identical unscoped shape T7's stray branch had: an `#if
defined(__APPLE__)` `EXPECT_FALSE(perturbed_pivots.has_value())` with no arm
gate, `RIG_REQUIRE`d only on `reports_inertia` (which the psiopt old seam
declares `true`). A real Mac three-seam run should therefore be expected to
show P4 ALSO failing on `psiopt-old@accelerate`, for the same reason P5
does — this is inferred from reading the code (see below for what is and is
not actually observed), not yet confirmed against real hardware, and it is
called out here explicitly rather than silently left for whoever runs the
three-seam configuration on a Mac to discover unwarned. Closing it (arm
scope or a third named fail-by-design entry with its own control, matching
whichever shape a maintainer picks) is future work, not part of this fix.

**Derivation checklist — the three-seam run MUST NOT be all-green.** The
expected result is:

```
99% tests passed, 1 tests failed out of 155
    Arms/InteriorPointTrace.P5_InertiaBeforeFactorizationIsAnExplicitState/sqp-old@mkl
```

> **Dated note (2026-09-14, the M6 close gate).** The totals in this checklist
> — `155` here, and the `51 + 16 + 1 = 68` Mac arithmetic below — are STALE:
> the rig-scoped Linux count at the M6 close head (`15f97cae`) is **84**
> (five arms × 16 `Arms/*` cases, plus 3 `FailByDesignControl` and 1
> `GoldenRigAudit`; the no-seam tree's same scope is 50), moved by the M6
> restructure and later test additions since this was written. The SUBSTANCE
> reproduces exactly at that head: not all-green, exactly one failure, that
> entry (`P5`/`sqp-old@mkl`), all three Linux controls green
> (`docs/notes/data/2026-09-m6-close-gate/rig/`). The Mac arithmetic is
> UNOBSERVED and is re-derived on the same footing when an Apple arm exists —
> not re-stated here from inference.

One failure, that exact entry, with all three `FailByDesignControl.*` tests
green — ON LINUX. Independently re-verified against a real three-seam Linux
build while writing this correction
(`-DHVEN_RIG_PSIOPT_SEAM=<tycho> -DHVEN_RIG_SQP_SEAM=<tycho_sqp>`, tag
`phase-7-close`): exactly this one failure, 3 `FailByDesignControl.*` tests
green.

**The total moved from 153 to 155 with the session-identity and thread-scope
fixes**, and the two cases they added
(`SymmetricFactor.ReanalysisForksTheSessionAndTheSessionIdSeparatesTheBranches`,
`SymmetricFactor.APerInstanceThreadCountRestoresTheCallersOwnThreadLocalOverride`)
both live in `tests/linear/test_symmetric_factor.cpp`, which is MKL-only, so
the Mac projection below is unaffected — the same shape as the previous
amendment, and re-derived the same way: a real three-seam Linux run at the
fix commit shows 155 with the identical one failure and 3 green controls,
and the rig's own `Arms/*` count did not change.

**The total moved from 151 to 153 when the `kMinimumDegree` ordering
amendment landed**, and the two it added
(`SymmetricFactor.MinimumDegreeOrderingFactorizesAndSolvesCorrectly`,
`PardisoIparmObservation.MinimumDegreeOrderingWritesExactly0`) are both
MKL-only, so the Mac projection below is unaffected — confirmed against a
real macOS CI run at the same commit, which is still 51. Re-derived rather
than adjusted by arithmetic: the rig's own `Arms/*` count did not change,
which is why the failure and control expectations are untouched. A total
that drifts silently would make this checklist worse than useless, since
its whole job is to say when a run has one failure too many.

**The Mac shape was never actually derived — it was guessed, and the guess
was wrong on the total, not just the failure count.** The `152` figure
(`151` from Linux, `+1` for the extra failure) implicitly assumed the Mac
three-seam run has roughly the same shape as Linux's; it does not. Recomputed
here from two pieces of REAL evidence — the actual native-only
`macos-clang-release` CI green run (`docs/ci.md`, 51 tests: `Arms` 16,
non-`Arms` 35) plus the real three-seam Linux run above (which shows exactly
what an added old-seam arm contributes: 16 `Arms/*` cases per arm, whether or
not some of them skip on it) — not from a real Mac three-seam observation,
which still does not exist:

- The psiopt old seam is the ONLY old seam that can ever exist on Apple (the
  SQP old seam's adapter `#include`s `<mkl_service.h>` unconditionally and
  cannot compile there at all), and neither parity arm exists on Apple
  either (`seam_registry.cpp`'s `#if !defined(__APPLE__)` gate) — so a Mac
  three-seam run has exactly two arms, `native` and `psiopt-old`, not five.
- `psiopt-old` contributes 16 `Arms/*` cases (same per-arm count as every
  other arm), 3 of which skip on it regardless of platform
  (`T2b_PartialSolvePredicateUnderPerturbation`, `T4_HandleOutlivesItsEmitter`,
  `T4b_AdoptRefusesStaleNumerics` — `seam_psiopt.cpp`'s
  `partial_solve_predicate`/`share_handle`/`epoch`/`adopt` capabilities are
  all unconditionally `false`, not backend-split), still counted in the
  total.
- `FailByDesignControl.PsioptSeamStillZeroFillsItsPreFactorizationInertiaOnApple`
  (currently gated `#if defined(HVEN_RIG_HAVE_PSIOPT_SEAM) && defined(__APPLE__)`,
  so absent from every count observed so far) becomes real: `+1`.
- No other file gates a test on `HVEN_RIG_HAVE_PSIOPT_SEAM` (checked by
  grep, not assumed).

`51 + 16 + 1 = 68` — not `152`. The expected shape, corrected:

- Linux three-seam run: 155 tests, exactly 1 failure
  (`P5`/`sqp-old@mkl`), 3 controls green. Independently re-verified above.
- Mac three-seam run (when the psiopt adapter's Apple arm exists): **68**
  tests (not 152), exactly 1 expected failure — `P5` on the interior-point
  old seam's Apple arm, its defined zero-fill (T7 no longer contributes one,
  per the fix above) — 2 controls green
  (`ControlsArePresentForWhicheverOldSeamsThisBuildHas` and
  `PsioptSeamStillZeroFillsItsPreFactorizationInertiaOnApple`; there is no
  Mac equivalent of the SQP-seam controls, since that seam never exists
  there). **This count does not yet account for the P4 gap named above** —
  if a real run shows P4 also failing on `psiopt-old@accelerate` before that
  gap is closed, that is expected given the code as it stands today, not a
  new problem; the count to compare against at that point is 2 failures
  (`P4` + `P5`), 68 tests, same 2 controls.

This corrected Mac shape is itself still UNOBSERVED — inferred from a real
Linux three-seam run and a real Mac native-only CI run, not from an actual
Mac three-seam execution, which has never happened on this repository's
hardware. Confirm it against a real run before trusting it over further
inference.

On either platform: all-green means a fail-by-design stopped firing and
the run is not usable for derivation until that is explained; more
failures than the platform's expected count means something else broke
as well. Check the counts and the names, not just the colour.

### Capabilities, and why a trace skips

An old seam does not have everything the unified surface has — no phase-split
solve on one of them, no co-owning handle or epoch on either. Those gaps are
declared through `Capabilities`, and a trace needing a capability an arm lacks
**skips on that arm, naming what is missing**. Nothing is emulated: emulating a
missing operation would make the rig prove a property of the rig.

### The consumed-surface audit

Two halves, in `tests/golden_rig/audit/`:

- **Static.** `static_scan.sh <root> [...]` emits one CSV row per
  backend touchpoint (parameter reads and writes, phase-entry calls, Accelerate
  calls, dense LAPACK calls, thread-control calls) found in a source tree. Its
  self-test runs the scanner over a committed sample carrying one line of every
  touchpoint class plus two negative controls, so it checks the scanner on a
  machine with neither sibling checkout, and is registered with ctest.
- **Runtime.** `hven_golden_rig_audit` links a *link-level interposer* on the
  backend's phase entry point (via the linker's `--wrap`), so every call from
  hven's own session and from either old seam alike is recorded with the
  parameter array as it stood at that moment. It forwards to the real symbol
  unchanged; it only watches. **Linux-only** (`tests/golden_rig/CMakeLists.txt`:
  `if(UNIX AND NOT APPLE)`) — `--wrap` is an ELF/GNU-ld-and-lld feature with no
  COFF equivalent (confirmed on the `windows-clang-release` CI job: lld-link
  ignores `-Wl,--wrap=pardiso` outright and fails on the resulting undefined
  `__real_pardiso`) and no Mach-O one either (ld64 has never implemented
  `--wrap`; Mach-O's nearest analogue, dyld's `__DATA,__interpose` runtime
  interposition, is not a linker-flag swap). Independent of the toolchain
  question, the target has no mission on either platform anyway: both old
  seams it watches only ever build against sibling Linux/MKL checkouts, so
  there is no derivation run for it to observe there. The static half above
  has neither limitation and runs everywhere, including macOS and Windows CI.

The runtime half exists because a static pass reports what the source
*mentions*, not what a run *executes*. Its **pre-registered coverage test** is
the guard on the audit's method: the instrument must find, *without being told
which entry to watch*, the correctness rule that forces the
iterative-refinement cap to zero around a phase-split solve and restores it
afterwards. That rule is not an option and no scan of an option surface would
produce it. The detector reports which parameter indices changed value between
calls, and the test asserts the refinement cap is among them — once against
this library's own seam (so it runs in ordinary CI) and once against the old
seam the rule was originally read out of (when that checkout is configured in).
If the instrument ever stops finding it, the audit has a demonstrated coverage
gap and its method is fixed before its output is trusted.

### Retired by construction

`seam_psiopt.cpp` and `seam_sqp.cpp` were test-only and have been **deleted**
(the engine migrations closed), along with `fail_by_design_control.cpp`, which
guarded only the old-seam arms. The traces stay, as permanent regression tests
against the native arms.

## Tight absolute-tolerance sites: the M2.5 watch-list disposition

During the M2 engine migration, one test tolerance
(`test_l1_restoration.cpp`'s `TrialResidualShiftIsAlphaBlendedSlackDifference`)
was widened from `1e-14` to `1e-12` after a GitHub Actions Linux runner
measured `2.8421709430404007e-14` against the original `1e-14` bound — a
different FMA-contraction decision for the same source expression than the
machine the migration ran on, not a correctness regression. The same task
swept `tests/ipm/*.cpp` for sibling absolute comparisons at `1e-14` or
tighter, found 30, and parked all 30 untouched as a watch item (M2).

hven M2.5 Task 3 dispositioned that watch list. Route: recovered the
inventory from the M2 report (it lists the 30 sites by file:line) rather than
re-deriving it from scratch, then re-ran the same sweep
(`grep -rnE "1e-1[4-9]|1e-2[0-9]" tests/ipm/*.cpp`) against the current
tree to confirm the same 30 logical sites still exist (line numbers had
shifted by intervening commits; the file/count distribution — 27 in
`test_nlp_adapter.cpp`, 2 in `test_l1_restoration.cpp`, 1 in
`test_nlp_solver.cpp` — matched exactly), plus a broader sweep of `tests/`
for any `EXPECT_NEAR`/`ASSERT_NEAR` literal `<= 1e-13` outside those three
files (none found) and any custom tight-tolerance constant (found two,
`kTightRelTol = 1e-14` in `tests/linear/test_dense_symmetric_factor.cpp` and
`test_symmetric_factor.cpp` — out of scope: these are *relative*-tolerance
constants in an unrelated, pre-existing (non-migrated) test corpus, already
carrying their own documented exactness rationale, and not part of the M2
inventory).

Classification standard applied per site: **(a) bit-identity pin** — asserts
exact reproduction of a pinned/golden value; stays untouched, unconditionally
(none of the 30 are this class — the golden-rig's pinned rows are a separate
corpus). **(b) arithmetic-path assertion** — the reference-side expression
combines two or more independently-rounded terms (a sum/difference where at
least one term is a product, or a value delivered through the engine's
duplicate-slot Hessian accumulation) — widened to `1e-12`, this file's
existing precedent, because `HVEN_FP_MODE=SAFER_FAST`, the default build when
this was written, compiles with `-ffast-math`, which permits
per-translation-unit reassociation (and `STRICT`, the default since 0.2.3, still
permits contraction) even when the test and the production code write the nominally same formula.
**(c) exact-by-construction** — a bare literal, a direct copy, a single
negation, or a single multiplication/division with no summed terms: fast-math
reassociation has nothing to act on when there is only one operation, so
there is no plausible hazard to future-proof against; stays at its current
tolerance.

Line numbers below are as of the disposition commit and drift as comments
are added; locate a site by its quoted expression when they disagree.

| Site | Current tol | Class | Disposition | Reason |
| --- | --- | --- | --- | --- |
| `test_nlp_adapter.cpp:239` (`val`) | 1e-14 | (b) | **widened to 1e-12** | `sigma * (x0*x0 + x1*x1)`: sum of two products, reassociation-plausible under `-ffast-math`. |
| `test_nlp_adapter.cpp:240` (`FXE[0]`) | 1e-14 | (b) | **widened to 1e-12** | `x0 + 2*x1 - 4.0`: sum/difference with a product term. |
| `test_nlp_adapter.cpp:241` (`FXI[0]`) | 1e-14 | (b) | **widened to 1e-12** | `x0*x0 + x1 - 9.0`: sum/difference with a product term. |
| `test_nlp_adapter.cpp:242` (`FXI[1]`) | 1e-14 | (b) | **widened to 1e-12** | `1.0 - x0*x1`: subtraction of a product (FMA-contractible `fnma` shape). |
| `test_nlp_adapter.cpp:243` (`PGX[0]`) | 1e-14 | (c) | kept exact | `sigma * 2 * x0`: single product chain, no summed terms. |
| `test_nlp_adapter.cpp:244` (`PGX[1]`) | 1e-14 | (c) | kept exact | Same shape as 243. |
| `test_nlp_adapter.cpp:246` (`AGX[0]`) | 1e-14 | (b) | **widened to 1e-12** | Three-term product sum (adjoint gradient contraction). |
| `test_nlp_adapter.cpp:247` (`AGX[1]`) | 1e-14 | (b) | **widened to 1e-12** | Same shape as 246. |
| `test_nlp_adapter.cpp:257` (`kkt.coeff(0,0)`) | 1e-14 | (b) | **widened to 1e-12** | Physically a duplicate-slot accumulation of two separately-rounded `eval_hess` contributions (the struct's own comment: "duplicate slot to prove duplicate slots are summed"), compared against a clean two-term reference sum. |
| `test_nlp_adapter.cpp:258` (`kkt.coeff(1,1)`) | 1e-14 | (c) | kept exact | Single physical slot, single product (`2.0*obj_factor`). |
| `test_nlp_adapter.cpp:259` (`kkt.coeff(0,1)`) | 1e-14 | (c) | kept exact | Single negation (`-LI[1]`), no summed terms. |
| `test_nlp_adapter.cpp:262,263,266` (`kkt.coeff(...)` vs `1.0`/`2.0`) | 1e-14 | (c) | kept exact | Bare-literal Jacobian scatter (single claim onto a zeroed slot). |
| `test_nlp_adapter.cpp:265` (`kkt.coeff(0,iq0+0)`) | 1e-14 | (c) | kept exact | Single product (`2*x0`), duplicated verbatim from the fixture's own `eval_jac`. |
| `test_nlp_adapter.cpp:267,268` (`kkt.coeff(...)` vs `-x1`/`-x0`) | 1e-14 | (c) | kept exact | Single negation of a raw variable. |
| `test_nlp_adapter.cpp:299` (`kkt.coeff(1,1)` vs `0.0`) | 1e-14 | (c) | kept exact | No-objective assembly: single slot, `2.0*0.0`, zero-check. |
| `test_nlp_adapter.cpp:300` (`kkt.coeff(0,0)` vs `2*LI[0]`) | 1e-14 | (b) | **widened to 1e-12** | Same duplicate-slot accumulation site as line 257, treated consistently regardless of this call's particular (zero) objective factor. |
| `test_nlp_adapter.cpp:302` (`kkt.coeff(0,1)` vs `-LI[1]`) | 1e-14 | (c) | kept exact | Single negation via `compose_user_lambda`'s `LowerBounded` case. |
| `test_nlp_adapter.cpp:306` (`kkt.coeff(1,1)` vs `2.0*2.0`) | 1e-14 | (c) | kept exact | Single physical slot, single product. |
| `test_nlp_adapter.cpp:362` (`kkt.coeff(1,1)` vs `0.0`) | 1e-14 | (c) | kept exact | Same shape as 299 (no-objective aborted-assembly recovery test). |
| `test_nlp_adapter.cpp:436,437` (`FXI[0]`,`FXI[1]`) | 1e-14 | (c) | kept exact | Single subtraction, duplicated verbatim from the fixture's own `eval_g`. |
| `test_nlp_adapter.cpp:443,444` (`kkt.coeff(...)` vs `1.0`/`-1.0`) | 1e-14 | (c) | kept exact | Bare-literal Range-row Jacobian scatter (single claim, single negation). |
| `test_nlp_adapter.cpp:447` (`kkt.coeff(0,0)` vs `LI[0]-LI[1]`) | 1e-14 | (c) | kept exact | Single subtraction via `compose_user_lambda`'s `Range` case. |
| `test_l1_restoration.cpp` (`primal_boundary_alpha`) | 1e-14 | (c) | kept exact | Re-adjudicated at the milestone's final review: the tau-cap formula (`min(alpha, -tau*v/dv)`) is a single multiply/divide chain with NO summed terms — reassociation has nothing to act on, so it is class (c) by this standard's own definition. The TU-duplication argument applies only where a sum/FMA shape exists (the alpha-blend sibling has one; this does not). Initially widened, reverted for consistency with the rule the other 20 kept sites were held to. |
| `test_l1_restoration.cpp` (`dual_boundary_alpha`) | 1e-14 | (c) | kept exact | Same re-adjudication as `primal_boundary_alpha`. |
| `test_nlp_solver.cpp:371` (`return_multipliers()[0]` vs `0.0`) | 1e-14 | (c) | kept exact | A dropped (`Free`-kind) row's multiplier is hardcoded to the literal `0.0` in `compose_user_lambda` (`src/model/nlp_adapter.cpp`) — never touched by any solve arithmetic. |

**Totals: 30 sites audited, 8 widened to `1e-12`, 22 kept at their current
tolerance (0 bit-identity pins in this inventory; all 22 kept sites are class
(c) exact-by-construction).** Every widening is test-only — no engine source
changed. Applied in one commit; see that commit's message for the exact
diff. If a future CI run flags one of the 20 kept sites, the same
machine-observed-value / structural-classification treatment in this section
applies: re-derive the class from the failing expression's shape (sum of
independently-rounded terms vs. single operation), not a reflexive widening.


## History: the RS-6a executables table

Moved verbatim from the section that stood above "One target, two, or three"; the current table is
"Run, add, find". Seam sources moved into `tests/<dir>/seam/` at RS-R1.

**The test executables since RS-6a**

RS-6a (the code-organisation restructure) put **one ordinary executable in each `tests/` directory**:
`hven_core_tests`, `hven_linear_tests`, `hven_model_tests`, `hven_kkt_tests`, `hven_qp_tests`,
`hven_warmstart_tests`, `hven_solver_tests`, `hven_trace_tests`, `hven_ipm_tests`, `hven_sqp_tests` and
`hven_bench_tests`, each defined in its own `tests/<dir>/CMakeLists.txt` through `hven_add_test_executable`
(`tests/CMakeLists.txt`), which also keeps the membership registry: a `tests/<dir>/*.cpp` that is in no
executable, or in two, fails the configure (`hven_check_test_source_membership`; the table is written to
`<build>/hven_test_membership.txt`). The old names map as follows: `hven_tests` is split into core, linear and
warmstart (and `qp` for nothing: its sources were the SQP suite's); `hven_interior_tests` into ipm, model, kkt and core;
`hven_drivers_tests` into solver, trace, ipm, model and warmstart; `hven_sqp_tests` into qp, kkt, model, warmstart,
trace, core, linear, bench and what stays in sqp.

Two kinds of process stay separate, as they must:

| executable | what | sources |
|---|---|---|
| `hven_linear_seam_tests` | the backend fault seam (formerly `hven_fault_injection_tests`) | `linear/seam/test_fault_injection.cpp` |
| `hven_kkt_seam_tests` | the KKT factorization's failed-factorization and failed-analysis paths (same convention, formerly the second source of `hven_fault_injection_tests`) | `kkt/seam/test_kkt_factorization_faults.cpp` |
| `hven_qp_seam_tests` | the IPQP tier seam, the walk seam and the SSN dense-solve wound seam, one executable (formerly `hven_ipqp_seam_tests`, `hven_qp_walk_seam_tests` and one source of `hven_sqp_seam_tests`) | `qp/seam/test_ipqp_seams.cpp`, the walk-seam sources, `qp/seam/test_dense_solve_wound_seams.cpp` |
| `hven_solver_seam_tests` | the shared-engine seams (backend errors, intra-iteration stop polls); whole library from `hven_testing_library` | `solver/seam/test_backend_error_seams.cpp`, `solver/seam/test_stop_poll_seams.cpp` |
| `hven_ipm_seam_tests` | the IPM dense guard seam; whole library from `hven_testing_library` | `ipm/seam/test_ipm_dense_guard_seams.cpp` |
| `hven_sqp_seam_tests` | the equality-basis and ladder seams; whole library from `hven_testing_library` | `sqp/seam/test_sqp_equality_basis_seams.cpp`, `sqp/seam/test_sqp_ladder_seams.cpp` |
| `hven_linear_alloc_tests` | the dense arm's allocation-free hot path; replaces the global `operator new` and wraps malloc at link time (formerly `hven_dense_alloc_tests`) | `linear/test_dense_arm_allocation.cpp` |
| `hven_qp_alloc_tests` | the QP kernel's strict functions obtain and release no memory while their floating-point guard stands; replaces the global `operator new` | `qp/test_strict_fp_allocation.cpp` |

At most one seam executable per directory; each is defined by `hven_add_seam_executable`, which defines `HVEN_TESTING`
target-wide, never links `hven::hven`, and registers itself so that `hven_check_seam_targets()` fails the configure if
one ever does (or if an ordinary executable defines `HVEN_TESTING`). Everything the sections below say about
`hven_fault_injection_tests`, `hven_ipqp_seam_tests`, `hven_qp_walk_seam_tests` and the old `hven_sqp_seam_tests` holds of the
executable that replaced it. The four whole-library seam executables (qp, solver, ipm, sqp) do not each recompile the
library: the `HVEN_TESTING` build of every source of the `hven` target is compiled ONCE, as the OBJECT library
`hven_testing_library` (defined on first use in `tests/CMakeLists.txt`), and each executable links those objects beside its
own test sources (by design). `hven_check_seam_targets()` fails the configure if a whole-library seam compiles a
library TU of its own or lacks the shared objects, or if a narrow seam (`LIBRARY_SOURCES`, linear and kkt) recompiles more than half
the library. The cost is measured in `docs/notes/data/2026-11-m8-rs/gates/RS-6a/` (the re-measure of the sixth declaration).


## History: per-directory CMakeLists banners as of RS-6a

The comment text of `tests/<dir>/CMakeLists.txt` before RS-R1 (dated narration of the retired
targets, the per-file `-O1`/unity lists and the UNIX-only gate), moved here verbatim when the lists
became one rule per directory.

#### tests/core/CMakeLists.txt (RS-6a)

```
# core/ tests: the executable hven_core_tests (RS-6a), the sources of this directory.
# It links hven::hven and nothing engine-specific. core/test_layering.cpp reads source text rather than linking anything, so it belongs to no backend and is not platform-gated;
# it is given the two trees it scans. Rooted at the repository, not at CMAKE_SOURCE_DIR (under add_subdirectory(hven) from a parent project that is the PARENT's root).
# Passed as absolute paths so the test is independent of the working directory ctest launches it from; the test asserts the directories exist and contain the files it expects,
# so a wrong path fails loudly instead of scanning nothing and passing.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# Compiled at -O1 in Release, as the retired interior/drivers/model targets compiled them
# (compile time; the sources of the former hven_tests and hven_sqp_tests were not).
# test_type_storage was unity-batched in the retired interior target; alone in this executable it is the
# plain translation unit (a unity batch of one), so the executable is built non-unity.
# HVEN_VERSION_STRING is the same single source of truth as the hven target itself (root
# CMakeLists.txt) -- see src/core/version.cpp and core/test_version.cpp.
```

#### tests/linear/CMakeLists.txt (RS-6a)

```
# linear/ tests: hven_linear_tests (RS-6a), plus the directory's seam executable and its allocation executable.
# linear/test_symmetric_factor.cpp follows the platform split of its implementation (src/CMakeLists.txt): it exercises MKL Pardiso semantics -- perturbed-pivot evidence, phase-split partial solves --
# that the Accelerate backend answers differently, so it is compiled where that backend is. The DN-0 KKT dumps the dense-arm suite reads (linear/fixtures/dn1/) are named by an absolute path so ctest's working directory is irrelevant.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# The dense arm's allocation-free hot path (M8, T9): its own executable, because the test replaces the global operator new for the binary it links into.
# On Linux it also wraps the C allocator at link time (--wrap: every object in this static link, hven and MKL included), counting in the test's wrappers; see the test's header for what that does not reach.
# Fault-injection tests (docs/testing.md: the test-seam convention this repository uses for backend fault paths no real fixture can provoke, and for internal state no boundary observation can reach).
# A SEPARATE, standalone executable that recompiles the platform's own backend session TU (pardiso_session.cpp / accelerate_session.cpp) plus the platform's own adapter TU
# (symmetric_factor_mkl.cpp / symmetric_factor_accelerate.cpp) a SECOND time, with HVEN_TESTING defined ONLY on that second copy's compile.
# The MKL session TU carries TWO HVEN_TESTING-gated records -- the guarded parameter-array writes in analyze() (recording whether each write executed, which nothing outside that function can observe),
# and a separate post-pardisoinit snapshot of iparm[10]/iparm[33]/iparm[18] taken before those same entries can be touched by that function's own phase-11 call. Both are sanctioned deviations from this repo's
# boundary-first instrumentation preference and are argued in docs/testing.md; they compile to nothing in a build without HVEN_TESTING, which the not-linking-hven::hven arrangement makes checkable.
# This target does NOT link hven::hven (hven_add_seam_executable): it keeps the production library's compiled adapter object (and every ordinary executable) untouched by HVEN_TESTING, and the link would
# fail anyway (libhven.a and this target's freshly-compiled adapter both define SymmetricFactor's and Factorization's methods).
```

#### tests/model/CMakeLists.txt (RS-6a)

```
# The model contract surface's test suite, hven_model_tests: the provider-side contract types in include/hven/model/ that a consumer meets before any engine is in the picture -- the claim arenas
# and their published tables, the declaration and its boundary validation, the structural key, the structure epoch's ordering and failure-restore rules, the identity probe, and the request flags that
# select what one evaluation call produces. It also carries the NlpModel bridge, the contract's second provider, which is engine-free in the same sense, and the function-entry seam's adapters.
# The bridge's equivalence pins consume the HS transcriptions in model/support/ (header-only test support), named rooted from the tests root.
# UNITY only for the six sources the retired interior target batched (test_assembly_allocation, test_nlp_adapter, test_nlp_assembly_contract, test_nlp_problem_model, test_solver_interface_adapter,
# test_string_piece): the model suite's own files each carry fixtures with deliberately parallel roles, and merging them would couple files meant to be readable one at a time.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# Compiled at -O1 in Release, as the retired interior/drivers/model targets compiled them
# (compile time; the sources of the former hven_tests and hven_sqp_tests were not).
# Unity batches, the retired hven_interior_tests pattern (batch size 8): the six former-interior sources only; see the block comment above and tests/ipm/CMakeLists.txt.
# Compile-fail probes for the function-entry seam
# (include/hven/model/solver_interface_adapter.h).
#
# The seam's whole point is that the wrong type entering an interface is a
# LOUD compile error rather than a silent second virtual dispatch, so the
# refusals are only actually tested by trying to compile them. Each probe is
# a TU that MUST FAIL; ctest passes iff `cmake --build` returns non-zero AND
# the build log carries that probe's expected diagnostic.
#
# The regexes are the authored static_assert message prefixes, which is why
# those prefixes are distinct per route ("hven constraint adapter:" vs "hven
# objective adapter:"): an unrelated build break, or the RIGHT probe failing
# for the WRONG reason, then does not pass as a fake success.
#
# Every probe ALSO forbids the raw member-lookup diagnostic. Presence-only
# checking cannot tell "the seam refused this cleanly" from "the seam refused
# this AND then instantiated the machinery anyway, so the compiler piled raw
# errors on top" -- and the second is what the seam's authored-diagnostics
# promise actually rules out. The forbidden pattern is what makes each probe
# test the promise rather than a substring of it.
#
# Built on every platform: these targets compile hven's headers only, and
# what they prove -- including that a constrained partial specialization of
# the adapter is accepted, which the positive test above covers -- has to
# hold on all three CI frontends, not just the one that happens to be
# convenient.
# The raw diagnostic every probe must NOT produce: an ERROR-severity member
# lookup failure. That is what instantiating a Model (or an adapter member)
# behind a failed check produces -- before the install bodies guarded their
# emplacements, the constraint-only probe emitted three of these, one per
# objective member the type was missing, right beside the authored message,
# and a presence-only check passed anyway.
#
# The severity anchor is load-bearing, not decoration. Clang also prints
# "no member named" inside NOTES when it explains which requirement of a
# concept was not satisfied ("because 'f.objective_gradient(...)' would be
# invalid: no member named ..."). Those notes are attached to the authored
# assert and explain it; they are the diagnostic working, not leaking. Only
# an `error:` carrying the phrase means something got instantiated that
# should not have.
#
# All three CI frontends are clang-family, so the phrasing holds across them.
# A frontend that worded it differently would make this check a no-op on that
# lane rather than a false failure.
# probe name -> which authored prefix pins it
# DEPRECATION PROBES (M6).
#
# The six by-value NlpModel evaluations carry [[deprecated]]. That attribute is
# the whole migration notice, and a warning nobody looks at is not a pin -- so
# each one gets a probe TU that calls it under -Werror=deprecated-declarations
# and must fail to build. The flag is per-target: the shared COMPILE_FLAGS must
# not carry it, because the tree still calls the by-value forms on purpose in
# nlp_model.h's own defaults and in every test that keeps a by-value oracle.
#
# Each probe TU also calls the IN-PLACE replacement, so the forbidden pattern
# below ("<name>_in_place' is deprecated") makes "the replacement is not itself
# deprecated" a tested claim rather than an assumption, and EXPECT_SINGLE_ERROR
# makes "the by-value call is the ONLY error" one too -- which is also how the
# scoped suppression inside nlp_model.h's defaults is proven to work: those
# bodies call the deprecated forms in the same TU and must stay silent.
```

#### tests/kkt/CMakeLists.txt (RS-6a)

```
# kkt/ tests: hven_kkt_tests (RS-6a), plus the directory's seam executable.
# test_kkt_factorization was unity-batched in the retired interior target; alone in this executable it is the plain translation unit (a unity batch of one), so the executable is built non-unity.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# Compiled at -O1 in Release, as the retired interior/drivers/model targets compiled them
# (compile time; the sources of the former hven_tests and hven_sqp_tests were not).
# The interior-point engine's KKT factorization rides the backend fault seam (linear/): its evidence projection on a failed factorization, and its record-the-status-and-continue behavior on a failed
# symbolic analysis, are both backend-specific and both unreachable from any fixture. The TU depends on nothing but the linear surface's public header, so it compiles here as cheaply as it does into the library.
# A standalone HVEN_TESTING executable on the same terms as hven_linear_seam_tests; it does not link hven::hven.
```

#### tests/qp/CMakeLists.txt (RS-6a)

```
# qp/ tests: hven_qp_tests (RS-6a) -- the QP tiers' ordinary suites (walk, SSN, IPQP, the dense oracle, the EQP solve) -- plus the directory's seam executable.
# test_ipqp_acceptance pins the A4 gate artifacts: the committed gate CSVs are named by absolute path (the artifact and the evaluator hold each other in place); the SHIPPED-defaults CSV is the
# placeholder's record and is never regenerated (CLAUDE.md section 7), the second is the same 29 cells at the measured ipqp_init_mu.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# QP-tier seam tests (docs/testing.md: the HVEN_TESTING convention, applied to the QP tiers). ONE standalone executable (RS-6a merged the former hven_ipqp_seam_tests and hven_qp_walk_seam_tests and one
# source of the whole-library hven_sqp_seam_tests) that takes the library from hven_testing_library, the HVEN_TESTING build of the whole library compiled once and shared with the solver, ipm and sqp seam executables (RS-6a, Q9: the former narrow closure of fourteen TUs is cheaper as a link against objects that exist anyway, and it retires the narrow-seam flag class); it does not link hven::hven.
# WHAT IT COVERS AND WHY NOTHING ELSE CAN. IPQP: the specification's evidence-failure policy (an InertiaEvidence state other than kObserved permits a step only at a conservative rho floor and downgrades the
# certificate for the whole solve) and the two terminal inertia states the certification read can report (PERTURBED, UNREADABLE) are unreachable from any legal subproblem on this backend; the kUnavailable case is an
# Accelerate path, which under CLAUDE.md section 6's never-fabricate rule stays UNOBSERVED until real Mac hardware runs it. The hook is one function in src/qp/ipqp/ipqp_engine.cpp, at the single line where the tier
# reads KktFactorization::inertia_evidence(): section 6's boundary preference is satisfied with NO deviation (no session file is touched, nothing MPL-derived, the production object is byte-identical with the seam removed).
# WALK: QpEngine has no trace sink; its finest public instrument is one QpCounters per SOLVE. Which BRANCH of the walk a minor took, which constraint and which SIDE, by which drop ROUTE, and what the working SET was
# live inside one iteration of one loop and leave no trace outside it. The hooks are in src/qp/walk/walk_engine.cpp (Apache-2.0, this repository's; no deviation, no notices/ entry).
# SSN: test_dense_solve_wound_seams drives the SSN tier's dense solve gates under a wounded factor (DenseSolveFaultInjector).
# The E2-D4 dump fixtures (qp/support/qp_dump.h loads them) are read in place, absolute so ctest's working directory is irrelevant.
```

#### tests/warmstart/CMakeLists.txt (RS-6a)

```
# warmstart/ tests: hven_warmstart_tests (RS-6a): the warm-start currency (value types, byte form, round trip and refusals), the IPM polish extension, the mesh transfer, the crossover
# protocol and the SQP warm currency. ScaleF7Slow suites are excluded from ctest REGISTRATION (test_warm_start_battery.cpp carries one); they are ordinary gtests, run directly with
# ./tests/warmstart/hven_warmstart_tests --gtest_filter='ScaleF7Slow.*' in the phase-gate Debug sweep and in Release CI runs of the M3 gate -- see the banner in test_warm_start_battery.cpp.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# Compiled at -O1 in Release, as the retired interior/drivers/model targets compiled them
# (compile time; the sources of the former hven_tests and hven_sqp_tests were not).
```

#### tests/solver/CMakeLists.txt (RS-6a)

```
# The shared solver surface's test suite, hven_solver_tests (RS-6a): the types in include/hven/solver/ that belong to neither engine -- the status vocabulary, the result core, the shared
# diagnostics -- and the behaviours both engines share (stop token, limits, evaluation failure, threads, dense policy). It links hven::hven and nothing engine-specific.
# NO unity build: anonymous namespaces do not isolate across unity-merged translation units, and this suite's files each carry their own fixtures. The suite is small and its TUs are cheap.
# HVEN_SRC_ROOT is absolute (not CMAKE_SOURCE_DIR: see tests/CMakeLists.txt's HVEN_SRC_DIR note); test_message_sites scans ipm_solver.cpp and sqp_solver.cpp under it.
# Compiled at -O1 in Release, as the retired interior/drivers/model targets compiled them
# (compile time; the sources of the former hven_tests and hven_sqp_tests were not).
# Shared-engine seam tests (docs/testing.md; HVEN_TESTING). Both sources drive BOTH engines through the public handles, so this executable takes every source of the hven target from hven_testing_library (compiled once with HVEN_TESTING, shared by all whole-library seam executables)
# with HVEN_TESTING defined (taken from the target itself) and does not link hven::hven. test_backend_error_seams: the backend-failure half of the exception contract (M8), on the linear
# layer's analyze/factorize injectors. test_stop_poll_seams: the intra-iteration stop polls (M8; StopPollSeam, detail/core/stop_poll.h).
```

#### tests/trace/CMakeLists.txt (RS-6a)

```
# trace/ tests: hven_trace_tests (RS-6a): the trace schema, the sinks and the serializer; the human trace rendered from real solves (golden/human_trace/), the v1 reader fixtures
# (golden/trace_v1/, held byte-exact for outside readers), the cost contract's structural proof. The golden directories and the source root are absolute, so ctest's working directory is irrelevant.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# Compiled at -O1 in Release, as the retired interior/drivers/model targets compiled them
# (compile time; the sources of the former hven_tests and hven_sqp_tests were not).
```

#### tests/ipm/CMakeLists.txt (RS-6a)

```
# The interior-point engine test suite, hven_ipm_tests (RS-6a): the engine's own contract (acceptance, restoration, SOC, watchdog, the entry points, the trace, the warm start, the counters
# and the stop paths). Same test names, same GoogleTest fixtures. A target of its own, separately buildable; googletest is already fetched by the parent tests/CMakeLists.txt.
# Compiled at -O1 in Release, as the retired interior/drivers/model targets compiled them
# (compile time; the sources of the former hven_tests and hven_sqp_tests were not).
# Unity build -- merge test TUs in batches of 8, the retired hven_interior_tests' pattern. This is load-bearing, not just a compile-time optimization: test_nlp_adapter.cpp (and others) only
# #include nlp_adapter.h, which forward-declares NonLinearProgram, and rely on another test TU in the same unity batch to have already pulled in the complete definition (non_linear_program.h) --
# exactly as they did before the migration. Splitting this into separate TUs is a source-level fix (adding the missing include) that AS-IS migration does not make. Only the sources the retired
# interior target unity-batched are batched; every other source of the executable is compiled alone.
# The IPM dense guard's failed re-run (DN-1b review F8), on the dense-attempt and platform-factorize injectors (docs/testing.md; HVEN_TESTING). The seam is in the IPM solver TU, whose transitive
# closure is the whole library, so this executable takes the library from hven_testing_library (every source of the hven target compiled once with HVEN_TESTING, shared by the qp, solver, ipm and sqp seam executables) and does not link hven::hven.
```

#### tests/sqp/CMakeLists.txt (RS-6a)

```
# The SQP engine's own test suite, hven_sqp_tests -- migrated whole at M3 (phase A), laid out by component at RS-2 and reduced at RS-6a to the sources of this directory: the SQP engine's own contract
# (the QP dispatch, the lift oracle, the continuation, the predictor, the quasi-Newton models, the hs battery). Same test names, same GoogleTest fixtures. UNIX-only (see the gate below).
# COMPILE FLAGS: ${COMPILE_FLAGS}, like every other target in this repository (the uniform-flags policy, CLAUDE.md section 7).
# Sorted, like every other source list in this tree.
# The former hven_sqp_tests sources: UNIX-only (its subprocess wall-deadline tests drive the
# corpus runner, whose deadline enforcement is fork/exec orchestration, and the suite has never
# been built or derived on Windows; RS-6b is the stage that lifts the gate).
# The driver TU test_qp_mode_sites.cpp SCANS (M6). It reads the source text -- it does not parse C++ -- and requires every kernel invocation in it to be covered by a nearby `qp.mode` emit or to
# carry an explicit `// trace:` marker, so the schema's per-site list cannot go stale as the driver grows call sites. Absolute, so the test does not depend on ctest's working directory; the test asserts the
# file exists and contains the invocations it expects, so a wrong path fails loudly rather than scanning nothing.
# test_elastic_witness_start.cpp reads the E2-D4 dump fixtures (qp/support/qp_dump.h loads them) in place, absolute as for the QP seam executable.
# TEST_FILTER excludes the ScaleF7Slow suite from CTest REGISTRATION, so the per-commit `ctest` run never executes it. The tests themselves are built and are ordinary gtests; run them directly with
#     ./tests/sqp/hven_sqp_tests --gtest_filter='ScaleF7Slow.*'
# WHEN THEY MUST RUN: in the phase-gate Debug sweep and in Release CI runs of the M3 gate -- the exclusion is from the per-commit cadence, not from the phase gate. See the banners in
# test_scale_smoke.cpp and test_hs_sweeps.cpp for each member's measured cost.
# Continuation.ProbeBudgetBoundsAFailingProposal drives F7CollocationChain(100, ...) through four arms with a cap-pinned QP (1002 minors on the failing proposal) and takes ~780 s in Debug (in the review of the M3 gate). The default ctest timeout (600 s, the CI Release lane's value) is too small for this one Debug test and produces a spurious Timeout. gtest_discover_tests() tests do not
# exist at CMake-configure time (they are added by a generated script included via the directory's TEST_INCLUDE_FILES property at ctest time), so a plain set_tests_properties() call here would fail to find
# the test. Append a second include file, appended after gtest_discover_tests()'s own, that raises just this one test's TIMEOUT once it has been defined.
# Not under Windows: hven_sqp_tests does not exist there, and the file names a test that would be absent.
# SQP seam tests (docs/testing.md: the HVEN_TESTING convention; M7), and since the M7 ladder round the SQP ladder seam's (hven/detail/sqp/ladder_testing.h, the sixth seam). Both seams
# (the first is hven/detail/sqp/equality_basis_testing.h) sit in sqp_solver.cpp, whose transitive closure is the whole library, so this target takes EVERY source of the hven target from hven_testing_library (compiled once, shared by all whole-library seam executables) with
# HVEN_TESTING defined, taking hven's own sources, include directories and compile definitions from the target itself (derived, not carried), and does not link hven::hven: libhven.a's objects and these
# define the same symbols.
```

#### tests/bench/CMakeLists.txt (RS-6a)

```
# bench/ tests: hven_bench_tests (RS-6a) -- the tests that pin a bench/*.h instrument or drive the
# measurement binary: the corpus cells and runner (test_corpus_cells), the bench dump CLI
# (test_bench_dump), the crossover legs (test_crossover_legs), the SNOPT bridge gate (only when
# the root-level SNOPT detection succeeded) and the model-surface KKT instrument
# (test_model_surface_kkt, built on every platform).
#
# bench/ipm_corpus_leg.cpp is COMPILED INTO this binary, on the same reasoning corpus_cells.h is
# quote-included into test_corpus_cells.cpp -- one implementation shared by the measurement binary
# and the assertion that guards it, never a second copy. The single-row mode's pin is a statement
# about two of the leg's OWN FUNCTIONS agreeing (the routing and the row builder), which only an
# in-process call can make. It is an EXTRA source: a path out of the tree has no place in the list
# of this directory's own files.
#
# The wall-deadline tests in test_corpus_cells.cpp (CorpusRunnerProcess.WallDeadline*) are SUBPROCESS
# tests that invoke the compiled hven_sqp_corpus binary; the dependency and the
# HVEN_SQP_CORPUS_BINARY path macro are wired in bench/CMakeLists.txt, where hven_sqp_corpus exists.
#
# The committed baselines the cells test re-scores through the offline --from-csv path are named by
# path, not copied: the artifact and the evaluator hold each other in place -- if either moves, the
# pins fail and whoever moved it has to re-sweep rather than re-label. History of the pointers:
#   * REPOINTED AT U0 (phase-C flag unification, 2026-08-16, declared): the baseline of record is the
#     U0 re-derivation; the pre-U0 baseline stays frozen at its old path, still read by the
#     frozen-vs-frozen continuity tests through the PRE_U0 define.
#   * The gate battery's two artifacts (the kSsn arm IS the phase-7 verdict) and the post-D0-repair
#     re-sweep of BOTH arms (CSV schema 37; the three above are schema 14/31 and deliberately NOT
#     regenerated, which the reader's optional-tail contract exists for).
#   * M6: the DECLARED schema-76 kIpqp baseline over the 27-cell U0 replay set,
#     re-pointed at the measured ipqp_init_mu's own dated dir.
#   * M6: the TOP-LEVEL interior-point leg's baseline (--engine interior, 19 columns); M8
#     re-pointed it at the file re-derived at the absent-bound threshold's default; M8
#     re-pointed it at the file re-derived through the declared stop-reason column map; the
#     B7 and flip files are frozen.
# The SNOPT bridge's referee gate adds FOUR tests ONLY when SNOPT was detected, so the suite size is a
# function of the machine, deliberately; the gate includes ../../bench/snopt_f7_driver.h by relative
# path (one implementation of the bridge, shared by the measurement binary and the assertion).
# test_model_surface_kkt was a hven_model_tests source (built everywhere, -O1). The rest were
# hven_sqp_tests sources: UNIX-only.
# The SNOPT bridge's referee gate: the source and the hven_sqp_snopt link only when the root-level
# detection succeeded (hven_sqp_snopt carries both the include path and the HVEN_SQP_HAVE_SNOPT
# definition the source additionally guards itself with). Gated by NOT WIN32 like its siblings.
```

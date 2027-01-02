# CI lanes

`.github/workflows/ci.yml` runs a three-OS matrix on every push to `main`
and every pull request: `linux-clang-release`, `macos-clang-release`, and
`windows-clang-release`, with `linux-gcc-install-smoke` beside the Linux one.
The macOS job is one definition with a matrix: `macos-clang-release` builds
with Homebrew's LLVM clang 22, and `macos-appleclang-release` runs the same
build with Apple clang under the condition of `linux-release-checks`. All are
expected green, and this project's own merge rule treats a red lane as
blocking — but that rule is a
convention, not an enforced one: **branch protection is not enabled, so
GitHub does not require any of them to pass before a merge.** See "Branch
protection" below for the precondition still outstanding. A `concurrency`
group (`ci-${{ github.ref }}`,
`cancel-in-progress: true`) cancels a ref's stale in-flight run whenever a
newer commit lands on the same ref.

## Linux lane (`linux-clang-release` job)

Runs on `ubuntu-latest`. Steps:

1. Checkout with `submodules: recursive` (pulls `dep/eigen`, `dep/fmt`, `dep/lusol-cpp`,
   `dep/ssids-cpp`, `dep/metis-nd`).
2. Install `clang`, `ninja-build` and `ccache` via apt.
3. Install Intel MKL, pinned to `intel-oneapi-mkl-devel-2026.2` (the lane is the reference build for the exact route pins, so
   it names its MKL; 2026.1 and 2026.2 are bit-identical on every route-pin cell)
   via the Intel oneAPI apt repository, then export `ONEAPI_ROOT` and `MKLROOT` into
   `$GITHUB_ENV` so `cmake/FindMKL.cmake` is not limited to its three
   hardcoded fallback paths for libiomp5's directory (the piece most prone
   to moving between oneAPI package layouts). MKLROOT itself still assumes
   the mkl/latest symlink apt creates.
4. Configure with the `linux-clang-release` CMake preset and `-DHVEN_WITH_SPRAL=ON`: this job
   alone builds, tests and installs the second sparse solver (`docs/build.md`); every other job
   keeps the default, OFF. Configure also
   decides whether this runner is the **reference build** for the exact route
   pins (`docs/testing.md` "The reference build"): `tests/CMakeLists.txt`
   probes the runner's MKL dispatch (CPU vendor, AVX2 / FMA / AVX-512F,
   `mkl_cbwr_get_auto_branch()`), and only the derivation box's signature
   compiles the pinned arms; any other runner compiles the portable arms. The
   hosted pool mixes CPU models, so this is per-run: run 40985070468 passed on
   one runner and moved 39 route cells on an AVX-512 one, same commit and
   image. A run that lands off-reference is green on the portable
   contract, not a pin check.
   Then "Runner CPU and MKL dispatch" prints `lscpu` and
   `build/tests/hven_mkl_dispatch.txt` (the signature and the verdict) every
   run, so a lane result is always readable against its hardware. The
   coverage lane prints `lscpu` the same way, and its configure output carries
   the verdict.
5. Build (`cmake --build build`), through the compiler cache ("The compiler
   cache" below).
6. Test (`ctest --test-dir build --parallel "$(nproc)" --output-on-failure`;
   "Tests in parallel" below).
7. Accelerate backend syntax check, stubbed
   (`scripts/check_accelerate_syntax_linux.sh`) — cheap and Linux-runnable,
   so it rides in this job rather than a separate one. See that script's own
   header comment and `docs/testing.md` for exactly what it does and does
   not prove; it is not a substitute for the macOS lane below.

After those, the job runs the slow suite (weekly and by hand only) and the
install smoke's clang arm, which installs the tree just built and builds the
consumer against it (`HVEN_INSTALL_SMOKE_BUILD_DIR`), and the installed export
contract of that tree.

Three more Linux jobs stand beside it:

- `linux-gcc-install-smoke`, on every run: the install smoke under the system
  compiler (GCC), which builds the library again, and the installed export
  contract.
- `linux-release-checks`: PCH neutrality (`scripts/check_pch_neutrality.sh`)
  and the install smoke with sequential MKL. It runs **not** on every push but
  weekly, on `workflow_dispatch`, and on a pull request to `main` that is not a
  draft (marking a draft ready starts it: the `ready_for_review` type of the
  `pull_request` trigger). Otherwise GitHub shows it as skipped.
- `linux-weekly`: a two-entry matrix, the library and tests in `STRICT` mode
  under Ubuntu 24.04's Clang 18, which rejects a structured binding captured by
  a lambda under OpenMP, and in `SAFER_FAST` mode under the runner's default
  Clang. It runs weekly and on `workflow_dispatch` only.

`scripts/ci_linux_local.sh` runs every step of the three gate jobs on a local
Linux machine, including those the push run leaves out, with their preset and
flags; its header says what it does not cover (the macOS and Windows jobs, the
coverage job).

This lane is observed, repeatedly, on GitHub's own infrastructure — it is
no longer a claim resting on local verification plus a lint check. At the
time this page was last updated it had run green on every push to `main`
since the repository gained a remote (`gh run list` against
`GrantHecht/hven` shows an unbroken string of `success` runs for the `ci`
workflow). Locally, the same configure/build/ctest sequence (steps 4-6
above) is also re-verified by hand before every push to this lane, on both
the release and debug presets — 116/116 tests passing, 0 failed, at the
commit that added the three-OS matrix.

## Tests in parallel

All three lanes run one test process per core. A test that cannot share the
machine says so to ctest where it is registered:

- `RUN_SERIAL`: the three corpus-runner wall-deadline tests (`tests/bench`,
  not on Windows) and the forced time-limit exit test (`tests/solver`), whose
  outcome depends on how soon a process is scheduled.
- `RESOURCE_LOCK`: the compile-fail probes and `HeaderSelfContained`, which
  run a nested build in the one build directory.
- A longer `TIMEOUT` for the one test that needs about three minutes alone
  (`tests/qp`).

The test executables link their own main (`tests/support/gtest_main.cpp`), so
that with `GTEST_OUTPUT` naming a directory every process writes a report of its
own name. A new test that writes a file uses a name no other test uses; one
that asserts or budgets wall-clock time is made `RUN_SERIAL`.

## The compiler cache

The three gate lanes and the `macos-appleclang-release` matrix entry run their
main build through ccache, kept between runs by
`actions/cache` (600 MB compressed at most per cache, saved after the build
whatever the tests say). The job log's "Compiler cache hit rate" step prints the
hit line, then every counter, with the uncacheable calls by reason. On Windows
the job has CMake track dependencies with `/showIncludes`, because ccache does
not cache a `clang-cl` call with a `/clang:` option. ccache serves an object
only when the compiler (as `--version` names it), the command line and the
content of every file read all match, so a new compiler, flag or MKL gives a
miss; the cache key names the compiler and MKL versions as well.
`CCACHE_SLOPPINESS=pch_defines,time_macros` and `-fno-pch-timestamp` are what
ccache's manual requires with a precompiled header (`docs/build.md`, "ccache").
Only the main build is saved: the other builds do not pin the CPU target, and
`check_pch_neutrality.sh` disables ccache.

## macOS matrix (`macos-clang-release` and `macos-appleclang-release`)

The macOS job has one definition and a matrix whose entries are named
`macos-clang-release` and `macos-appleclang-release`; the list of entries is
computed from the event. `macos-clang-release` runs on `macos-latest` (Apple
Silicon) on every workflow run except the weekly schedule, and builds with
Homebrew's LLVM clang, pinned to `llvm@22` (the unversioned `llvm` formula is
23): `brew --prefix llvm@22` locates it. `macos-appleclang-release` runs the
same build on the same runner image with Apple clang (Xcode Command Line
Tools) under the same condition as `linux-release-checks`: weekly, by hand,
and on a pull request to main that is not a draft.

Both entries use the `macos-clang-release` CMake preset (`CMakePresets.json`;
`binaryDir` `build-macos/`). The preset leaves `CMAKE_C(XX)_COMPILER` unset
because Homebrew's prefix differs between machines, and names LLVM clang 22 as
the compiler it expects. The job's compiler-selection step exports
`HVEN_CI_CC` and `HVEN_CI_CXX` through `$GITHUB_ENV`: the LLVM entry sets them
to `$(brew --prefix llvm@22)/bin/clang` and `clang++`; the Apple entry sets
them to `/usr/bin/clang` and `/usr/bin/clang++`, which hand the SDK to Apple's
compiler (the compiler behind them, called by its own path, finds no standard
headers). The version report, compiler cache key, Configure and install
smoke all use those variables. Accelerate is a system framework, found by
`cmake/FindAccelerateSparse.cmake` via the SDK's default framework search path
with no install step at all in either entry.

Steps (both entries; only the LLVM entry installs `llvm@22`):

1. Checkout with `submodules: recursive`.
2. Install `ninja` and `ccache` with Homebrew (`brew install ninja ccache`);
   the LLVM entry also installs `llvm@22` (`brew install llvm@22`).
3. Select the two compiler paths for this matrix entry and export them as
   `HVEN_CI_CC` and `HVEN_CI_CXX`, then report the C++ compiler version
   (`"$HVEN_CI_CXX" --version`).
4. Derive this runner's machine-class label and export it as
   `HVEN_RIG_MACHINE` for every later step (see "The machine label names the
   runner CLASS" below for how it is built). One source, two consumers: the
   Test step, where the committed Accelerate float rows are asserted, and the
   report step, where new ones are derived. Without it the Test step observes
   the host's `uname` instead, every Mac float row reports CONTEXT-MISMATCH,
   and this lane gates counters and states while checking no numbers at all —
   which is how the lane behaved before this step existed.
5. Configure with the `macos-clang-release` CMake preset (`CMakePresets.json`;
   `binaryDir` `build-macos/`), passing
   `-DHVEN_SIMD_ARCH=apple-m1 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.3`
   `-DCMAKE_C_COMPILER="$HVEN_CI_CC"` and
   `-DCMAKE_CXX_COMPILER="$HVEN_CI_CXX"`.
6. Build (`cmake --build build-macos`), through the compiler cache.
7. Test (`ctest --test-dir build-macos --parallel "$(sysctl -n hw.ncpu)"
   --output-on-failure`) — the one lane
   whose run asserts committed float rows rather than reporting them as
   context-mismatched. The step sets `VECLIB_MAXIMUM_THREADS=1` (to make
   Accelerate's results run-to-run deterministic): two runs of identical code differed on 19 of 68
   failing cells while Accelerate's threading was unpinned. The library respects a pre-set value
   (`ensure_accelerate_initialized` uses `setenv(..., 0)`). Accelerate values recorded
   unpinned are re-observed under it.

The Linux and Windows lanes deliberately set no such label: their committed
float rows are pinned to the machine they were derived on, which is not a
GitHub runner, so those rows report CONTEXT-MISMATCH there by design. Naming
a runner as the derivation machine would make them assert against hardware
they were never observed on.

The LLVM clang lane's compiler ID is `Clang`, which takes the flags
`cmake/hven_compile_options.cmake` gates on that ID: the `-mllvm
-inline-threshold=225` pair, `-Wabsolute-value`, `-ftime-trace` when
`COMPILE_TIME_TRACE` is on, and LTO when `HVEN_LINK_TIME_OPT` is on. Apple
clang's ID is `AppleClang`, which does not match that gate, so those flags are
absent on the Apple clang lane. `HVEN_LINK_TIME_OPT` is off by default.

**Erratum.** An earlier version of this task's report (and, uncorrectably,
pushed commit `026b578`'s message) described the first green macOS run as
"114/116 tests passing". That denominator was wrong: the macOS lane builds
and runs **51** of the suite's 116 total cases, not 116 — see "What this
lane covers" below for why. The correct figure for that run was 2 failures
out of 51, both since fixed (see this task's report for the diagnosis). The
substance of the finding (Accelerate compiled, linked, and ran correctly on
first contact, with only a rig-harness bug surfacing) was accurate; only the
denominator was not.

**What this lane covers: 51 of 116 cases, not the whole suite.** macOS
compiles a materially smaller test surface than Linux, by design. Real
per-category counts, diffed from both jobs' own actual test-name lists
(Linux from a local native-only build, macOS from CI run 31287205323 — not
estimated):

| Suite | Linux | macOS | Why the difference |
| --- | --- | --- | --- |
| `SymmetricFactor` (MKL-specific: perturbed-pivot evidence, phase-split partial solves) | 26 | 0 | `tests/linear/CMakeLists.txt`: `if(NOT APPLE)` |
| `PardisoIparmObservation` | 4 | 0 | same file, same gate |
| `MklFactorizeFaultInjection` | 2 | 0 | MKL-only fault-injection seam |
| `AuditRuntimeShim` (the consumed-surface audit's runtime half) | 3 | 0 | `tests/golden_rig/CMakeLists.txt`: `if(UNIX AND NOT APPLE)` — Linux-only, not Windows either (see `docs/testing.md`'s audit section) |
| Rig parity arms (`native-sqp-parity`, `native-psiopt-parity`; 32 of the 48 `Arms/*` cases) | included in the 48 | 0 | `seam_registry.cpp`: `#if !defined(__APPLE__)` — native rig arm only on Apple (16 `Arms/*` cases) |
| `SymmetricFactorPardisoOnlyOptions` | 2 (`...DoesNotThrowOnMkl` cases) | 3 (`...ThrowsAtConstruction` cases plus a default-options case) | same file, platform-conditional halves with a genuinely different case count on each side, not just different names |
| `AccelerateInertiaQueryFaultInjection` | 0 | 1 | Apple-only fault-injection seam (the structural mirror of `MklFactorizeFaultInjection`, which is why the counts don't need to match) |
| Everything else (native `Arms/*` only — 16 of the 48 — plus `DenseSymmetricFactor`, `PatternHash`, `SymmetricFactorEvidenceInvariants`, `SparseBackendLink`, `Version`, `GoldenRigAudit.StaticScanSelfTest`; `FailByDesignControl`'s skip case, counted in these figures, was removed with the old-seam adapters -- the counts below are the historical snapshot of that table) | 47 | 47 | backend-neutral, same cases both sides |

macOS total: `47 + 3 (SymmetricFactorPardisoOnlyOptions) + 1
(AccelerateInertiaQueryFaultInjection) = 51`. Linux total: `47 + 26 + 4 + 2 +
3 (AuditRuntimeShim) + 32 (parity arms) + 2
(SymmetricFactorPardisoOnlyOptions) = 116`. (Windows is a third, smaller
number again — 113 — for the unrelated `AuditRuntimeShim` reason in that
row; see the Windows lane section.) None of the 51 macOS cases are skipped
by design on a native-only checkout except the two the "What a green lane
does and does not fill in" section below already names. A green macOS run is
strong evidence for the Accelerate backend specifically — it is not evidence
about MKL Pardiso semantics, which no macOS job can exercise.

**This is the milestone's first real Apple-hardware run.** The Accelerate
session, shim, and Apple-gated test halves
(`src/linear/accelerate_session.cpp`, `accelerate_backend.cpp`,
the three `#if defined(__APPLE__)` test blocks under `tests/linear/`) have,
up to this job's first green run, only ever been syntax-checked against a
hand-written stub of `<Accelerate/Accelerate.h>` on Linux
(`scripts/check_accelerate_syntax_linux.sh` — see that script's own header
comment and `docs/testing.md` for the exact claim ceiling that check
supports and does not exceed). First-contact compile, link, or runtime
failures in this job are expected and are treated as real findings about
the Accelerate backend or the stub it was checked against, not as
embarrassments to explain away — each one gets fixed, documented in the
task report that closes this work, and folded into `docs/testing.md`'s
claim-ceiling bookkeeping and the project's Mac docket.

## Windows lane (`windows-clang-release` job)

Runs on `windows-latest`. Steps:

1. Checkout with `submodules: recursive`.
2. Install Ninja and ccache (`choco install ninja ccache`) — LLVM/clang-cl is preinstalled on
   the runner image at `C:\Program Files\LLVM\bin\clang-cl.exe`, the same
   path tycho's own `x64-Clang-Release` preset (`CMakePresets.json`, read
   read-only as this job's clang-cl precedent) hard-codes.
3. Install Intel MKL, cached (see below).
4. Configure with the new `windows-clang-release` CMake preset
   (`CMakePresets.json`; `binaryDir` `build-windows/`) — its
   `CMAKE_C(XX)_COMPILER*`/`CMAKE_LINKER`/architecture/toolset block is
   tycho's `x64-Clang-Release` preset verbatim.
5. Build (`cmake --build build-windows`), through the compiler cache.
6. Test (`ctest --test-dir build-windows --parallel $env:NUMBER_OF_PROCESSORS
   --output-on-failure`).

**MKL install, cached.** Intel MKL has no Windows apt-equivalent one-liner,
and its offline installer is large (~1.9 GB for the combined oneAPI
Base+HPC installer this job downloads, even though it only extracts two
components from it), so the install is cached with `actions/cache`, keyed
on the installer version plus the exact component set
(`windows-oneapi-2026.1.0.191-mkl.devel-openmp-v1` — bump this key whenever
either changes). On a cache miss, `scripts/install_windows_mkl.bat` runs
the same two-step pattern Intel's own CI reference
([`oneapi-src/oneapi-ci`](https://github.com/oneapi-src/oneapi-ci),
`scripts/install_windows.bat`) and other public
oneAPI-on-GitHub-Actions setups use: download the offline installer `.exe`
(a self-extracting archive holding every toolkit component), extract it
locally, then run its embedded `bootstrapper.exe` with `--components=` to
install only `intel.oneapi.win.mkl.devel` (MKL's headers and import libs —
confirmed as a real, currently-published component id via
[`oneapi-src.github.io/oneapi-ci`](https://oneapi-src.github.io/oneapi-ci/))
and `intel.oneapi.win.openmp` (the OpenMP runtime `cmake/FindMKL.cmake`'s
default, unset-`MKL_USE_SEQUENTIAL` threading layer links against —
`libiomp5md.lib`). That component id was chosen by inference when this job
was first written, not confirmed against Intel's own component listing the
way the MKL id was — it is now confirmed by the strongest evidence there
is: the component installed, `libiomp5md.lib` resolved at configure time,
and every test binary that links it loaded and ran, across five real CI
runs. After install, `MKLROOT` and
`ONEAPI_ROOT` are exported into `$GITHUB_ENV`, mirroring the Linux job's own
step, so `cmake/FindMKL.cmake` looks under the actual Windows install
location rather than depending on one of its Linux-shaped hardcoded
fallback paths matching by accident. An alternative considered and set
aside: the NuGet packages `intelmkl.devel.win-x64` /
`intelmkl.redist.win-x64` / `intelopenmp.devel.win` — downloaded and
inspected directly (`nuget.org/api/v2/package/intelmkl.devel.win-x64/2026.1.0.226`)
while writing this job. Their internal layout
(`<pkg>/build/native/include`, `<pkg>/build/native/win-x64`) does not
match any hint path `cmake/FindMKL.cmake` already knows, which would have
meant either patching that Find module or re-staging files into a
synthetic `MKLROOT` tree; the offline-installer route needs neither, since
its install layout is the same `<oneAPI root>/mkl/<version>/...` shape
`cmake/FindMKL.cmake`'s existing (Linux-derived) hints already anticipate.

**The cache's SAVE and RESTORE paths have both run successfully.** The first
green cold run saved the ~1.17 GB `mkl/` + `compiler/` tree under
`Windows-windows-oneapi-2026.1.0.191-mkl.devel-openmp-v1`. GitHub Actions
run [31289696937](https://github.com/GrantHecht/hven/actions/runs/31289696937),
job `windows-clang-release`, then recorded a cache hit, skipped the
conditional install step, and used the restored tree to configure, build,
and pass all 113 tests. That cache-hit job finished in 2m42s, compared with
18m34s for the cold run. The restored files plus the exported `MKLROOT`,
`ONEAPI_ROOT`, and PATH entries were therefore sufficient without registry
state from an installer invocation in that job.

**Local Windows builds have a hard `bash` prerequisite, not just a Ninja and
clang-cl one.** `tests/golden_rig/CMakeLists.txt` locates `bash`
(`find_program(HVEN_BASH_EXECUTABLE NAMES bash REQUIRED)`) to run
`GoldenRigAudit.StaticScanSelfTest`'s `static_scan.sh` on `WIN32`, since
Windows' `CreateProcess()` has no shebang-execution mechanism the way
Linux's and macOS's `exec()` do. The `REQUIRED` keyword makes a missing
`bash` a **hard configure-time failure of the entire project**, not a
skipped test — a plain clang-cl/Visual Studio setup with no Git for Windows
on `PATH` cannot configure `hven` at all until one is installed, over a
single shell-script test. On `windows-latest` this resolves to Git for
Windows' `C:\Program Files\Git\bin\bash.EXE`, already relied on elsewhere in
this same workflow's own `shell: bash` steps, so CI needs no extra install
step for it — a local Windows checkout does, if it lacks Git for Windows
(most won't, but it is worth stating as a real prerequisite rather than
leaving a first-time contributor to discover it from a configure error).

**The Windows/clang-cl flag set had never run here before this job; it now
has, green, repeatedly.** `cmake/hven_compile_options.cmake`'s `WIN32`
branches were migrated from tycho verbatim — a direct diff against tycho's
own `cmake/tycho_compile_options.cmake` at the time this job was written
showed no functional difference, only comment wording — so the flags
themselves carried tycho's own Windows track record even before this job
ran. What had never run before was everything hven-specific wrapped around
them on this exact runner image: `HVEN_FP_MODE=SAFER_FAST`'s clang-cl
`/clang:-fno-finite-math-only` feature-detection check (`CMakeLists.txt`),
`cmake/FindMKL.cmake`'s Windows hint paths against a freshly-installed
oneAPI, and the combination of all of the above with
`cmake/hven_sparse_backend.cmake`'s non-Apple branch. Those first-contact
risks are now resolved: green Windows runs have executed the
feature-detection check (`SAFER_FAST` was the default mode until 0.2.3; the
job now builds `STRICT` and does not reach it), resolved a freshly installed or cache-restored
oneAPI tree through `cmake/FindMKL.cmake`'s Windows hints, and configured
the non-Apple branch, before building and passing the full Windows test
set — with no first-contact failures surfacing to document.

**Formal closure of a parked item:** the earlier "`HVEN_FP_MODE=SAFER_FAST` is
unexercised by numeric code" deferral (never formally closed in these docs)
was superseded while `SAFER_FAST` was the default: it ran under every golden-rig
trace at 1e-14 relative tolerances on Linux, macOS, and Windows alike, this
section's feature-detection evidence included. Since 0.2.3 the default is
`STRICT`, every job builds that, and no job builds `SAFER_FAST`: the mode can
still be selected, and is exercised only where somebody selects it.

## Coverage lane (`linux-clang-coverage` job) — added 2026-09-14

`.github/workflows/ci.yml:30` carries a fourth job the three sections above do
not describe: a **report-only** coverage lane (a maintainer decision, 2026-08-25). It
runs the suite under LLVM source-based coverage through
`scripts/run_coverage.sh`, publishes the per-file table and the HTML as an
artifact, and puts the totals row in the job summary. It has **no percentage
gate** and is not meant to be a required check; its triggers are deliberately
narrower than the gate lanes' (`main` pushes and manual dispatch only, not pull
requests, until the instrumented-suite runtime on a hosted runner is observed).
Everything it produces is an **instrument tree** reading: never a pin, never a
baseline, never a timing.

**The instrument-tree exclusion hook.** `scripts/run_coverage.sh` owns the whole
configure/build/ctest/report path so CI and local runs cannot drift, and it also
owns the disposition for the three cells that failed under CI's first
coverage run. The hook is a ctest `-E` regex inside the
script (`COVERAGE_EXCLUDE_REGEX`, overridable in the environment for a one-off
run) under a **two-condition rule**: a cell is named there only if (i) it is
*observed* to fail under the instrument tree — the coverage flags change codegen,
so a byte-strict float pin that holds under the uniform flag regime can fail here
— **and** (ii) its paths are covered by other cells that pass. Condition (ii)
matters because a failing gtest still writes its `.profraw`: tolerating a failure
keeps that cell's coverage, while `-E` drops it. A cell that fails instrumented
but covers paths nothing else reaches is therefore *tolerated*, not excluded.
**The list ships EMPTY**, and that is the finding rather than an omission — all
three candidates ran and passed on later reads of the box. Every
run prints the regex in force beside its ctest status, so a report read later
cannot mistake an empty exclusion for a wide one.

**`COVERAGE_TOLERATE_FAILURES=1`** stays as CI's escape hatch and is what the
lane sets: the report still comes from whatever ran, and the failure signal is
preserved separately in the job summary. It is no longer the *mechanism* for those
three cells — the hook above is — but it remains the right answer for a foreign
runner microarchitecture, which is where the original observation was made.

**A known reporting effect: the PCH under-read.** Library headers whose inline
bodies are compiled inside a TU that consumes the precompiled header can report
**0.00 % lines while their functions demonstrably execute**. The A/B is
`docs/notes/data/2026-09-m6-w6-coverage-close/pch-experiment.txt`: with
`CMAKE_DISABLE_PRECOMPILE_HEADERS=ON` all four such rows fill in, and the
mismatched-function count over that object set falls (126 → 92) without reaching
zero, so the PCH is a large part of this effect and not the whole of it. This is
a defect in how an instrument tree *reports*, not in the shipped library, and it
is **not** a reason to change the build: the PCH's membership list is
evidence-gated on compile time and byte-identical objects
(`scripts/check_pch_neutrality.sh`). Read a 0 % header row on this lane against
that experiment before concluding the code is untested. A future read that wants
those rows right can take the reduced PCH-off arm beside the main read, at the
cost of one extra build.

**Codecov is the maintainers' item.** The upload step no-ops until the
`CODECOV_TOKEN` secret exists, and `codecov.yml` pins both status checks
informational — the service displays coverage and never gates a merge. The one
outstanding piece is **path mapping**: the first
upload succeeded and that "any dashboard oddity is a path-mapping config item"
(`docs/notes/2026-08-m5-ledger.md:625-627`). That is a dashboard-side
configuration owned by the repository owner, not a CI change, and it has not
been touched.

## Build and test presets: what CI actually exercises

`CMakePresets.json` ships `buildPresets` and `testPresets` for all four
configure presets, but the macOS and Windows CI steps above invoke the
underlying build directory directly (`cmake --build build-macos`,
`ctest --test-dir build-windows --output-on-failure`), not
`cmake --build --preset macos-clang-release` /
`ctest --preset windows-clang-release`. Practical effect: those two
presets' `configurePresets` entries are exercised by every green run (CI
would not be green otherwise), but their `buildPresets`/`testPresets`
entries — including the `-j3`/`-j4` `nativeToolOptions` — are not; nothing
in this repository's CI has ever invoked them. This is a deliberate choice
made here, not an oversight rediscovered later: switching the two steps to
`--preset` form would make those preset entries load-bearing at effectively
no behavioral cost, but it is also a change to a now-fully-green matrix
made for preset hygiene rather than because anything is broken, so it is
left as a documented, low-priority follow-up rather than bundled into this
page's other corrections. The Linux job's `buildPresets`/`testPresets`
entries are unaffected either way — that job predates this note and was
not touched by it.

## Branch protection (human step, GitHub settings)

Not automatable by this repository's own files — a human with admin access
to `GrantHecht/hven` needs to open **Settings → Branches → Branch protection
rules** for `main` and set **Require status checks to pass before merging**
to include these job names:

- `linux-clang-release`
- `linux-gcc-install-smoke`
- `macos-clang-release`
- `macos-appleclang-release` (runs on the same condition as
  `linux-release-checks`, and is skipped where that condition is false, which
  GitHub counts as passing)
- `windows-clang-release`
- `linux-release-checks` (skipped where its condition is false, which GitHub
  counts as passing)

Do this once all three have recorded at least one successful run on a real
pull request against `main` — requiring a check that has never gone green
locks out every PR until it does. **That precondition is not yet met.**
Every CI run to date (`gh run list`) has `event: push`; the `pull_request`
trigger itself has never fired. The push path and the `pull_request` path
share the same job definitions and the same `concurrency` group
configuration, so risk is low, but the PR-specific behavior — how the
concurrency group resolves on a `refs/pull/N/merge` ref, and whether GitHub
records the required-check names from a PR-triggered run identically
to a push-triggered one — is UNOBSERVED. Enabling branch protection is a
one-line config change on GitHub's side that this repository's files cannot
force; opening (or re-triggering) a real pull request against `main` is
what actually closes this gap, and should happen before, not after, the
step above.

## UNOBSERVED discipline: Apple hardware

CLAUDE.md's rule stands regardless of what this page says: **no
Apple/Accelerate value may be fabricated, zero-filled, or interpolated —
absent evidence is reported as absent.** What has changed with this task is
*where* that evidence now comes from.

Before the `macos-clang-release` CI job existed, this repository's only
possible source of real Apple-hardware evidence was a human running the
manual routine below by hand and recording the row in the table. That table
is kept below as the historical record of every hand-run observation to
date; do not delete or backfill it. Record, for every run: the machine
(model, chip), macOS version, Xcode/LLVM version, date, commit hash, and the
configure/build/ctest result.

```bash
mkdir build && cd build
cmake .. -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja
ctest --output-on-failure
```

| Date | Machine | macOS | Commit | Result |
| ---- | ------- | ----- | ------ | ------ |
| —    | —       | —     | —      | UNOBSERVED |

**That condition is now closed.** `macos-clang-release` has executed on
GitHub's own Apple Silicon runners and passed: run
[31287205323](https://github.com/GrantHecht/hven/actions/runs/31287205323),
commit `ca2744c1ba41bf111a71900ba3034897fd314144`, runner image
`macos-26-arm64`, **51 tests: 49 passed, 2 skipped
(`SparseBackendLink.AcceleratePlaceholderUnobserved`,
`FailByDesignControl.ControlsArePresentForWhicheverOldSeamsThisBuildHas` —
both skip by design on a native-only checkout, not failures), 0 failed**.
The Accelerate
session, the Accelerate adapter and every `#if defined(__APPLE__)` test
half compiled, linked and ran on real hardware for the first time there,
and that whole lane re-runs on every push to `main` and every pull
request. It is the ongoing execution record for this backend now; the
hand-run table above stays as history and is not backfilled from it.

### What a green lane does and does not fill in

Green means the Apple *code paths* execute. It does **not** by itself put a
number in an expected table — the ctest step asserts, it does not report,
and a passing assertion against an `UNOBSERVED` slot is recorded as an
unfilled slot rather than as an observation.

The route from this lane to a filled Accelerate row is the
`Emit the Accelerate observations for derivation` step: it runs
`hven_golden_rig_report` in report mode after the gate and uploads
`rig-report-accelerate.txt` as a build artifact. That file's observations
block is the same paste-ready CSV the local three-seam derivation uses, so
an Accelerate row gets filled by copying it out of a named artifact from a
named run — never by typing what a Mac is assumed to produce. Whoever
fills one records the run id and the commit beside the row's own
provenance columns, so the artifact can be fetched again and the row
re-checked against it.

**First derivation from this route, 2026-08-09.** Four `workflow_dispatch`
runs, in two sequential pairs, all `macos-26-arm64` and all green at 51/51.
The first pair ([31295310213](https://github.com/GrantHecht/hven/actions/runs/31295310213),
[31295501823](https://github.com/GrantHecht/hven/actions/runs/31295501823))
exposed the machine-label problem below; the second pair
([31295853190](https://github.com/GrantHecht/hven/actions/runs/31295853190),
[31295971689](https://github.com/GrantHecht/hven/actions/runs/31295971689),
commit `a74cb4b3a69f`) ran with the corrected label and is what the
committed rows come from. **Each pair is byte-identical internally, and all
four agree on all 223 values** — the label change moved provenance, not
numbers.

**218 of the 223 `native@accelerate` observations are committed**; the five
exceptions are explained under the build-configuration limit below.

They are worth reading for more than their count: `perturbed_pivots` came
back **absent** rather than a zero, `zero_is_derived` came back **false**
because Accelerate's `SparseGetInertia` measures the zero class instead of
deriving it, and a pre-factorization inertia query answered `kUnavailable`
with counts left at `-1`. Those are the per-backend semantics the frozen
table asserts, confirmed on hardware for the first time — and the first two
are exactly what the old seam's Apple branch gets wrong.

**Trigger the two runs sequentially, not together.** The workflow's
concurrency group is keyed on the ref with `cancel-in-progress: true`, so a
second dispatch on the same ref cancels the first.

**The machine label names the runner CLASS, and is derived rather than
written.** The first pair labelled itself `github-macos-latest-apple-silicon`,
which names a moving alias: GitHub has repointed `macos-latest` at new
hardware more than once, and a float pinned to that string would go on
asserting across the change — the same label describing a different machine,
which is the one substitution the context gate exists to catch. A dedicated
step near the top of the job now builds the label from `$ImageOS` and
`runner.arch`, giving `github-macos26-arm64`, so the pin follows the image and
stops matching when the image moves. It fails loudly if `$ImageOS` is unset,
because a malformed-but-consistent label is the same quiet failure in
different clothes. The derivation lives in that one step and reaches the rest
of the job through `$GITHUB_ENV`: it used to sit inside the report step alone,
which meant the Test step ran unlabelled and asserted none of the rows the
report step's own label was written to fill.

Two further limits on what that artifact can ever fill:

- **Native arms only.** The old-seam adapters have been removed from the
  rig, so `psiopt-old@accelerate` can never be observed and stays
  `UNOBSERVED`.
- **A row still has to reproduce before it is committed**, and on this
  route the second gate is the one that binds. Reproduction across runs is
  easy to get — two dispatches, and the artifacts were byte-identical. The
  build-configuration gate is not, because **there is no macOS Debug lane**:
  every Accelerate observation this project has is a Release observation.
  For a table pinned to Release alone that is exactly right. For a table
  declaring `Release, Debug`, committing an Accelerate float would make the
  banner claim a Debug reproduction for that arm which nobody has ever run,
  so **five float rows (P6, T7) stay `UNOBSERVED`** — not for want of a
  measurement, but because the declaration is table-wide and would be
  inherited from a different arm. Narrowing those two files to Release
  instead would cost their MKL rows 24 Debug float assertions to gain 5,
  which is the worse trade. They are closed by a Mac Debug observation, or
  by making the build configuration per-arm rather than per-table.

The manual trigger (`workflow_dispatch`) exists for exactly this: asking
for a derivation artifact should not require inventing a commit to push.

### What a per-backend divergence needs before an arm is written

A green macOS lane licenses a per-backend *counter* arm and does not license a
per-backend *float* arm. That asymmetry, the convention for writing the arm
(each backend asserts its own observed value; the MKL side is never relaxed
and the pair is never replaced by a range that admits both), and the register
that records what was observed and why the difference is acceptable, are all
specified in `docs/testing.md`, "Per-backend arms, and the divergence
register", with the register itself at
`docs/notes/2026-08-14-accelerate-divergence-register.md`. The CI-side half of
that rule is the one on this page: a run on `github-macos26-arm64` is a real
observation, a run's counter that reproduces across runs is committable, and a
float needs two-run byte agreement because nothing on this lane pins the
reduction order.

## The gtest XML artifact each lane produces

All three platforms upload a `gtest-xml-<platform>` build artifact
(`gtest-xml-linux`, `gtest-xml-macos`, `gtest-xml-windows`; the Apple clang
macOS lane adds `gtest-xml-macos-appleclang`) containing
GoogleTest's XML (JUnit-format) output for the whole run. Each is uploaded
with `if: always()`, so a failing run produces one too — which is when it is
most useful.

Three mechanics worth knowing before reading one:

- **It is produced by `GTEST_OUTPUT`, not by a ctest flag.** `ctest` does not
  forward unrecognized CLI options through to the binaries
  `gtest_discover_tests` registers, so the request arrives as an environment
  variable on the Test step instead of as `--gtest_output`.
- **The value names a DIRECTORY** (trailing slash),
  `${{ runner.temp }}/gtest-xml/`, not a file. `gtest_discover_tests` invokes
  the test binary once per test case; GoogleTest's directory-mode writer
  generates a fresh filename per invocation, where a fixed path would leave
  only the last test's output behind. That choice is not safe between processes
  running side by side, so the tests' own main (`tests/support/gtest_main.cpp`)
  turns the directory form into `<executable>-<pid>-<time>.xml`.
- **`if-no-files-found: warn`**, deliberately: the artifact is diagnostic
  output, and a missing one is not itself a failure the way a missing
  `rig-report-accelerate.txt` is (that one is `error`, because it is the
  derivation route's only product).

What it is *for*: it is where `RecordProperty` observations land durably
instead of being formatted to a console and discarded. Tests that record
rather than assert — the `iparm[18]` `pardisoinit` default in
`tests/linear/seam/test_fault_injection.cpp`, and the observed task-6b residual
columns in `tests/bench/test_corpus_cells.cpp`, the ones the divergence register
reports rather than asserts on Accelerate — put their values in these files,
which is what makes a reported value re-readable from a named run rather than
lost. (The Test step's own comment also names `test_ssn_engine.cpp` here; that
file's Accelerate readings were *pinned* as assertions, and it records no properties today.) It is
diagnostic, never an assertion: nothing in the gate reads it, and a value that
only exists in one of these XML files has been reported, not pinned.

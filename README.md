# hven

hven is a sparse nonlinear-programming (NLP) solver library written in C++20 and
licensed under Apache-2.0. It solves

```
minimize    f(x)
subject to  g_lower <= g(x) <= g_upper
            x_lower <= x <= x_upper
```

with two engines behind one problem type and one result shape:

- an **interior-point engine**, `hven::IpmSolver`;
- an **SQP engine**, `hven::SqpSolver`, whose QP subproblems are solved by one
  of four QP engines: the active-set kernel (the default), the active-set
  walk, a semismooth-Newton engine, or an interior-point QP engine
  ([how to choose](docs/qp-subproblems.md)).

The engines share the sparse and dense linear algebra, the model contract, KKT
assembly, the QP engines and the warm-start currency; each engine has its own
globalization.

**Documentation: [docs/README.md](docs/README.md)** is the index of every
user-facing page. To go from nothing installed to a solved problem, read
[docs/getting-started.md](docs/getting-started.md).

## Status

Version 0.2.4, under active development. Every interface change of the 0.2 line is
listed in [CHANGELOG.md](CHANGELOG.md), and
[docs/migration-0.2.md](docs/migration-0.2.md) gives the before and after of each one,
including the change in what an iteration record describes.

In the repository and tested today:

- Both engines solve a problem declared as an `Nlp` (callbacks for the
  objective, the constraints and their derivatives). The interior-point engine
  also solves a problem built from pieces (small block functions over index
  maps, evaluated across partitions on the library's thread pool); the SQP
  engine refuses that form by name.
- With first derivatives only, the SQP engine runs a damped quasi-Newton
  Hessian (`SqpHessianMode::kLbfgsDamped`); the interior-point engine requires a
  Hessian and refuses such a problem by name.
- Warm starts, the interior-point to SQP hand-off (`to_sqp_warm_start`),
  iteration callbacks, a cooperative stop from another thread, deterministic
  work limits, a console trace and a JSON-lines machine trace.
- Every solve reports exact operation counters. Correctness and performance
  claims in this repository are asserted on counters; wall-clock times are
  informational.

What carries a lesser promise, and is labeled so:

- **Experimental options** live in each engine's `experimental` block and are
  set by name or through the tags of `<hven/experimental/options.h>`, a header
  the umbrella `<hven/hven.h>` does not include. Any of them may change or be
  removed in any release. The options reference lists them in their own
  sections, apart from the user and the advanced options
  ([docs/options-reference.md](docs/options-reference.md)).
- **Counters** come in tiers: a stable core, a `diagnostics` block with no
  compatibility promise, and experimental counters
  ([docs/counters-reference.md](docs/counters-reference.md)).
- **Apple Accelerate.** The macOS build is configured, built and tested against
  the real Accelerate framework in CI. A backend-dependent value that has not
  been observed on Apple hardware is documented as `UNOBSERVED`, never inferred
  from the MKL behaviour, and some settings (for example `common.threads`)
  reach less on Apple.

What each kind of release may change is in [docs/stability.md](docs/stability.md); the
known gaps of this release are in [docs/known-limitations.md](docs/known-limitations.md).

Which engine to try first, and the measurements behind that advice, are in
[docs/guides/choosing-a-solver.md](docs/guides/choosing-a-solver.md).

## Requirements

- A C++20 compiler. The project is developed and tested with clang (clang-cl on
  Windows).
- On macOS: 13.3 or newer, with LLVM clang 22 (Homebrew `llvm@22`) or Apple's
  clang. GCC cannot read Apple's Accelerate headers. hven is built for 13.3
  and tested on macOS 26 and 27.
- CMake 3.24 or newer.
- A sparse linear algebra backend: **Intel MKL** on Linux and Windows, found
  through `MKLROOT` or `ONEAPI_ROOT`; **Apple Accelerate** on macOS.
- Eigen, fmt and lusol-cpp (a sparse LU factorization) are vendored as git
  submodules under `dep/` (their license notices are in [notices/](notices/)).
- Optional, OFF by default: `-DHVEN_WITH_SPRAL=ON` builds a second sparse solver
  into the library, from the submodules `dep/ssids-cpp` (a C++ fork of SPRAL's
  SSIDS) and `dep/metis-nd` (METIS' nested dissection, in C: a C compiler is
  needed too). No solve uses it yet. See
  [docs/build.md](docs/build.md#a-second-sparse-solver-hven_with_spral).
  The test suite fetches GoogleTest at configure time; the library itself
  downloads nothing.

## Build and install

```sh
git clone --recurse-submodules <hven repository>
cd hven
cmake --preset linux-clang-release        # or macos-clang-release, windows-clang-release
cmake --build --preset linux-clang-release
cmake --install build --prefix <prefix>   # build-macos/, build-windows/ for the other presets
```

The install writes `libhven.a` and `libhven_lusol.a` (the vendored sparse LU it
links), the headers (hven's own plus the vendored Eigen and fmt) and the CMake
package files under `<prefix>/lib/cmake/hven` (or `lib64/`, per your platform's `GNUInstallDirs`),
and the license notices under `<prefix>/share/hven/notices`. Built at top level, hven also
builds `examples/` and the test suite; `-DHVEN_BUILD_TESTS=OFF` skips the tests.
The details, including the alignment define a hand-written compile line must
match, are in [docs/getting-started.md](docs/getting-started.md#1-install).

## Use it from CMake

As an installed package, configured with `-DCMAKE_PREFIX_PATH=<prefix>`:

```cmake
find_package(hven REQUIRED)
target_link_libraries(app PRIVATE hven::hven)
```

Or as a subdirectory:

```cmake
add_subdirectory(hven)
target_link_libraries(app PRIVATE hven::hven)
```

Either way a consumer includes one header:

```cpp
#include <hven/hven.h>
```

The programs in [examples/](examples/README.md) each solve one problem and add
one idea to the last; they are built and run by the test suite.

## License

Apache-2.0 ([LICENSE](LICENSE)). Third-party notices are in
[notices/](notices/).

The name: Hven is the island where Tycho Brahe built his observatories, the
ground both his instruments stood on.

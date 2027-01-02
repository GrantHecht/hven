# Getting started with hven

This page takes you from nothing installed to a solved problem and a trace you
can read. It uses the programs in `examples/`, which are built and run by the
test suite, so what is quoted here is code that compiles against the current
headers. When a program is quoted in part, the file name is given.

hven solves problems of the form

```
minimize    f(x)
subject to  g_lower <= g(x) <= g_upper
            x_lower <= x <= x_upper
```

with two engines behind one problem type and one result shape: an interior-point
engine (`IpmSolver`) and an SQP engine (`SqpSolver`). Which to use is
[guides/choosing-a-solver.md](guides/choosing-a-solver.md); this page works with
both.

## 1. Install

### Requirements

- A C++20 compiler. The project is developed with clang.
- On macOS: 13.3 or newer, with LLVM clang 22 (Homebrew `llvm@22`) or Apple's
  clang. GCC cannot read Apple's Accelerate headers. hven is built for 13.3
  and tested on macOS 26 and 27.
- CMake 3.24 or newer.
- A sparse linear algebra backend: **Intel MKL** on Linux and Windows, **Apple
  Accelerate** on macOS. hven's CMake finds MKL through `MKLROOT` or
  `ONEAPI_ROOT`; source your oneAPI environment first (`source
  /opt/intel/oneapi/setvars.sh`) or export one of them.
- Eigen, fmt and lusol-cpp (a sparse LU factorization, built as a static
  library) are vendored as git submodules under `dep/`; nothing else is
  downloaded to build the library.
- Optional, OFF by default: `-DHVEN_WITH_SPRAL=ON` builds a second sparse solver
  into the library, from the submodules `dep/ssids-cpp` and `dep/metis-nd`; it
  needs a C compiler too. No solve uses it yet
  ([what it adds](build.md#a-second-sparse-solver-hven_with_spral)).

### Build and install

```sh
git clone --recurse-submodules <hven repository>
cd hven
cmake --preset linux-clang-release          # or: cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix <prefix>
```

The configure step prints which backend it found. The install puts
`libhven.a` and `libhven_lusol.a` (the vendored sparse LU, which `libhven.a`
links), the headers (hven's own, plus the vendored Eigen and fmt it needs) and
the CMake package files under `<prefix>/lib64/cmake/hven` (or
`lib/cmake/hven`, depending on your platform's `GNUInstallDirs`), and the license
notices under `<prefix>/share/hven/notices`. With `HVEN_WITH_SPRAL=ON` it also
puts `libhven_ssids.a` and `libhven_metis_nd.a` there. CMake users name none of
the archives; a hand-written link line puts `-lhven_lusol -lhven_ssids
-lhven_metis_nd` (without the switch, `-lhven_lusol` alone) after `-lhven` and
before the BLAS.

A build in tree also builds `examples/` and the test suite; pass
`-DHVEN_BUILD_TESTS=OFF` to skip the latter (the tests fetch Google Test over
the network at configure time; when hven is added with `add_subdirectory` the
test suite defaults to OFF). Developing hven itself: prefer a
Debug build, which keeps Eigen's runtime asserts on, and verify in Release.

### Use it from your CMake project

```cmake
cmake_minimum_required(VERSION 3.24)
project(app LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)

find_package(hven REQUIRED)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE hven::hven)
```

```sh
cmake -S . -B build -DCMAKE_PREFIX_PATH=<prefix>
```

`find_package(hven)` re-finds MKL (or Accelerate) for you, and `hven::hven`
carries everything a consumer must share with the library, including the
compile definitions below. Your source includes one header:

```cpp
#include <hven/hven.h>
```

Or add hven as a subdirectory (`add_subdirectory(hven)`) and link `hven::hven`
the same way.

### The alignment trap for hand-compiled consumers

hven's layout depends on `EIGEN_MAX_ALIGN_BYTES`, the alignment Eigen assumes
for its heap allocations and its fixed-size vectorized types. A mismatch
between the library and a consumer's translation unit is a heap corruption
across the archive boundary, not a diagnostic.

If you link `hven::hven`, the target exports the value the library was built
with and you do nothing. The trap is for consumers that **compile against the
installed headers without going through the target** (a hand-written compile
line, an IDE project, another build system). Such a compile line must pass the
same define the installed target carries:

```sh
c++ -std=c++20 -DEIGEN_MAX_ALIGN_BYTES=32 -I<prefix>/include main.cpp ...
```

The value is the one printed at configure time (`hven: EIGEN_MAX_ALIGN_BYTES
resolved to 32 ...`). You can also read it from the installed headers:
`<hven/core/build_config.h>` (included by `<hven/hven.h>`) defines
`hven::kBuiltEigenMaxAlignBytes`, the value the library was built with, and
`hven::eigen_alignment_matches()`, which compares it with your translation
unit's own `EIGEN_MAX_ALIGN_BYTES`. Put `HVEN_STATIC_ASSERT_EIGEN_ALIGNMENT();`
at namespace scope in a translation unit of yours and a mismatch becomes a
compile error instead of a heap corruption. The same value is recorded in
`hvenTargets.cmake` under `INTERFACE_COMPILE_DEFINITIONS`. The
other definitions in that list (`FMT_HEADER_ONLY`, `EIGEN_DONT_PARALLELIZE`, ...)
belong in a hand-written compile line for the same reason.

### Fast-math flags in your program

By default (`HVEN_FP_MODE=STRICT`) hven adds no fast-math flag of its own.
`-DHVEN_FP_MODE=SAFER_FAST` at hven's configure step compiles it with
`-ffast-math -fno-finite-math-only`; hven's expected test results are those of `STRICT`.

An installed hven is already compiled, so your program's flags do not change the library. With
`add_subdirectory` they can: hven inherits your `CMAKE_CXX_FLAGS` and directory options, and on Linux
and macOS `STRICT` does not switch a fast-math flag among them off. Only the few files that need strict
floating point stay strict. A fast-math flag in a directory option (`add_compile_options`) stops the
configure step, because the check of those files refuses it.

- Eigen's inline functions are compiled into both hven and your program, and the linker keeps one copy
  of each, so do not expect bit-for-bit reproducible results when your floating-point flags differ
  from hven's.
- With `add_subdirectory`, hven also inherits your `CMAKE_INTERPROCEDURAL_OPTIMIZATION`.

`-ffinite-math-only` (contained in `-ffast-math` and `/fp:fast`) is not supported in any translation
unit linked into the same program as hven, also not in one that does not include hven. Infinity is a
value of hven's interface (unbounded sides, absent counters, unset radii), and hven tests for NaN and
infinity with inline functions of Eigen, of which a linker keeps one copy for the whole program.
Compiling with `-ffast-math -fno-finite-math-only` is supported. This is about compiling only:
`-ffast-math` at the link is a separate matter, because it can switch on the flushing of subnormal
numbers for the whole process.

Your compiler builds hven's options, declared bounds and results from the headers, so the flags of
your program count here, not only those hven was built with. What can go wrong otherwise is item 37 of
[known-limitations.md](known-limitations.md).

### Threads

hven's MKL layer is the Intel-threaded one by default. `common.threads` sets the
backend thread count for one solver's factorizations. Its default is `0`: the
interior-point engine then chooses the smaller of `HVEN_DEFAULT_IPM_THREADS` (8)
and the physical cores the process may use, while the SQP engine leaves the
process's `MKL_NUM_THREADS` in charge. You can set any count. With MKL a sparse
factorization uses at most 6 threads, whatever the count:
[concurrency.md](concurrency.md#how-many-threads-a-factorization-uses) says why, and
what else the count reaches. On macOS set the environment variable
`VECLIB_MAXIMUM_THREADS` before the program starts: Accelerate's sparse
factorization takes its thread count from there. What `common.threads` reaches on
macOS, and the concurrency rules, are in [concurrency.md](concurrency.md).

### Check the install

`examples/` configures as its own project against an install tree, the way a
stranger would:

```sh
cmake -S examples -B ex-build -DCMAKE_PREFIX_PATH=<prefix>
cmake --build ex-build
ctest --test-dir ex-build
```

Each example prints `OK` and exits 0, or prints `FAILED` and exits 1.

## 2. Your first solve

The first example is Hock-Schittkowski problem 71:

```
min   x0*x3*(x0 + x1 + x2) + x2
s.t.  x0*x1*x2*x3            >= 25
      x0^2 + x1^2 + x2^2 + x3^2 = 40
      1 <= x <= 5
```

You state a problem once, by deriving from `hven::Nlp`, wrapping it in a
`hven::Problem`, and handing that to either engine. The shape is Ipopt's
`TNLP`: callbacks for values plus the sparsity of the Jacobian and the Hessian
as coordinate triplets.

```cpp
struct Hs071 : hven::Nlp {
    hven::NlpDimensions dimensions() const override {
        return {.n = 4, .m = 2,
                .jacobian_nonzeros = hven::dense_jacobian_nonzeros(2, 4),
                .hessian_nonzeros  = hven::dense_lower_hessian_nonzeros(4)};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(1.0);
        xu.setConstant(5.0);
        gl << 25.0, 40.0;                 // row 0: product >= 25 ; row 1: sum of squares == 40
        gu << hven::kInfinity, 40.0;
    }
    double eval_f(hven::ConstVecRef x) const override { /* ... */ }
    // eval_grad_f, eval_g, jacobian_structure, eval_jacobian,
    // hessian_structure, eval_hessian: see examples/01_hs071_both_engines.cpp
};
```

Things to know before reading the full file:

- **Rows.** All constraint rows live in one `g`, with `bounds()` giving each
  row's lower and upper bound. An equality row has equal bounds. A one-sided
  row has an infinite side. A bound with magnitude at or beyond
  `common.infinite_bound` (default 1e20) is absent; write `hven::kInfinity`.
- **Hessian.** Provide the **lower triangle** of the Lagrangian Hessian
  `obj_factor * grad2 f + sum lambda_i * grad2 g_i`, as triplets. The
  `dense_*` helpers produce a fully dense pattern for small problems.
  `has_hessian()` returning `false` is legal only for the quasi-Newton SQP
  (section 7 and `examples/07_sqp_quasi_newton.cpp`).
- **Everything is re-read every solve.** `dimensions()` and `bounds()` are
  queried at each `solve`, so you may change a parameter of your `Nlp` between
  solves (section 6). The dimensions, the sparsity structures and each row's
  kind (equality, one-sided, range, free) must not change.
- **`Vec{3}` is uninitialized.** For a vector holding the two values a and b,
  write `Vec{{a, b}}`.

Now solve it, on either engine:

```cpp
hven::Problem problem(std::make_shared<Hs071>());
const hven::Vec x0{{1.0, 5.0, 5.0, 1.0}};

hven::IpmSolver ipm;
hven::IpmResult r = ipm.solve(problem, x0);

hven::SqpSolver sqp;
hven::SqpResult s = sqp.solve(problem, x0);
```

`examples/01_hs071_both_engines.cpp` is this program in full; it runs both and
checks the known optimum f* = 17.0140173:

```
IpmSolver    status=optimal   iterations=  9  f=17.0140175  x=(1.0000, 4.7430, 3.8212, 1.3794)  lambda=(-0.5523, 0.1615)  OK
SqpSolver    status=optimal   iterations=  5  f=17.0140173  x=(1.0000, 4.7430, 3.8211, 1.3794)  lambda=(-0.5523, 0.1615)  OK
```

What came back, for either engine (`IpmResult` and `SqpResult` both derive from
`SolveResult`):

| field | meaning |
| --- | --- |
| `status` | `SolveStatus`: `kOptimal`, `kAcceptable`, `kIterationLimit`, `kInfeasible`, `kStalled`, `kDiverging`, `kNumericalError`, `kInterrupted`, `kWorkLimit`, `kTimeLimit`. Always test it; a solve that did not finish still returns a point |
| `message` | one line saying why the solve stopped |
| `x`, `f` | the point and its objective |
| `lambda`, `g` | one entry per row of your `Nlp`, in your order. Sign convention: Ipopt's, `L = f + lambda' g` |
| `z` | bound multipliers, one per variable |
| `stationarity`, `feasibility`, `complementarity` | the three measures at the returned point, in your problem's units |
| `iterations`, `work` | the iteration count; evaluation and factorization counts (`work.factorizations`) |
| `stop_reason` | why a stop that is not a convergence happened (`kNone` when the status already names the cause) |
| `warm_start` | the value to hand to the next solve (section 6) |

Both engines are **silent by default**. The next section turns the console on.

## 3. Turning the console on

One option line does it. Verbosity is a rung ladder, and each rung prints what
the one below prints:

| `common.verbosity` | prints |
| --- | --- |
| `kSilent` (default) | nothing |
| `kWarnings` | warnings, and the footer's `exit` line |
| `kSummary` | adds the four-line header, the interior-point phase lines (multi-phase solves only) and the full footer |
| `kIterations` | adds the column header, one row per iteration (restoration rows included) and notices |
| `kDetail` | adds one condensed line per QP-tier event on the SQP, and the interior-point KKT-analysis and phase-exit lines |

```cpp
hven::IpmOptions options;
options.common.verbosity = hven::Verbosity::kIterations;
hven::IpmSolver ipm(options);                 // validate() runs here: a bad value throws now
hven::IpmResult r = ipm.solve(problem, x0);
```

The same field exists on `SqpOptions`. Note the defaults differ: `common.verbosity` is `kSilent`, but a `ConsoleTraceSink` you build by hand defaults its `Format::verbosity` to `kIterations`. The options structs are plain
aggregates; every field, with its default and range, is in
[options-reference.md](options-reference.md), and
`hven::dump_options(options, std::cout)` prints the values in force.

## 4. Reading the human trace

This is the interior-point engine on HS071 at `kIterations`. It is real
output (clang, Release, `MKL_NUM_THREADS=1`), reproduced by
the program above plus the verbosity line:

```
hven 0.2.4 -- interior-point engine
problem    variables 4 (boxed 4) · constraints 2 (equality 1, lower 1) · absent bounds 0
engine     KKT dim 7, nnz 22 · inertia classic · restoration l1_nested · phases 1
tolerances optimality 1e-06 · feasibility 1e-06 · max iterations 1000
      - solver initialized (1.8 ms)
 iter t      objective stat_scl feas_scl comp_scl     step  lgmu alpha_pr alpha_du ls lg(rg) codes
    0 B  1.6007993e+01 1.38e+01 1.19e+01 4.00e+00        -  -1.0        -        -  -      -
    1 B  1.6923292e+01 9.75e+01 8.04e-01 3.84e+00 6.24e-01  -1.0 1.00e+00 9.36e-03  0      -
    2 B  1.7468112e+01 1.80e+00 1.72e-02 1.70e-01 7.44e-02  -1.0 1.00e+00 1.00e+00  0      -
    3 B  1.7005574e+01 1.97e-01 2.99e-01 1.05e-01 2.80e-01  -1.0 1.00e+00 1.00e+00  0      -
    4 B  1.7010695e+01 2.09e-02 6.30e-02 3.14e-02 1.59e-01  -1.7 1.00e+00 1.00e+00  0      -
    5 B  1.7015612e+01 1.92e-03 8.05e-03 4.47e-03 3.19e-02  -2.5 1.00e+00 1.00e+00  0      -
    6 B  1.7014183e+01 8.86e-05 3.43e-04 2.21e-04 5.44e-03  -3.8 1.00e+00 1.00e+00  0      -
    7 B  1.7014020e+01 2.85e-07 1.27e-06 2.08e-06 3.29e-04  -5.7 1.00e+00 1.00e+00  0      -
    8 B  1.7014017e+01 2.51e-11 9.87e-11 9.09e-08 2.82e-06  -7.0 1.00e+00 1.00e+00  0      -
exit        Optimal (none) -- converged: optimality and feasibility tolerances met
iterations  9 · restoration entries 0 · factorizations 9
objective   1.70140175e+01
diagnostics stationarity 2.5e-11 · feasibility 1.7e-11 · complementarity 9.1e-08   (declared)
counters    soc 0 · watchdog 0 · inertia corrections 0
time        0.002 s (informational)
```

The four header lines say what the solver was asked to do before it did it:

| line | read it for |
| --- | --- |
| `hven 0.2.4 -- interior-point engine` | the version and the engine |
| `problem` | the census of the problem it saw: variables and how they are bounded (`boxed 4` = four variables with both bounds), constraint rows by kind (`equality 1, lower 1` = one equality row and one lower-bounded row), and `absent bounds 0` = how many declared bounds it read as infinite. A row count that disagrees with what you meant is the first thing to check |
| `engine` | the engine's own settings: the KKT matrix size (`KKT dim 7, nnz 22`), the inertia and restoration modes, the phase count |
| `tolerances` | the tolerances the convergence test uses and the iteration cap |

The `- solver initialized` line is a notice (`-` marks a notice, `!` a
warning). Its time is informational.

### The rows

Each row is one iterate. The columns that matter to every solve are the same on
both engines:

| column | meaning |
| --- | --- |
| `iter` | iteration index (the interior-point engine restarts it at 0 in each phase) |
| `t` | which tier produced the step that reached the point: `B` barrier, `R` restoration (SQP: `K` active-set kernel, `W` walk, `I` IPQP, `S` SSN, `E` elastic, `R` restoration; on the first row, the configured tier) |
| `objective` | the objective at this point, in your units |
| `stat_scl` | stationarity: the size of the Lagrangian gradient, **in the scaled problem the solver works in**. Compared with `optimality_tol` |
| `feas_scl` | feasibility: the largest constraint violation, scaled (SQP: or bound violation). Compared with `feasibility_tol` |
| `comp_scl` | complementarity: the largest `s_i * lambda_i` product, scaled. Compared with the complementarity tolerance (default `optimality_tol`) |
| `step` | interior point: the size of the step that **reached** this point, `max_i |x_i - x_i(previous row)|` (`-` on the first row: nothing reached it). SQP: the same, `max_i |x_i - x_i(previous row)|` -- `0.00e+00` on the row after a rejected step, which stays at the same point (`-` on the first row) |

`stat_scl`, `feas_scl` and `comp_scl` are exactly the numbers the convergence
test compares with the tolerances, so you can see why a solve is still going: a
row whose three numbers are not all under their tolerances is not finished. The
interior-point engine tests one more number, which has no column: how far the
point is outside the variable bounds you declared, also against
`feasibility_tol` (`feasibility` in the result includes it). With an
`objective_scale` other than 1 it also tests the measures in your units, against
fixed bounds: stationarity 1, constraint violation 1e-4, complementarity 1e-4. The
`_scl` suffix says they are in the solver's own scaled units; on an unscaled
solve (the HS071 case) those are your units. When scaling is on, the same
measures in your units are the `*_caller` keys of the machine trace and the
`diagnostics` line of the footer.

**What `optimal` promises.** `optimality_tol` and `feasibility_tol` are tested
in the units the solver works in, so on an unscaled solve an `optimal` result
has stationarity and complementarity under `optimality_tol` and feasibility
under `feasibility_tol` in your units. When the SQP engine scales the problem
(`result.scaling` says whether it did: `row_scaling`, or `column_scaling`
finding the start Jacobian's columns badly scaled), the tolerances hold in the
scaled units, and two guards are added in yours: feasibility (rows and bounds)
under `feasibility_tol`, and stationarity and complementarity under
`optimality_tol`. A point the scaled test accepts and this one refuses
gets its multipliers re-estimated at the same point first; if that does not
satisfy it, the solve iterates on and, when the refusals stop making progress,
ends `stalled` (stop reason `caller_stationarity_stalled`; `acceptable` when
every component passes at `acceptable_stationarity_tol`). The result's `stationarity`, `feasibility` and
`complementarity` fields are always measured in your units at the point and
multipliers returned, so they are the numbers to check against your own
requirement (all three carry the rounding of the terms summed:
[options reference](options-reference.md#what-optimality_tol-and-feasibility_tol-test-and-what-optimal-guarantees));
on an `optimal` exit they are always finite. The SQP engine's `convergence` is in your units too, but without
column scaling it describes the inequality multipliers before the negative ones
were set to zero. The interior-point
engine scales the problem only under the experimental `ipm.gradient_scaling` and
by an `objective_scale` other than 1; there an `optimal` also needs, as in Ipopt,
the stationarity in your units under 1, the constraint violation under 1e-4 and
the complementarity under 1e-4. Those bounds are fixed, not your tolerances, so
these measures in your units can exceed `optimality_tol` and `feasibility_tol`
(the feasibility only under `ipm.gradient_scaling`).
The full statement is in [options-reference.md](options-reference.md), under the
common options.

Reading the HS071 rows: the objective is at 17.014 by iteration 6; the real
work is the three measures falling together, from 14, 12 and 4 at the
start to under 1e-7 at the end, while the barrier parameter steps down from
0.1 (`lgmu` -1.0) each time its barrier problem is solved. Every interior-point step column describes the step that
REACHED the row's point, as IPOPT's do, so row 0 prints `-` there. `lgmu`
(interior-point only) is log10 of the barrier parameter the point was evaluated
under. `alpha_pr` and `alpha_du` are the primal and dual step lengths taken; a
row with `alpha_pr` near 1 was reached by essentially the full Newton step. `ls` counts line-search backtracks, and
`lg(rg)` is log10 of the regularization added to the KKT matrix (`-` when none
was needed). The one-letter `codes` column flags what happened on that row
(second-order correction `s`, watchdog armed `w`, rollback `r`, inertia fix `i`,
evaluation error `x`, reject `m`); a clean solve prints none.

Every code, every SQP-only column and the verdict letters are in
[trace-schema-v1.md](trace-schema-v1.md) section 8.1.

### The SQP engine on the same problem

```
hven 0.2.4 -- SQP engine
problem    variables 4 (boxed 4) · constraints 2 (equality 1, lower 1) · absent bounds 0
engine     QP active-set kernel · Hessian exact · row scaling off · column scaling auto
tolerances optimality 1e-06 · feasibility 1e-06 · max iterations 1000
 iter t      objective stat_scl feas_scl comp_scl     step   radius    h(l1) qp_it qp_fa v codes
    0 K  1.6000000e+01 2.00e+00 1.20e+01 0.00e+00        - 1.00e+00 1.20e+01     -    - -
    1 K  1.6500000e+01 2.80e+00 1.25e+00 0.00e+00 1.00e+00 2.00e+00 2.38e+00     5    2 H b
    2 K  1.6179839e+01 4.10e-01 1.46e+00 0.00e+00 2.94e-01 2.00e+00 1.68e+00     5    2 H
    3 K  1.7003778e+01 1.79e-02 2.18e-02 0.00e+00 9.98e-02 2.00e+00 3.41e-02     3    1 H
    4 K  1.7013955e+01 5.85e-05 9.21e-05 0.00e+00 7.55e-03 2.00e+00 1.65e-04     3    1 H
    5 K  1.7014017e+01 9.71e-10 3.83e-09 0.00e+00 4.39e-05 2.00e+00 6.39e-09     3    1 H
exit        Optimal (none) -- converged: optimality and feasibility tolerances met; second order passed a test in double precision, not proved
iterations  5 · restoration entries 0 · factorizations 9
objective   1.70140173e+01
diagnostics stationarity 9.7e-10 · feasibility 3.8e-09 · complementarity 1.4e-09   (declared)
counters    soc 0 · elastic 0 · qp minors 23 · start level cold · scaling off
time        0.002 s (informational)
```

The SQP's rows have different step columns: `radius` is the trust region,
`h(l1)` the L1 constraint violation the globalization works on (not the same
quantity as `feas_scl`), `qp_it` and `qp_fa` the QP minor iterations and
factorizations spent on the subproblem whose step reached that row, and `v`
the verdict on that step: `F` accepted as an objective step, `H` accepted as a
feasibility step, `J` rejected (the row then repeats the previous point at a
smaller radius), `Q` restoration (the row is the point the restoration phase
handed back). Row 0 prints `-` in those columns: no step reached it. The `b` in
`codes` on row 1 is a trust-region bound that limited the first step. Row 0's `comp_scl` is exactly zero because the multipliers start
at zero. The end of the `exit` line is the check that the kernel makes of an optimal end with exact
second derivatives ([statuses.md](statuses.md)).

## 5. The solve summary

Both traces end with the footer. It is the part you read after every solve:

```
exit        Optimal (none) -- converged: optimality and feasibility tolerances met
iterations  9 · restoration entries 0 · factorizations 9
objective   1.70140175e+01
diagnostics stationarity 2.5e-11 · feasibility 1.7e-11 · complementarity 9.1e-08   (declared)
counters    soc 0 · watchdog 0 · inertia corrections 0
time        0.002 s (informational)
```

| line | meaning |
| --- | --- |
| `exit` | `<Status> (<stop reason>) -- <message>`. The status is `SolveStatus`; the parenthesis is `StopReason`, `none` whenever the status already names the cause (an optimal solve, an iteration limit); the text is `result.message` |
| `iterations` | iterations taken, restoration entries (a retreat to recover feasibility), and KKT factorizations, the unit of cost this project counts |
| `objective` | the final objective |
| `diagnostics` | the three measures at the returned point **in your units** (`declared`), as `result.stationarity`, `result.feasibility`, `result.complementarity`. On a scaled solve these differ from the last row's `_scl` columns |
| `counters` | engine counters. IPM: second-order corrections, watchdog activations, inertia corrections. SQP: second-order corrections, elastic-mode entries, QP minor iterations, the warm-start level actually used, and which scaling was on |
| `time` | wall-clock seconds. Informational only; do not compare it between runs |

Wall-clock is deliberately the least important line. Counts of factorizations
and evaluations are what this project asserts and compares.

When a solve does not finish, the `exit` line is where to look, and
`kWarnings` is enough to get it. An iteration-limited run:

```
exit        Max iter (none) -- iteration limit reached (max_iterations = 3)
status max_iter | iteration limit reached (max_iterations = 3)
```

(`SolveStatus::kIterationLimit` prints as `max_iter` / `Max iter`: a frozen spelling.) The first line is what `kWarnings` prints (both engines print the same
line here). The second is the program's own `to_string(result.status)` and
`result.message`. The status is `SolveStatus::kIterationLimit`: the enumerator
was renamed in the 0.2.0 break, and the strings (`Max iter` on the console,
`max_iter` from `to_string`) were not. The table of statuses, and what to try next, is in
[guides/choosing-a-solver.md](guides/choosing-a-solver.md) section 5.

### Keeping a machine-readable trace

The console is one sink. The other is JSON lines, one record per event, for
tools:

```cpp
std::ostringstream out;                    // or any std::ostream you keep alive
hven::JsonLinesTraceSink sink(out);
ipm.attach_trace(&sink);                   // borrowed: you own the sink and its stream
ipm.solve(problem, x0);
sink.flush();
```

`examples/08_results_trace_options.cpp` does exactly this and tallies the
records by event. The schema is [trace-schema-v1.md](trace-schema-v1.md); a
sink is attached for one solve at a time on one thread. To write your own
(draw a plot, feed a GUI), derive from `hven::TraceSink`: every event handler
has a no-op default, so you override only the events you read.

## 6. Warm starts

Every solve returns `result.warm_start`, a value that holds the primal and dual
point and the structural identity of the problem it was taken under. Hand it to
the next solve as the third argument:

```cpp
hven::WarmStart warm;                                  // empty: means "no warm start"
for (double p : {0.2, 0.4, 0.6, 0.8, 1.0}) {
    disc->p = p;                                       // change the Nlp in place
    const hven::SolveResult r = ipm.solve(problem, x0, warm);
    warm = r.warm_start;                               // the next solve starts from here
}
```

`examples/05_warm_continuation.cpp` is this loop, run cold and warm on both
engines along a parameter that crosses a constraint switching on:

```
IPM    cold : 7 7 8 7 8   total=37  OK
IPM    warm : 7 6 8 6 6   total=33  OK
SQP    cold : 1 1 4 5 6   total=17  OK
SQP    warm : 1 1 3 3 3   total=11  OK
```

(Each number is one solve's iteration count along the sweep. The warm sweeps
cost fewer iterations in total on both engines, and the example asserts that.)

Rules worth knowing:

- The `Nlp` may change between solves in value: parameters, bounds. It may
  **not** change in structure: dimensions, sparsity patterns, row kinds. A
  warm start taken before such a change is refused as an identity mismatch.
- `common.start_level` caps how much of an offered warm start a solve trusts
  (`kCold`, `kSeeded`, `kWarm`, `kHot`; default `kWarm`). On the SQP, a
  `WarmStart` (a result's `warm_start`, or `WarmStart::seed`) reaches at most
  `kSeeded`; `kWarm` and `kHot` are reachable only through the SQP-only native
  route (`SqpWarmStart`, below). The interior-point engine takes the whole
  value at `kWarm` and has no separate `kHot`. It is a ceiling,
  never a floor.
- A warm start from the interior-point engine is accepted by the SQP. The common use is a
  loose interior-point solve handed to a tight SQP solve, which
  `examples/06_ipm_to_sqp_polish.cpp` runs three ways:

```
IPM rough          status=optimal  iterations= 7  f=17.0141825244 (tol 1e-3)
SQP polish staged  status=optimal  iterations= 2  f=17.0140172892  stationarity=1.2e-14  start level=Seeded
SQP polish payload status=optimal  iterations= 2  f=17.0140172892  stationarity=1.2e-14  start level=Seeded
SQP cold           status=optimal  iterations= 6  f=17.0140172892  stationarity=1.8e-15  start level=Cold
```

  The staged route (`to_sqp_warm_start(warm, problem)`) lets you inspect the
  crossover's active set before solving from it; the direct route passes the
  `WarmStart` itself. Both reached the same answer in two iterations here, against
  six cold. That is one problem; measure on yours.
- To start from your own point and multipliers, build a warm start with
  `hven::WarmStart::seed(problem, x, lambda, z)`, with `lambda` in your row
  space. An empty `x` seeds multipliers only.
- The SQP's own state can be reused with `SqpResult::sqp_warm_start`
  (`SqpWarmStart`, opaque), through the labelled SQP-only overload of `solve`.
  Use it for continuation on a fixed structure; the `WarmStart` is the portable
  currency.

## 7. Callbacks, early stop and stopping from another thread

Both engines accept one iteration callback. It sees every iterate and returns
whether to go on. This is the hook for a progress display, a plot, a user
stopping criterion or a GUI.

```cpp
hven::SqpSolver sqp;
sqp.set_iteration_callback(
    [](const hven::IterationEvent &e) {
        std::printf("  iter %lld  f=%.6f\n", static_cast<long long>(e.iteration), e.f);
        return hven::CallbackAction::kContinue;
    },
    hven::IterationPayload::kVectors | hven::IterationPayload::kDiagnostics);
hven::SqpResult r = sqp.solve(problem, x0);
```

- **The payload mask** says what the callback reads, so the engine prepares
  nothing else. Scalars (`iteration`, `f`) are always delivered, so `kScalars` is the value 0: "scalars only", not a bit you can test. `kVectors` adds
  `x`, `lambda`, `z`; `kDiagnostics` adds the three measures in your units;
  `kConstraints` adds `g` and `row_violation`; `kBoundMultipliers` adds
  `z_lower` and `z_upper`; `kAll` is all of them. The default is
  `kVectors | kDiagnostics`; a field you did not ask for arrives empty or NaN.
- **The engine block.** `e.sqp` (SQP) or `e.ipm` (interior point) carries what
  the step did: the SQP's trust radius, subproblem status and step verdict; the
  interior-point barrier parameter, step lengths, line-search trials and
  regularization. It is delivered under every payload mask, and it is the same
  type (`SqpIterationInfo`, `IpmIterationInfo`) that the rows of
  `result.history` carry, so a live display and a post-solve table read one
  shape. A member the engine did not measure is empty (`std::optional`), never a
  sentinel: the SQP's last row has no subproblem and so no `verdict`. On the
  interior-point engine every carrier -- the event, the history row, the trace
  line, `best_iterate`, the console -- is ONE record: the state at x_k plus the
  step that *reached* x_k (`step_norm` is `|x_k - x_(k-1)|` in the max norm), so
  a phase's first event has no `step_norm` and no `alpha_primal`, and stopping
  at event k returns x_k having seen how it was reached. The history rows also carry a
  `diagnostics` block, which may change at any breaking release without a deprecation
  period, never in a patch release (`docs/trace-schema-v1.md` section 6.1).
- **The event's vectors are borrowed** for the duration of the call.
  `hven::snapshot(event)` returns an owning `IterationSnapshot` to keep or to
  hand to another thread.
- **`CallbackScope`** (the third argument): `kTopLevel`, the default, delivers
  your own iterations; `kIncludeRestoration` also delivers the SQP's restoration
  sub-solve rows.
- **Stopping.** Return `CallbackAction::kStop` and the solve ends
  `kInterrupted` with `stop_reason == kCallbackStop`, and the result holds the
  event's own point. `kStopReturnBest` asks for the best iterate seen so far
  instead (`result.returned_best_iterate` says so).
- **Stopping from another thread**, such as a GUI's stop button: make a
  `hven::StopSource`, pass its token in the budget, and call
  `request_stop()` from any thread. The solve ends at its next iteration
  boundary, `kInterrupted` with `kStopRequested`.

  ```cpp
  hven::StopSource stop;
  std::thread button([&] { /* ... */ stop.request_stop(); });
  hven::SqpResult r = sqp.solve(problem, x0, hven::SolveBudget{.stop = stop.token()});
  ```

  A `StopSource` is per solve: there is no reset.
- **Exceptions.** A callback may throw; the exception propagates out of
  `solve()`. After a throw (or any exception that is not an evaluation failure),
  `solver.last_result()` holds the partial result of the solve it interrupted.

`examples/09_callbacks_and_stop.cpp` runs all of this on the same problem and
asserts each outcome. Its output:

```
live feed (SqpSolver)
  iter  0  f=+24.200000  x=(-1.2000, +1.0000)  lambda=(+0.0000)  violation=1.4e+00  radius=1.0e+00  step=-
  iter  1  f=+6.180518  x=(-0.8969, +0.6437)  lambda=(+6.8823)  violation=2.2e-01  radius=1.0e+00  step=AcceptF
  iter  2  f=+3.248943  x=(-0.7950, +0.6157)  lambda=(+1.2312)  violation=1.1e-02  radius=1.0e+00  step=AcceptF
  iter  3  f=+2.674601  x=(-0.5821, +0.2975)  lambda=(+0.0000)  violation=0.0e+00  radius=1.0e+00  step=AcceptF
  iter  4  f=+2.077266  x=(-0.4117, +0.1404)  lambda=(+0.0000)  violation=0.0e+00  radius=1.0e+00  step=AcceptF
  iter  5  f=+1.635066  x=(-0.2045, -0.0011)  lambda=(+0.0000)  violation=0.0e+00  radius=1.0e+00  step=AcceptF
  iter  6  f=+1.188770  x=(-0.0788, -0.0096)  lambda=(+0.0000)  violation=0.0e+00  radius=1.0e+00  step=AcceptF
  iter  7  f=+1.125048  x=(+0.1807, -0.0347)  lambda=(+0.0000)  violation=0.0e+00  radius=1.0e+00  step=AcceptF
  iter  8  f=+0.582687  x=(+0.2373, +0.0531)  lambda=(+0.0000)  violation=0.0e+00  radius=1.0e+00  step=AcceptF
  iter  9  f=+0.582687  x=(+0.2373, +0.0531)  lambda=(+0.0000)  violation=0.0e+00  radius=5.0e-01  step=Reject
  iter 10  f=+0.582687  x=(+0.2373, +0.0531)  lambda=(+0.0000)  violation=0.0e+00  radius=2.5e-01  step=Reject
  iter 11  f=+0.582687  x=(+0.2373, +0.0531)  lambda=(+0.0000)  violation=0.0e+00  radius=1.2e-01  step=Reject
  iter 12  f=+0.431033  x=(+0.3623, +0.1157)  lambda=(+0.0000)  violation=0.0e+00  radius=2.5e-01  step=AcceptF
  iter 13  f=+0.290473  x=(+0.5169, +0.2433)  lambda=(+0.0000)  violation=0.0e+00  radius=2.5e-01  step=AcceptF
  iter 14  f=+0.164477  x=(+0.6005, +0.3536)  lambda=(+0.0000)  violation=0.0e+00  radius=2.5e-01  step=AcceptF
  iter 15  f=+0.131330  x=(+0.7671, +0.5607)  lambda=(+0.0000)  violation=0.0e+00  radius=2.5e-01  step=AcceptF
  iter 16  f=+0.045208  x=(+0.7875, +0.6194)  lambda=(+0.0611)  violation=3.9e-03  radius=2.5e-01  step=AcceptF
  iter 17  f=+0.045674  x=(+0.7864, +0.6177)  lambda=(+0.1214)  violation=4.2e-06  radius=2.5e-01  step=AcceptH
  iter 18  f=+0.045675  x=(+0.7864, +0.6177)  lambda=(+0.1215)  violation=4.3e-12  radius=2.5e-01  step=AcceptH
  -> optimal, f=0.0456748
live feed (IpmSolver), first and last rows
  iter  0  mu=1.0e-01  alpha=-  step=-
  ...
  iter 20  mu=9.1e-08  alpha=1.00  step=6.5e-06
  -> optimal, f=0.0456749
early stop (IpmSolver): quit once f <= 0.1 and the violation is below 1e-2
  -> interrupted (callback_stop) at iteration 14 of 21, f=0.065182, x=(+0.7448, +0.5540)
early stop (SqpSolver): kStopReturnBest after 3 iterations
  -> interrupted, returned_best_iterate=yes, f=2.674601
external stop (SqpSolver): a worker thread plays the GUI's stop button
  -> interrupted (stop_requested) after 3 iterations, x=(-0.7950, +0.6157)
```

## 8. When the model cannot evaluate

If your `eval_f`, `eval_g` or a derivative cannot produce a value at a trial
point, throw `hven::EvaluationError` (or return a non-finite value): both engines
treat the trial as rejected and back off. A throw at the **start** point
propagates. Any other exception type propagates unchanged, from either engine, so
a model that throws `std::runtime_error` for "cannot evaluate here" aborts the
solve; throw `EvaluationError` instead.

Argument validation (a wrong-length start point, a refused option) throws
`std::invalid_argument` with a message naming the problem, for example:

```
hven interior-point solver: initial guess has 3 elements, expected 4 primal variables
```

## 9. Limits and budgets

| to limit | set | status when hit |
| --- | --- | --- |
| iterations | `common.max_iterations` (IPM: per phase; SQP: subproblems solved) | `kIterationLimit` |
| factorizations (deterministic) | `common.max_factorizations` (unset = none) | `kWorkLimit` |
| wall-clock | `common.time_limit_seconds` (unset = none; not reproducible) | `kTimeLimit` |

A per-call `SolveBudget{.max_iterations = ...}` can tighten the option's cap for
one solve, never raise it. Prefer the factorization limit when you need a bound
that is the same on every run.

## 10. If your model has no second derivatives

A problem that cannot supply `eval_hessian` declares `has_hessian() == false`
and no Hessian structure, and is solved by the SQP in its quasi-Newton mode:

```cpp
hven::SqpOptions options;
options.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
hven::SqpSolver sqp(options);
```

The interior-point engine refuses such a problem by name.
`examples/07_sqp_quasi_newton.cpp` and `examples/10_first_derivatives_only.cpp`
(the latter configured as [guides/snopt-like-configuration.md](guides/snopt-like-configuration.md)
describes) are the references, and
[guides/choosing-a-solver.md](guides/choosing-a-solver.md) section 3 says what to
expect from the mode.

## 11. Where next

| you want | read |
| --- | --- |
| to choose between the engines | [guides/choosing-a-solver.md](guides/choosing-a-solver.md) |
| every option | [options-reference.md](options-reference.md) |
| every trace record and column | [trace-schema-v1.md](trace-schema-v1.md) |
| to build a problem out of small pieces | `examples/04_partitioned_chain.cpp`, [assembly-protocol.md](assembly-protocol.md) |
| to run solvers on several threads | [concurrency.md](concurrency.md) |
| to move code written against an older hven | [migration-0.2.md](migration-0.2.md) and `CHANGELOG.md` |

# The concurrency contract

hven provides **thread-safe solves**. It does not provide a parallel-solve
facility, and it will not grow one: handing N problems to N worker threads and
collecting the results is orchestration, and orchestration belongs to the
consumer. That is the maintainers' decision of 2026-09-11
(`docs/notes/2026-08-m6-ledger.md:4421-4431`), which also deleted
`jet.h` — the header that used to carry a map of that shape —
and made this page and its one pin the statement of the terms (a
SECOND pin, for the fan-out shape exception 1 describes, was added later).
`jet.h` stays deleted.

This page is the contract. Everything on it is verified against the tree, and
where the decision's own wording and the tree disagree the tree is what is written
here, with the disagreement named.

## What a consumer may do

**N solver instances, one per thread, each solving its own `Problem`, each with
`common.threads = 1`.** Both engines: `hven::IpmSolver` and
`hven::SqpSolver`. The results are the results of the same solves run
serially — counters and statuses identically, floating-point measures to within
last-digit drift (see "How identical" below). On macOS also set
`VECLIB_MAXIMUM_THREADS=1` before the program starts (exception 3 below).

```cpp
// One instance, one Problem, one thread. Nothing is shared but the Nlp.
hven::IpmOptions opts;
opts.common.threads = 1;
hven::IpmSolver solver(opts);
hven::Problem problem(nlp);           // std::shared_ptr<hven::Nlp>
const hven::IpmResult r = solver.solve(problem, x0);
```

A solver object belongs to one thread at a time: calling `set_options()` on it
while another thread solves on it is a data race, which the re-entrancy refusal
does not detect.

**The `Problem` rules** (`include/hven/model/problem.h`, M8 AP-2 B2):

- One `Problem` serves one solve at a time, on one thread. It holds each engine's
  transcription of the problem and the per-iterate caches every solve clears and
  refills, so two concurrent solves on one `Problem` race each other — whichever
  engines they are.
- N concurrent solves need N `Problem`s and N solvers.
- Several `Problem`s may share one `Nlp` (`include/hven/model/nlp.h`), and then may
  solve concurrently, only if the `Nlp`'s `const` members are safe to call
  concurrently. hven calls only `const` members of an `Nlp`; it does not lock
  around them.
- Two engines may alternate on one `Problem`, sequentially. An `IpmSolver` that did
  not lay the current interior-point analysis re-analyses on its next solve —
  another `IpmSolver`, or a bound change on an `Nlp` problem, displaces it — and the
  re-analysis is counted (`IpmResult::counters.symbolic_analyses`), as the program-level
  owner id (`analyzed_owner_id`) has always made it.

With MKL, `common.threads = 1` is the whole of the thread setting a worker needs. It
applies a **thread-local** MKL override at backend-call scope and undoes it on
every exit, so an instance pinned to one backend thread does not reach out and
re-point any other MKL user in the process — see "`MklThreadScope`" below. For
the interior-point engine, `hven::worker_options(base)`
(`include/hven/ipm/ipm_options.h`) is the named preset that
writes exactly `common.threads = 1` and `common.verbosity = Verbosity::kSilent`
and nothing else; it is the replacement for the retired `NLPSolver::jet_initialize()`.

**The evidence** is `Concurrency.NInstancesOnNThreadsMatchSerial`
(`tests/solver/test_concurrency.cpp`): four instances on four `std::thread`s —
two `SqpSolver` cells, two `IpmSolver` cells, each over its own problem, every
options value at `common.threads = 1` — against the same four solves run
serially first in the same process.

**Stopping a solve from another thread** (M8 AP-5 G1). Hand the solve a
`StopToken` through `SolveBudget::stop` (`include/hven/core/stop.h`) and call
`StopSource::request_stop()` from any thread — a GUI thread included — with no
callback attached and no lock. It is one release store to a lock-free atomic
flag the solver only reads; the solve ends at its next iteration boundary with
`kInterrupted` and `StopReason::kStopRequested`. The token is per call, so N
concurrent solves take N independent sources; a source whose stop was already
requested stops the next solve it is handed to at that solve's first boundary
("a token is per solve"). A request made while feasibility restoration is
running ends the solve at the point restoration was entered from, on both
engines (the SQP forwards the token into its restoration sub-solve). The
evidence is
`StopTokenSolve.T2ACrossThreadStopReturnsTheLastDeliveredEventsPoint` and
`StopTokenSolve.T10OneOfNConcurrentSolvesStopsAndTheOthersMatchSerial`
(`tests/solver/test_stop_token.cpp`), with a local ThreadSanitizer run of the
cross-thread case recorded in `docs/notes/data/2026-11-m8-ap5-g1/`.

## What a consumer may NOT do

- **Share one solver instance across threads.** A solver owns a live backend
  session and mutable workspace. One instance per thread.
- **Solve one `Problem` concurrently**, on one engine or two. See "The `Problem`
  rules" above.
- **Call one instance's `solve()` concurrently with itself**, from any thread,
  including re-entering it from an iteration callback. The per-component notes
  say the same thing one layer down: `include/hven/linear/symmetric_factor.h:238-240`
  ("solves are not internally synchronized … concurrent solves across co-owners
  must be serialized by the caller"), `include/hven/detail/qp/walk/walk_engine.h:122-128`
  (two different engines sharing one `BorderState` is undefined **concurrently**
  and safe **sequentially**), `include/hven/detail/model/nlp_model_assembly.h:76-78`.
- **Share one `Ledger` or one `TraceSink` between concurrently-solving
  instances.** Both are attached by raw pointer to caller-owned objects
  (`IpmSolver::attach_ledger`/`attach_trace`, `SqpSolver`'s same pair) and
  neither is synchronized: `Ledger::record` is a bare `push_back`
  (`include/hven/core/ledger.h:212-218`) and `JsonLinesTraceSink` says so itself
  — "one sink serves one solve at a time on one thread"
  (`include/hven/trace/json_lines_trace_sink.h`, the class comment). One ledger and one sink per
  instance; merge afterwards.
- **Expect a parallel-solve facility.** There is none, by design. No API here
  starts a thread, takes a thread count for solves-in-flight, or collects
  results from a fan-out.

## How identical: the pin's terms, and what it found

The decision's word is "bit-identical". The pin asserts the form that is
defensible everywhere and **records** the literal form as a finding, because the
two are not the same claim:

- **Counters and statuses: EXACT.** No floating-point arithmetic produces them,
  so a single-bit move in one is a real regression and is refused.
- **Floating-point measures: the 1e-5 relative gate with a 1e-13 absolute
  floor**, the rule `tests/bench/test_corpus_cells.cpp:908-944` states and `:3618`
  floors. MKL's kernels are address-sensitive — the property CNR mode exists for
  — and a heap touched by four threads hands the same solve different addresses,
  so a measure may differ in its last digits with no counter moving. CLAUDE.md §7
  carries the same caveat for the cross-process case.

**On the reference box the literal bit-identity HELD**, and the pin records it
every time it runs: on the read that landed the pin, all 56 counter/status columns and
all 42 measure columns were byte-equal between the concurrent and the serial run
(Linux, clang 22.1.8, MKL-linked Release and Debug alike). Byte equality is the
observed common outcome; the gate is what the pin *asserts*, and it engages only
on digits that provably vary.

## The process-global exceptions

The decision names three. Each is verified against the tree below, one is narrower
than the decision's phrasing and says so, and the audit that looked for a fourth
is described after them. **State outside these is per instance or per thread**:
an instance's options, workspace, factor, session, ledger pointer and sink
pointer are its own.

### 1. The interior-point engine's evaluation pool — process-global, confirmed

`hven::detail::thread_pool()` is a function-local `static ThreadPool`
(`src/util/thread_pool.cpp:29`) and its width is a namespace-scope
`std::atomic<int> g_num_threads` (`:10`) that **defaults to
`std::thread::hardware_concurrency()`, not to 1**. `hven::detail::set_num_threads`
(`:33-68`) resizes the one pool for the whole process, and the model layer says
so at the setter a consumer actually sees:
`NonLinearProgram::set_evaluation_threads` routes straight to it and its comment
names the consequence — "Setting it through one aggregate sets it for every
aggregate in the process" (`include/hven/detail/model/non_linear_program.h:1002-1008`).
`ThreadPool::requested_thread_count()` (`include/hven/detail/util/thread_pool.h:486-487`)
is a second process-global atomic in the same mechanism: the size stash the
pool's constructor reads.

What this means for the N×1 shape: **the pool is not per instance and cannot be
made per instance by any option.** Two instances that both fan out are
dispatching into one pool. A consumer running N workers should either set the
evaluation width once, before the workers start, or arrange for its programs not
to fan out at all.

**That recipe is PINNED (2026-09-14).** N instances each fanning out
into the one process-global pool — the shape tycho's Jet map runs — no longer
rests on the pool's own design statement alone (per-dispatch latches make
concurrent dispatches from separate threads inherently safe; `thread_pool.h`, the
"Per-dispatch latches" paragraph). The pin is
`Concurrency.TwoPartitionedProgramsOnTwoThreadsMatchSerial`
(`tests/solver/test_concurrency.cpp`), beside the N×1 pin above and running the
same two steps over the same helpers: it builds TWO different programs through
the internal `make_nlp_program(problem, num_partitions)` (a public `Problem(Nlp)` lays one partition; a pieces problem's request is `AssemblyDeclaration::set_partitions`) at counts the layout
ACTUALLY ADOPTS — 2 partitions over 3000 user KKT elements and 3 over 4200,
asserted rather than assumed, because the count is clamped rather than refused
(`src/model/non_linear_program.cpp:415-426`) — solves them once serially on the
calling thread and once with each program on its own `std::thread`, and compares
the two readings on this page's terms. It asserts the pool width unmoved across
the whole test and never sets it; on a box whose width is 1 there is no fan-out
and the cell SKIPS rather than passing.

**What it found.** On the reference box (Linux, AMD Ryzen 7 5800X3D, clang
22.1.8, MKL) all 32 counter/status columns and all 2418 measure columns were
BYTE-EQUAL between the concurrent run and the serial one, on five consecutive
runs in Release and five in Debug — ten of ten, worst relative move 0. Same
standing as the N×1 finding above: byte equality is the observed outcome, the
gate is what is asserted.

**What the pin does NOT reach, so that nobody reads more into it.** Partitions
through this adapter are LAYOUT ONLY, as `make_nlp_program`'s own doc comment
says: all three pieces are `ThreadingFlags::kMainThread`, and
`analyze_partitioning` forces every MainThread function into the LAST partition,
which `parallel_sequence` runs inline on the calling thread. So the user's
callbacks still evaluate on the dispatching thread. What genuinely goes
concurrent is the DISPATCH — two threads enqueueing into one pool's
work-stealing queues, each waiting on its own per-dispatch latch, pool workers
running the other partitions' bodies and writing into each program's own scratch
— together with the `parallel_blocks` passes over the KKT triplet fill, which
`num_partitions_` sizes as well. That is precisely the claim the design
statement makes and precisely what was unmeasured. Genuine partitioned
EVALUATION over an `Nlp` needs a thread-safe adapter and is
registered for M7.

**A pieces problem is the route that does evaluate concurrently.** A `Problem` built from an
`AssemblyDeclaration` asks for its partitions with `AssemblyDeclaration::set_partitions(k)`, the
layout clamps the request down by the same rule (`Problem::num_partitions()` reports the count
adopted), and each adopted partition evaluates its share of the pieces' applications on a pool
worker -- the last on the calling thread. A piece is therefore called concurrently through its
`const` members, on disjoint applications, and must be safe to call that way; each partition
evaluates its own copy of the piece (docs/assembly-protocol.md §6). A Jacobian entry two
partitions share through a shared row is written under its column's lock: the layout marks the
copies that touch such a row (§5 there; pinned by `PiecesSharedEntries.*`). The pins are
`PiecesLocalBlocks.AssemblyMatchesTheDenseReferenceOnSeveralPartitions` (every assembled value
against a dense reference, at an adopted count above one) and `PiecesExample4.BothFormsAgree` (the
raw and local-block forms solve identically at four requested partitions) in
`tests/model/test_pieces.cpp`.

Not to fan out is the easy case and it is the common one:
`make_nlp_program(problem)` defaults to **one partition**, and a `Problem(Nlp)`
always lays one
(`include/hven/detail/model/make_nlp_program.h`; internal since M8 AP-2 B2), the count is
capped down further on small problems
(`src/model/non_linear_program.cpp:423-425`, threshold
`kMinKktElementsPerPartition` = 1000 KKT elements per partition), and
`parallel_sequence` runs **inline** whenever `nparts <= 1`
(`include/hven/detail/util/thread_pool.h:697-731`) — so at one
partition the pool is never dispatched to (and, before the fan-out pin runs in the
same process, not yet constructed — a test-order fact, not a promise). The pin's
interior-point cells stay clear of this exception exactly that way, and they
assert it rather than assume it: the adopted partition count is read off the
program (`num_partitions_`) and asserted to be 1, and the process-global width is
read before and after the whole test and asserted unmoved.

One further note on the pool: `parallel_sequence` **throws** if it is entered
from a pool worker (`:703`, "nested dispatch from pool worker") or while
`set_num_threads` is resizing (`:706`). Do not call a solve from inside a pool
worker, and do not resize the pool while any solve is running.

`hven::detail::ThreadPool::submit_task` makes no such check. Waiting from a pool worker on a future
from the same pool can deadlock, even when other workers are idle; check
`hven::detail::is_pool_worker()` and run inline instead.

### 2. CNR — narrower in this tree than the decision's phrasing

MKL's conditional-numerical-reproducibility mode is the reason the measures above
are gated, and the decision names it as a process-global exception. **Verified at
source, hven's own CNR knob is per instance, not process-global.**
`SymmetricFactor::Options::conditional_reproducibility_threads` above 0 makes that session write
its own thread count into its own `iparm[33]` (`src/linear/pardiso_session.cpp:311-320`), and
`iparm_` is a member of the session; it is off by default (0 means "leave `iparm[33]` alone"), and
on Accelerate it is refused outright as a Pardiso-only option
(`validate()` in `src/linear/accelerate_backend.cpp`).

MKL's *own* process-wide reproducibility control — the `mkl_cbwr_*` /
`MKL_CBWR` family — is **never called anywhere in this repository** (no hit in
`src/` or `include/`). So the exception a consumer has to know about is the one
that belongs to the consumer: setting MKL's CBWR mode, or leaving it unset,
changes the arithmetic every instance in the process runs, hven's included. hven
neither sets it nor depends on it, and the gate above is what stands in for it.

### 3. Accelerate's thread setting — what it reaches

On Apple only (`USE_ACCELERATE_SPARSE`). By the code
(`include/hven/detail/linear/accelerate_startup.h` and
`include/hven/detail/ipm/accelerate_threads.h`):

- The first interior-point solve in the process calls
  `ensure_accelerate_initialized()`, which sets `VECLIB_MAXIMUM_THREADS` to
  `HVEN_DEFAULT_IPM_THREADS` (8) if it is unset. The variable is process-wide and
  stays set.
- Every interior-point solve calls `accelerate_set_num_threads()` with the resolved
  `common.threads`. On macOS 15 and later that is `BLASSetThreading`, which is
  **per calling thread** and a switch between one thread and Accelerate's own
  choice, not a count. The solve puts the calling thread's mode back on every exit.
- Before macOS 15 it overwrites `VECLIB_MAXIMUM_THREADS` with the resolved count
  instead, and nothing is put back. So `common.threads` can reach the sparse
  factorization there, where the process has not used Accelerate before. This is
  not observed.
- The SQP engine calls neither. It hands `common.threads` to its factors, which
  store the count on Accelerate and apply it to nothing.

**Observed on Apple silicon** (M1 Pro, macOS 27.2.1, SDK 27.2), with sparse
quasi-definite KKT matrices, by counting the threads that took processor time (at
times one more than the set count was seen):

- Accelerate reads `VECLIB_MAXIMUM_THREADS` at the first dense BLAS or sparse call
  in the process. The numeric sparse factorization then ran on up to that many
  threads, and a later change of the variable did not move it.
- With the variable unset, a `SymmetricFactor` alone ran on ten threads. An
  interior-point solve ran on eight, the value the engine had just written, with
  `common.threads` at 0, 1 and 2 alike.
- `BLASSetThreading` did not change the count of the sparse factorization. It did
  reach dense BLAS: switched to one thread, `dgemm` ran on one.
- The count stored in a `SymmetricFactor` changed nothing.
- The dense KKT factorization, the analysis with the default orderings, and the
  solves with a finished sparse factor ran on one thread at every setting tried.
- Four factors on four threads at once returned the right inertia, and the right
  solution up to rounding.

So, for one thread per instance, set `VECLIB_MAXIMUM_THREADS=1` before the program
starts, and `common.threads = 1`. The variable holds for the whole process, your
own BLAS calls included. The tests run on macOS with the variable at 1, the two
pins of this page among them.

**UNOBSERVED**: other Macs and macOS versions; the dense factorizations of the SQP
engine; and a whole SQP solve, apart from one small problem.

### The audit for a fourth

Every remaining piece of process-global or cross-thread state a solve can touch,
found by sweeping `src/` and `include/hven/` for non-const statics at namespace
and function scope, `std::call_once`, `thread_local`, environment reads and
writes, MKL's thread and CNR setters, and the ledger and trace-sink attachment
points. None of these adds an exception to the three above, and the reasons are
recorded so a later reader does not have to re-derive them:

| Site | What it is | Why it is not a fourth exception |
| --- | --- | --- |
| `include/hven/detail/linear/session_id.h:42-45` | `next_session_id()`, a function-local `static std::atomic<uint64_t>` | Process-global by design and stated so in its own comment: an identity, unique within one process run, never persisted. Which id a session draws depends on process-wide creation order, so it is **not** stable under concurrency and is not a result column. Nothing keyed on it crosses instances. |
| `src/ipm/ipm_solver.cpp:2113-2116` | `IpmSolver::next_owner_id()`, the same shape | The same reading, for the analysis owner id. |
| `src/ipm/solver_init.cpp` | `ensure_solver_initialized()`, a `std::call_once` over the sparse solver's own flag (`FactorBackend::start_up_once`) | One-time backend initialization, thread-safe by construction. It has one observable consequence worth naming: a non-zero duration is returned **only to the first caller in the process**, so `IpmResult::timing.solver_initialization_seconds` and the `kSolverInitialized` trace message come at most once per process and solver, not once per solve (the tree records this in `tests/ipm/test_ipm_trace.cpp`, at "THE INITIALIZATION NOTICE CANNOT BE PINNED"). They can be missing altogether: the time is cut to whole microseconds, and one that reads 0 sets no field and sends no message. Both are timings, which CLAUDE.md §7 keeps informational and never asserted; the pin therefore compares no timing column. The work itself is the sparse solver's (`FactorBackend::start_up`); Accelerate's is part of exception 3. |
| `src/util/memory_management.cpp:13-16` | `BumpAllocator`'s two `thread_local` arenas | Per thread, not shared. No library call site: nothing in `src/` or `include/hven/` outside its own header uses `BumpAllocator` today. |
| `src/linear/accelerate_session.cpp:43` | `thread_local std::string g_last_error` | Per thread. Apple only. |
| `include/hven/detail/util/thread_pool.h:36`, `:351` | `g_is_pool_worker`, `tl_enqueue_index` | Per thread; part of the pool mechanism (exception 1). |
| `include/hven/model/structure_identity.h:326` | `StructureEpochCounter::value_`, an `std::atomic` | A **member**, so per instance. Atomic so a reader on another thread is well-defined. |
| `include/hven/detail/linear/fault_injection.h`, `include/hven/detail/qp/ipqp/ipqp_fault_injection.h` | `static inline` injector and observer state | Compiles to nothing without `HVEN_TESTING`, which exactly two standalone test executables define and the production library never does (`docs/testing.md`). Not in a shipped build at all. |
| `src/core/ledger.cpp` | — | Contains **no** global sink. An earlier draft of this contract claimed one; there is no such referent. The ledger is an ordinary object whose records are its own members; the hazard is sharing one between threads, which is stated above as a consumer rule. |
| `src/util/get_core_count.cpp:57` | reads `/proc/cpuinfo` | A read, no state. |

There are **no** `getenv` reads anywhere in `src/` or `include/hven/`, and the
only `setenv` writes are the two Apple ones in exception 3.

## How many threads a factorization uses

`common.threads` and `SymmetricFactor::Options::threads` take any count of 0 or more. None is
refused for being large, none gives a warning, and `options()` and `SymmetricFactor::threads()`
report the count as you set it. This is what it reaches with MKL (for Apple see exception 3 above):

| Work | Threads |
| --- | --- |
| Sparse factorization (MKL's Pardiso) with its symbolic analysis and its solves, in both engines and in `SymmetricFactor` | the count, but **at most 6** |
| Dense Cholesky factorization of the SQP engine's active-set kernel, dense Schur border of its active-set walk, dense decompositions of its second-order check, `DenseSymmetricFactor` | the count as set |
| Dense factorization of a KKT matrix (`linear.dense_policy`, the dense arm of `SymmetricFactor`), and some auxiliary factorizations of the SQP engine | one |
| hven's evaluation threads, and the MKL calls of your own program | not touched by the count |

MKL can use fewer threads than it is given. A count of 0 stands for the number hven chooses on the
interior-point engine ([options-reference.md](options-reference.md)), and for MKL's own count on the
calling thread on the SQP engine and in `SymmetricFactor`; the limit of 6 holds for both.

You may set any count. Pardiso, MKL's sparse factorization with its solves, uses at most 6 of them;
the other work in the table follows the count as it says. The limit is for Pardiso only, and
Accelerate is unchanged. The limit is there because on 8 threads the factorization itself was
observed to be wrong on some matrices, with no error reported. At 4 to 7 threads that was seen on
one exactly singular matrix (a dependent constraint) and on no other. That was with MKL 2026.2; we
do not know the cause inside MKL, so the limit holds with every MKL version.

**More threads than CPUs.** A count above the number of CPUs the process may use makes solves far
slower: with 6 threads on 2 CPUs, MKL on Linux, solves took 25 to 35 times as long as on a suitable
count. The interior-point engine's default counts the process's CPU affinity (`taskset`, a CPU set),
so it stays within it. It does not see a container's CPU quota. Under a quota, set `common.threads`
yourself: with a quota of 2 CPUs, 1 or 2 threads were 1.6 to 2 times faster than the default.

**MKL's TBB layer on Windows** (`MKL_USE_TBB`) is not covered by the limit: by Intel's documentation
MKL ignores the thread counts hven sets there. We have not tested that layer for these faults; use
the Intel OpenMP layer or the sequential one.

**The forward and backward solve.** With weighted matching, a parallel solve with a single
right-hand side was observed to return wrong solutions from 4 threads up on a few matrices, although
the factorization was right, with every MKL version we tried, 2025.3 to 2026.3. So the default is
the serial solve: hven asks for it where a factorization runs on more than one thread and no
`SymmetricFactor::Options::solve_parallelism` is set, and the interior-point engine's
`linear.solve_parallelism` is `kSequential` by default. On large systems the serial solve costs
time; you can choose the parallel one (`kAdaptivePartitioning`). A set value is used as it is. This
concerns Pardiso only. The serial default holds for every solve, with several right-hand sides too;
the evidence is about single ones.

**Threads that wait.** After a call, the OpenMP threads of MKL keep spinning before they sleep, for
200 ms by Intel's default. Where your functions are evaluated on other threads, the spinning ones
take cores from them. The environment variable `KMP_BLOCKTIME=1`, set before the program starts,
shortens the wait to about a millisecond; Intel's guide recommends a short wait for programs that do
other threaded work between parallel regions. On four large problems with functions evaluated on a
thread pool (one 8-core machine), a whole solve took 1.05 times as long as with 8 threads and the
parallel forward and backward solve, instead of 1.18 times with the default wait. Many short solves
can become slower, because waking a thread costs time, so measure yours. hven does not set this: a
library cannot put the setting back completely, and it would change your own parallel regions too.

Do not change MKL's dynamic adjustment (`mkl_set_dynamic`) between two solves of one solver, or
between `analyze()` and a later factorization or solve of one `SymmetricFactor`: hven does not
notice it, and MKL may then run on another count than the analysis did.

## `MklThreadScope` is not a process-global exception

`MklThreadScope` (`include/hven/detail/linear/thread_scope.h`) is what
`common.threads` actually does. It is constructed immediately before a backend
call — the one `::pardiso` call in `PardisoSession::run_phase`
(`src/linear/pardiso_session.cpp:130-132`), and the dense border factor's LAPACK
calls — and its whole body is two lines:

```cpp
previous_ = mkl_set_num_threads_local(num_threads);   // on the way in
mkl_set_num_threads_local(previous_);                 // on the way out
```

`mkl_set_num_threads_local` sets a **thread-local** override and returns the
override it replaced. So: the count an instance runs at is scoped to the calling
thread and to the duration of one call (a sparse factorization and its solves run on the
count of their analysis, at most 6); the caller's own pre-existing override is
saved and put back exactly, rather than reset to a hardcoded 0; and nothing here
writes a process-wide setting or an environment variable. Two instances on two
threads at `threads = 1` do not see each other's setting, and a consumer's own
MKL work on a third thread is untouched.

Restoration on a **normal** exit is pinned by
`ThreadScope.TheConfiguredCountReachesTheCallAndTheCallersOverrideIsBackAfterIt`
and by `test_symmetric_factor.cpp`'s
`APerInstanceThreadCountRestoresTheCallersOwnThreadLocalOverride`. Restoration on
an **exceptional** exit is pinned by
`ThreadScope.TheCallersOverrideIsRestoredWhenAThrowUnwindsTheScope` — a throw
raised inside a scope and caught outside it, with the thread state read before,
inside and after. It used to be argued rather than measured; `docs/testing.md`'s
dated note records why the seam that was proposed to measure it through a
session was declined, and what measures it instead.

**Called from inside an OpenMP parallel region** of the runtime MKL uses (`libiomp5`),
a sparse factorization runs on one thread whatever count is set. MKL may get fewer threads there
than it asks for, mostly one, and an analysis made on more threads does not serve such a
factorization, so hven asks for one. It does the same inside a region that allows nested
regions, where they share one limit of threads, and everywhere while the runtime adjusts the
number of threads itself (`OMP_DYNAMIC=true` or `omp_set_dynamic`), because that number can
change from one call to the next. Where the count was more than one, the first factorization inside a
region takes a new symbolic analysis, and so does the first one outside again. Each is made before the factorization and in new
memory of MKL's, because a factorization on fewer threads than its analysis was observed to spoil
the later ones on that analysis too. A solve alone inside a region, with a factorization made
outside, runs on one thread and takes no analysis; such solves were observed to be right. The next
factorization takes a new analysis, because a factorization after a solve on fewer threads was
observed to be wrong or to crash. The same holds for a solve under `OMP_DYNAMIC`. hven does not see a limit that OpenMP does not report
(`KMP_DEVICE_THREAD_LIMIT`): with too little room under it a factorization was observed not to end,
so leave room for its threads. To avoid the repeated analyses, keep one
solver for the work inside regions and one for the work outside, or set `threads = 1`. A program
that factorizes outside and solves inside still spends its analysis at that solve: solve outside
too, or set `threads = 1`. To factorize on several threads, call the solver from outside a region.

A region of another OpenMP runtime than MKL's changes nothing as long as hven's questions reach
MKL's runtime: MKL is not inside that region and opens its own. A program that links another OpenMP
runtime before `libiomp5` may get that runtime's answers; there the unsafe place is a region of
MKL's runtime, so call the solver from outside any parallel region, or set `threads = 1`.

On Apple this class is a no-op and stores nothing anywhere (`thread_scope.h`);
what the thread settings reach there is in exception 3.

## What is NOT promised

- **On macOS, one thread per instance from `common.threads = 1` alone.** Without
  `VECLIB_MAXIMUM_THREADS=1` the sparse factorization can use more (exception 3),
  and results can then differ from run to run
  ([known limitation 36](known-limitations.md)). What exception 3 does not list as
  observed is UNOBSERVED.
- **Anything on Windows.** UNOBSERVED.
- **Bit-for-bit repeats where sums change order.** A floating-point sum depends on the order of its
  terms. If your functions add the pieces of a model in parallel, in an order that changes between
  runs, the sums differ in their last digits, and so can the solves. Add in a fixed order to cure
  it. hven's own partitioned evaluation has such a case too: an entry that three or more partitions
  write ([assembly-protocol.md](assembly-protocol.md), "The scatter and the lock protocol").
- **Wall-clock under contention.** N solves on N threads contend for memory
  bandwidth and for MKL's own internals; CLAUDE.md §7 makes a co-run's wall-clock
  informational and never quotable against a serial timing. This contract is
  about *results*, not about speed, and it promises nothing about how long N
  concurrent solves take. `docs/measurement.md` is where that rule, the serial
  rule it follows from and the declared co-run protocol are written out.
- **`common.threads > 1` in this shape.** A count above 1 is the backend's own
  parallelism *inside* one solve. That is a supported setting and a different
  subject; it is outside the N×1 contract this page states, and the pin does not
  cover it. Running N instances at `threads = k > 1` oversubscribes the machine
  and the results above are not claimed for it.
- **Anything about the shared evaluation pool beyond the dispatch itself.**
  Exception 1's recipe for N instances fanning out into the one pool is pinned, and what that pin measured is the concurrent DISPATCH: through
  this adapter the user's callbacks still run on the dispatching thread, so
  concurrent evaluation of user code on pool workers is NOT what was measured and
  is not promised here. Nor is the pool's behaviour while `set_num_threads` is
  resizing it: the dispatch helpers refuse that race rather than surviving it
  (`parallel_sequence`/`parallel_blocks` throw on `pool_configuring()`), which is
  a diagnosis, not a guarantee. Set the width once, before the workers start.
- **Bit-identity as a portable guarantee.** What is asserted is exact counters
  and statuses plus gated measures. Literal byte equality held on the reference
  box and is recorded on every run; it is a finding, not a promise.

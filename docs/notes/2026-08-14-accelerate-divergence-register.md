# The Accelerate divergence register (hven)

A **divergence register entry** records a place where Apple Accelerate and
Intel MKL Pardiso give this library measurably different numbers, together
with what was observed, where it was observed, and what the tests were
changed to assert as a result. An entry is not a bug report: most of what is
here is a trajectory that forked without changing an answer.

## Why this file exists at this path

The SQP suite that arrived with M3 cites an older register — `D14`-`D19` and
`D22` appear in test comments pointing at
`docs/notes/2026-07-28-accelerate-audit-checklist.md`,
`2026-07-29-accelerate-audit-results.md`,
`2026-07-31-accelerate-second-pass-results.md`, and
`2026-08-01-accelerate-register-3.md`. **None of those four notes migrated
into this repository.** Roughly a dozen source files still name them, and
every one of those references is dangling here. The observations they carry
are not lost — they are quoted in full in the comments that cite them, which
is where a reader will actually meet them — but the notes themselves are not
readable from this tree, and this file does not reconstruct text nobody here
has seen.

What it does instead: it is the register **from gate B onward**, and it keeps
its own numbering (`M3-n`) rather than continuing the origin's `D`-series,
because the origin's highest number is unknown from inside this repository and
a guessed `D20` could silently collide with an entry that already means
something else. Origin numbers are cited as origin numbers where a test
already carries one.

**The `D`-series citations were repointed at phase C, task C0.3.** Each one now
either names the register row that succeeds it — only `D19` has one, `M3-2` —
or carries an explicit marker saying the origin note did not migrate and that
the quoting comment is the citable record here, since the observation is
quoted there in full. The repointed sites are `test_sqp_restoration.cpp`
(`D14`, two blocks), `test_warm_start.cpp` (`D15`), `test_b1_gate.cpp`
(`D16`), `test_hs_sweeps.cpp` (`D17`, and the `D16` cross-reference),
`test_predictor.cpp` (`D18`), `include/hven/detail/sqp/predictor.h`
(`D16`/`D17`/`D18`), `test_continuation.cpp` (`D19`, repointed at gate B) and
`test_warm_start_battery.cpp` (`D22`). The disposition was repoint rather than
migrate: the observations are quoted at the citing sites, and the origin notes
are a citable archive that the M3 plan explicitly does not migrate.

**Wider, and deliberately out of that task's scope:** those same four notes are
also cited from roughly a dozen comments that carry no `D` number (audit
checklist items, standing rules, contrast paragraphs), and the suite cites
about thirty further non-migrated `docs/notes/2026-0[78]-*` files besides —
around 180 references in all. Those are algorithm-design and results notes with
no successor artifact in this repository, so there is nothing here to repoint
them *to*; this paragraph is their standing disclosure. Read any
`docs/notes/2026-07-*` or pre-`2026-08-14` `docs/notes/2026-08-*` citation in
`include/hven/detail/sqp/`, `tests/sqp/` or `bench/` as naming an origin
document that is not readable from this tree, with the quoting comment as the
record. Later restructuring moved some of those comments out of the three
directories named above, so read the same way any such citation in
`include/hven/detail/warmstart/continuation.h` and
`include/hven/drivers/sqp_driver.h`: this disclosure follows the citations
themselves, not the directories they happened to sit in when it was written.

## What may be committed here, and on what evidence

The macOS CI lane (`macos-clang-release`, runner class
`github-macos26-arm64`) is the only Apple hardware this project reaches, and a
run on it **is** a real observation — the never-fabricate rule bars invented
values, not measured ones. Two standing limits on what a run can support:

- **Counters, states and lists** carry no machine, thread or configuration
  context, so a count that reproduces across CI runs is committable as an
  asserted per-backend value.
- **Floats** are not. hven's Accelerate session stores `num_threads` without
  applying it to any backend call, so nothing pins the reduction order on this
  lane; a float row needs two-run byte agreement before it is committed, and a
  column that fails that bar is reported, never asserted (`docs/testing.md`,
  "A float expectation is context-pinned three ways").

## Entries

### M3-1 — HS battery crash-basis minors are one lighter per arm

`tests/sqp/test_hs_battery.cpp`,
`HsBattery.CrashBasisIsANullResultOnTheBatteryWithTwoBoundSeededExceptions`.

| quantity | MKL Pardiso | Accelerate |
| --- | --- | --- |
| `minors_off` | 862 | **861** |
| `minors_on` | 859 | **858** |
| `facts_off` / `facts_on` | 320 / 323 | 320 / 323 (identical) |
| seeded rows / bounds, seeding list, changed list | 7 / 5, `{10,11,14,15,22,30,33,45}`, `{30,33}` | identical |

One HS problem spends one fewer QP minor on Accelerate, in both the
seeding-off and seeding-on arms. Factorizations do not move, and the test's
answer-invariance half (status and objective per problem) passes untouched, so
this is a trajectory fork rather than a different answer.

Provenance: stable across every m3 CI run carrying the suite, from
[31736708703](https://github.com/GrantHecht/hven/actions/runs/31736708703)
(0ba1b9f) through
[31824897327](https://github.com/GrantHecht/hven/actions/runs/31824897327)
(6535566) — ten agreeing runs, Release, AppleClang, `github-macos26-arm64`.

Disposition: per-backend arm on the two minor counts, taken at gate B. The
pin's own comment had asked for exactly this if the counts moved.

**LATER DISPOSITION (2026-10-29, M7 WX B1) — append-only; nothing above is
altered.** The Accelerate arm is deleted (a collapse, WX design section 2.4). After M7 W2 E2 the
MKL pins moved to 800 / 797 minors and 275 / 276 factorizations; macOS run
[40905599627](https://github.com/GrantHecht/hven/actions/runs/40905599627) (head 864f5814,
Accelerate pinned to one thread by B0) reads exactly 800 / 797 and 275 / 276, so the test asserts
the MKL values on both backends. The pre-E2 861 / 858 and 320 / 323 are history.

### M3-2 — origin `D19` re-adjudicated: the failed proposal costs 304

`tests/sqp/test_continuation.cpp`,
`Continuation.ProbeBudgetBoundsAFailingProposal`, arm A.

`off.steps[1].counters.factorizations` reads **304** on Accelerate against MKL
Pardiso's 303, on the failed, thrown-away proposal; majors (3), minors (1002),
status, and every other claim in the file match exactly. This is origin entry
`D19` (Grant's Mac pass at BASE fe47aef), which was deliberately left as an
MKL-only pin "so the next Mac pass re-adjudicates a number rather than a
range".

The Mac pass has now happened ten times, on CI, and re-adjudicates the same
number: 304, every run, Release
([31736708703](https://github.com/GrantHecht/hven/actions/runs/31736708703)
through
[31824897327](https://github.com/GrantHecht/hven/actions/runs/31824897327)).
Origin `D19` also claimed Debug byte-identity; this lane has no Debug leg, so
that half stays on the origin's authority and is not re-observed here.

Disposition: the per-backend arm the comment was structured to receive.

**LATER DISPOSITION (2026-10-29, M7 WX B1) — append-only; nothing above is
altered.** The Accelerate arm is deleted (a collapse, WX design section 2.4). After M7 W2 E2 the
MKL pin is 18; macOS run
[40905599627](https://github.com/GrantHecht/hven/actions/runs/40905599627) (head 864f5814,
Accelerate pinned to one thread by B0) reads 18, so the test asserts 18 on both backends. The
pre-E2 304 / 303 are history.

**LATER DISPOSITION (2026-12-22) — append-only; nothing above is altered.** The 100-node counts now
live in `Continuation.ProbeBudgetExactCountsAtOneHundredNodes`, Release only;
`Continuation.ProbeBudgetBoundsAFailingProposal` keeps the name but is a small problem that asserts
a bound and no count. Arm A's failed proposal reads **686** factorizations on Accelerate (the MKL
pin is 559), and a Release build with `HVEN_ENABLE_SANITIZERS` reads **685**. The difference is
round-off, not a sanitizer finding (observed on macOS, arm64, one Accelerate thread):

- *It follows the library's build, not the test's.* Ordinary and instrumented objects of the test,
  each linked with the ordinary library, read 686; each linked with the instrumented library, 685.
- *Where it starts.* In the solver traces the first differing value is the constraint violation of
  the first step, in its last bit (0.8976080103973344 against ...346). In the failing solve the
  first differing factorization count is a subproblem of 201 against 200.
- *The ordinary build does the same.* With the start point moved by k * 1e-15 relative, k from -10
  to 10, it reads 686 in 16 of 21 runs, 685 in two, and 652, 653 and 668 in one each. Majors (3),
  minors (1202), status and restoration entries are the same in all 21.

So this count is a property of one compilation, and the pin is kept for the ordinary Release build
alone. Whether the MKL value moves in the same way is UNOBSERVED.

### M3-3 — the task-6b float columns cannot be pinned on this lane

`tests/sqp/test_corpus_cells.cpp`,
`CorpusTask6bPhaseB.TheShippedKSsnConfigurationIsUnmovedByTheFourLevers`.

On Accelerate every **integer** column, the status, and the per-QP
factorization shape reproduce the committed MKL artifact exactly, for both
compared cells. Only the five `{:.9e}` float residual columns differ, in the
6th-10th significant digit (e.g. `kkt_residual` 6.295824606e-14 observed
against the artifact's 6.295816157e-14).

Those floats **fail the two-run bar**. `f7_n1000_path_neutral`'s
`kkt_residual` reads 3.053657327e-10, 3.053661768e-10 and 3.053663988e-10 on
three separate runs
([31817935342](https://github.com/GrantHecht/hven/actions/runs/31817935342),
[31824897327](https://github.com/GrantHecht/hven/actions/runs/31824897327),
[31812442998](https://github.com/GrantHecht/hven/actions/runs/31812442998));
`f7_n1000_bound_neutral` is byte-stable across the same runs. The test pins
`MKL_NUM_THREADS=1` for exactly this reason on MKL, and that pin does nothing
on a backend that stores the thread count without applying it.

Disposition: the five float compares are asserted on MKL and **reported, not
asserted** on Accelerate. No Accelerate byte value is committed, and none may
be until the lane's threading is pinnable.

### M3-4 — the weakly-active tie lands the other way, and flips four times — **RULED**

`tests/sqp/test_ssn_engine.cpp`, `SsnEngineLocal.WeaklyActiveRowFinishesUncertain`.

The fixture is built on a tie (row 1 has both `c* = 0` and `lambda* = 0`), so
which way the activity coin lands is decided by rounding. On Accelerate every
coin lands opposite to MKL: the default run reports row 1 active and not
uncertain, bare mode reports it inactive, and full mode reports it active and
not uncertain. `ssn_uncertain_peak` still reads 1.

Stable across all ten suite-carrying runs. The coin outcomes themselves are
not a defect — the test's own banner says both readings are correct readings
of a tie. What the test asserts on this backend is strictly weaker than "a
tie must end UNCERTAIN": `ssn_uncertain_peak == 1` (the third, weakly-active
set fired at some point during the solve, both backends);
`res.ineq_active[1] || res.ineq_uncertain[1]` (row 1 is never
inactive-and-certain, both backends); and, in the coin-flip cell,
`bool(bare.ineq_active[1]) != bool(full.ineq_active[1])` (bare and
safeguarded disagree on row 1, both backends). It does **not** assert that
the tie ends uncertain on Accelerate — it cannot: on this backend the
default run's end state reports `ineq_uncertain[1] == false`, so the tied
row *leaves* the uncertain set before the solve finishes, the opposite of
MKL's end state.

**Ruled by the gate-B execution review (2026-08-15), Verdict 2.** Both
questions this entry left open are answered:

- On the flips (4 vs 1): legitimate, not under-damping. The fixture's flip
  sequence is ulp-sensitive to the backend's factorization rounding by
  construction, because it sits on a knife-edge tie — a tie is the one
  geometry where flip-count portability should NOT be expected. The systemic
  question ("does the oscillation guard under-damp on Accelerate?") is
  answered by the battery-wide evidence, not this fixture: M3-1 records the
  full HS battery at 861/858 minors on Accelerate against MKL's 862/859, with
  factorization counts and problem lists identical — a one-minor difference
  across ~860. Three extra flips confined to a deliberately degenerate cell,
  stable across ten runs, is backend tie resolution, not oscillation.
- On the end state (tie leaves the uncertain set): the weaker portable
  assertion set already in the test IS the right final shape. **End-state tie
  membership is backend-dependent by nature at exact ties** — an
  active-and-certain reading of a tied row is as defensible a reading of the
  tie as an uncertain one, since at `c* = 0` the row IS at its boundary. The
  portable guarantee this leg exists to defend is the
  never-inactive-and-certain property (`res.ineq_active[1] ||
  res.ineq_uncertain[1]`, asserted on both backends): that is what excludes
  the dangerous export (dropping a tied, binding row from the hint silently).
  No portable substitute for end-state uncertainty is required beyond that.

**Disposition**: the Accelerate arm is now PINNED, lifting the `UNOBSERVED`
holds — coin directions as observed, end-state `ineq_uncertain[1] == false`,
and `ssn_bulk_flips == 4`, all per-backend-arm assertions. The ten-run counter
stability meets this register's own committability bar for counters (the
two-run byte bar above is a float rule). The MKL assertions are not relaxed
in any way — the `suspect_escalations` precedent applies: pin each backend's
own value, never widen.

**Named re-open trigger**, quoted from the ruling: "if M5's crossover
measurement ever attributes hint-quality loss to tie misclassification on
Apple — measurably worse warm ingest from Accelerate-exported activity —
this ruling re-opens with that evidence, and the remedy family to evaluate
first is margin-based uncertain membership (conditioning/magnitude-ratio
criteria from the second-pass research, Q2), which would make membership a
function of the geometry rather than the coin." Until that trigger fires, no
algorithmic change is warranted — changing a tie-resolution rule to force
cross-backend agreement would be tuning the algorithm to the test.

**LATER DISPOSITION (2026-08-27, M6 W0.4) — append-only; nothing above is
altered.** Verdict 2 item 2's per-backend pins are **RETIRED**, and so is the
bare-vs-full contrast this entry names above as a both-backends property.

Grounds, which are new evidence rather than a re-reading of the ruling: the
per-backend arms rested on the coin being stable *within* a backend, and it is
not. On **2026-08-26** a main-push Linux CI run failed exactly these assertions
and a rerun of the **same commit** passed — the coin landing the other way
within MKL. The sibling register
`docs/notes/2026-08-15-linux-runner-divergence-register.md` (L-1) had by then
recorded eleven occurrences of that flake class, five on this fixture alone, and
its occurrence-3 failure table records the CONTRAST failing as well, with actual
"`true` vs `true`": under the flipped reading both modes report row 1 active and
both land (active, certain). That is a legitimate reading of the tie on each
side — by this entry's own reasoning above — so there is no portable contrast to
assert either.

What the fixture asserts now, on both backends and whichever way either coin
lands: `ssn_uncertain_peak == 1`; `ineq_active[1] || ineq_uncertain[1]` from
**both** starts (the never-inactive-and-certain property this entry identifies
as the portable guarantee — unchanged, and now stated in both cells);
`!bare.ineq_uncertain[1]` (structural — bare mode has no third set); and
`ssn_bulk_flips >= 1`. The second cell's two readings are RECORDED
(`RecordProperty`) rather than compared. Both `USE_ACCELERATE_SPARSE` arms are
deleted from the test.

**This entry's findings are not disturbed.** The Accelerate divergence itself
stays documented here and in the fixture; the flips-are-tie-resolution reading
and the M3-1 battery evidence for it stand; and the named re-open trigger
(margin-based uncertain membership) is untouched — if it fires, the fixture
gains a real geometric property to pin, which a coin direction never was. Only
the *assertions on the coin* are gone. Commits: `463e62a` (the arms) and the
W0.4 fix-round commit (the contrast).

### M3-5 — HS77's objective encoding moves one ulp under the unified flags

`tests/sqp/test_b1_gate.cpp`,
`B1Gate.EqualityOnlyWarmSolvesAreBitIdenticalAcrossTheRepair`, HS77 `f`.

| quantity | pre-U0 Accelerate arm | post-U0 Accelerate arm |
| --- | --- | --- |
| HS77 `f` | `0.24150512879002822` | **`0.24150512879002839`** |

**This entry was pre-announced by the arm it amends.** That arm's own comment
recorded HS77 `f` as "the origin's flagged TRAP": it passed against the MKL
constant only through `EXPECT_DOUBLE_EQ`'s 4-ulp gate, at *exactly* 4 ulps,
"zero margin, one further ulp of drift anywhere in this dependency chain flips
it to a failure with no warning." The phase-C flag unification (U0) supplied
that ulp — `tests/sqp` now compiles `-ffast-math -mcpu=apple-m1` on this lane
— and the trap sprang exactly as written.

Provenance: **two macOS lane runs, bit-identical**, CI run
[31985550447](https://github.com/GrantHecht/hven/actions/runs/31985550447)
attempts 1 and 2, commit `305e5a1`, Release, AppleClang,
`github-macos26-arm64`. That meets this register's two-run byte bar for a
float. Observed, never computed.

Two things worth recording beyond the number. First, the new Apple value is
**the same value MKL Release re-derived under the same flag change** — two
encodings that used to fork now agree, which is the opposite of the usual
direction here. Second, the control's *purpose* is untouched on this backend:
`first.f == second.f` across the repair held on both lane runs, so what moved
is the encoding this arm pins, not the claim the test exists to make.

Disposition: per-backend arm re-pinned to the observed value, the trap
paragraph kept and annotated with what happened to it.

### M3-6 — the tight-regularization predictor loses ~1.4 orders on this lane — **REVIEWED FINDING**

`tests/sqp/test_predictor.cpp`,
`Predictor.PredictorIsExactUpToRegularizationOnAffinePaths`, F3 free branch,
tight-regularization arm (line 494).

| quantity | MKL / derivation machine | Accelerate, post-U0 |
| --- | --- | --- |
| `‖sharp.x − x*‖∞` | `7.619e-11` (measured, ~2.6× margin under a 2e-10 bound) | **`2.1606352262892869e-09`** |
| bound asserted | `2e-10` (unchanged) | `5e-9` (new per-backend arm) |

**This is the one place in the whole U0 flag-unification event where an
accuracy claim genuinely weakened, and it is filed as a reviewed finding
rather than a quiet widening.** Everything else the event moved was an
encoding: last digits of a residual, a knife-edge counter, a fixture's own
arithmetic. This is an error norm that got 28× larger than its documented
measurement and 10.8× larger than the bound it was asserted against.

Provenance: **two macOS lane runs, bit-identical to 17 significant digits**,
CI run [31985550447](https://github.com/GrantHecht/hven/actions/runs/31985550447)
attempts 1 and 2, commit `305e5a1`. It is a stable property of this backend
under these flags, not a flake. Observed, never computed.

Why the claim survives, stated so a reviewer can disagree with it: the test's
subject is "the only error left is the regularization floor," and that is still
true, just less sharply. The loose arm (δ = 1e-8) reads `7.590e-07` on both
backends; dropping four orders of regularization still buys **2.5** orders of
error on Apple where it buys **four** on MKL. The mechanism is legible — this
is the tight-regularization solve of a sensitivity system carrying roughly
500× the spring chain's own conditioning, which is precisely where
`-ffast-math` reassociation costs digits, and it is the only assertion in that
file sitting close enough to its bound to notice. The MKL bound is **not**
relaxed, so the loss is confined to the backend that has it.

Disposition: per-backend arm at `5e-9`, set from the observed value with
margin and not fitted to it.

**RULED (U0 review, 2026-08-16, reviewer-side `2026-08-16-m3-u0-review.md`,
SIGNOFF U0-REVIEW-FINAL): ACCEPTED AS LANDED.** Grounds: bit-identical across
two lane runs (real, not noise); mechanism legible (a sensitivity solve at
~500× the chain's conditioning is precisely where reassociation costs
digits); the claim survives in useful form (tight regularization still buys
2.5 orders on Apple); and the consumer — the warm-start predictor feeding
ingest — tolerates approximate seeds by design. No code change now: tuning
the path to restore a test bound nobody consumes would be tuning to the test.

**Named re-open trigger:** if M5's crossover/predictor-quality measurement on
Apple shows seed degradation attributable to this path, this finding re-opens
with that evidence. Remedy order when it does: the FP-mode carve-out is the
first remedy to price; the reassociation-stable restructure is last resort (a
restructure touches solve code for an accuracy claim no consumer currently
needs).

### M3-7 — a non-finite dense matrix is an ARGUMENT error on MKL and a SINGULAR one on Apple

`hven::linear::DenseSymmetricFactor::try_factorize`
(`src/linear/dense_symmetric_factor.cpp`), reached from `SchurComplement`'s
border rebuild; fixture
`tests/sqp/test_schur.cpp`,
`Schur.NonFiniteBorderNeverLeavesAReadableEvidenceState`.

| quantity | MKL Pardiso lane | Accelerate lane |
| --- | --- | --- |
| `dsytrf` info for a C carrying a NaN | `< 0` (illegal argument) | `> 0` (exact zero pivot) |
| `try_factorize` behavior | **throws** `std::runtime_error` | **returns** `kExactlySingular` |
| resulting `SchurComplement` state | rebuild threw; evidence absent, `singular_ == false` | `singular_ == true`, border committed |
| `dim()` after the add | `1` (rolled back) | `2` |

Unlike most entries here this is **not** a floating-point divergence, and its
mechanism is source-visible rather than numerical. MKL's LAPACKE performs a
NaN pre-screen and rejects the matrix as a bad ARGUMENT before `dsytrf_` ever
runs. Accelerate ships no LAPACKE at all, and hven's stand-in
(`include/hven/detail/linear/lapacke_shim.h`) reproduces only LAPACKE's
workspace management — deliberately, and documented as such in its own header
— so `dsytrf_` sees the non-finite matrix itself and reports it the way it
reports any unusable pivot.

Neither backend is wrong, and no behavior was changed to accommodate either.
What the divergence costs is COVERAGE, which is why it is recorded rather than
merely commented: the M3 final review's FX-1 (guarding `SchurComplement`'s
disengaged block evidence) and FX-7b (rolling `add_border` back when the
rebuild throws) both address a state that this NaN probe reaches ON MKL ONLY.
On Apple the same input lands in the ordinary `singular_` state, which was
already handled before FX-1. The FX-1 state remains REACHABLE on Apple —
`rebuild_schur` still allocates, and the shim allocates its own workspace — but
only through allocation failure, which puts it in the same
untestable-without-allocator-injection class as FX-7(a) and FX-8. The fixture
is split accordingly: an MKL arm that pins the throw, the rollback and the
no-evidence reader branch by exception message, an Apple arm that pins the
demotion, and a shared tail asserting what both backends owe — that no reader
dereferences absent evidence and every one of them reports
`needs_refactorization()`.

Provenance: first observed as a red macOS lane on CI run
[32428001114](https://github.com/GrantHecht/hven/actions/runs/32428001114),
commit `9e54c88`, job `96613893191` — the shared fixture asserted MKL's
control flow and the Apple lane reported
`DenseSymmetricFactor reported kExactlySingular` at `dim=2` instead. Observed,
never computed; a control-flow outcome and a status, no float, so nothing here
is an Apple VALUE.

**CLOSED 2026-11-22 (branch `nanrhs`): the MKL arm now takes the Apple state.**
The MKL throw was not harmless: in the TU-1 pilot (CUTEst STEENBRC, hven-sqp,
`adaptive_dual_regularization_max = 1e-10`) a numerically singular sparse K0
overflowed to NaN, and the LAPACKE screens in the dense factor of C (`dsytrs`
on the bordered right-hand side, info `-8`; `dsytrf` on a non-finite border
column, info `-4`) threw `BackendError` out of the SQP solve. `SchurComplement::factor_c`
now screens C's lower triangle itself and records a non-finite C as `singular_`, and
`DenseSymmetricFactor::solve` calls `LAPACKE_dsytrs_work`, which carries a NaN
right-hand side into the answer as the sparse sessions and the shim always did.
Both platforms now reach the row's Accelerate column; the fixture is no longer
split, and `BatchThatThrowsLeavesThePerAddStack` became the uniform
`BatchWithANonFiniteBorderLeavesThePerAddStack`.

### M3-8 — the macOS lane is not run-to-run deterministic on route counters (M7 WX)

Source: `docs/notes/2026-10-m7-wx-ci-design.md` section 1.1; CI runs
[40861914857](https://github.com/GrantHecht/hven/actions/runs/40861914857) (m7
`1ff37db2`) and [40868557422](https://github.com/GrantHecht/hven/actions/runs/40868557422)
(m7 `aa19f364`), macOS jobs `123407040491` / `123429421516`.

The lane failed 67 then 68 cells. The one that differs, `QpW1AscentGuard.BritgasElasticQp1Refactorize`
(`ordinary_rose` 3 vs 0), passed in the first run; the only source difference between the runs is
`src/qp/qp_engine.cpp`'s `kInf` becoming `static constexpr`, and the object's disassembly,
recompiled on Linux at both commits, is identical (AppleClang not observed). Diffing the printed
output of every failing test between the two runs: **19 of the 68 differ run-to-run on the same
code** -- `CrossoverAdapter.TwoLaidPartitionsSolveTheSameProblemAsOne`,
`QpBpsBorderCertificate.Acopr118Qp26Border`, five `QpE2Fix9StandstillRetreat` cells,
`QpLatchReason.BritgasMainSubproblemHoldsItsConditioningLatch`, both `QpNc4ConvexCertificate`
cells, both `QpRdvRankRepair.Sawpath` cells, two `QpStagnationStop` cells, both
`QpW1AscentGuard` cells, both `SqpElasticWitnessStart.Sawpath...` cells, and
`WarmStartBattery.Corpus` (timing column only). Examples: `Acopr118Qp4Border` minors 172 then
142; `SawpathQp1Border` minors 46 then 33 and `f` -375.4632 then -375.0042.

Cause, consistent with but not proven by the record: the lane never pins Accelerate's threading
(`ci.yml`; `ensure_accelerate_initialized(HVEN_DEFAULT_QP_THREADS)` is `VECLIB_MAXIMUM_THREADS=8`),
and nothing pins the reduction order (this register, intro). This **falsifies the register's
premise for knife-edge fixtures**: a route counter inherits the float nondeterminism that chose the
route. The M3-4 LATER DISPOSITION met the same thing within MKL. Consequences, binding on later
arms: no Accelerate counter arm on any fixture in the WX route class; a lane-observed counter arm
elsewhere needs **three** agreeing lane runs, not two (WX-R6). WX batch B0 pins the lane's
Accelerate threads (`VECLIB_MAXIMUM_THREADS=1`) so the close's two-run check measures the lane
that will be kept; that pin is a re-observation event for the Accelerate rows recorded unpinned.

### M3-9 — exact route pins move to the reference build; off it a cell asserts its portable contract (M7 WX)

Source: `docs/notes/2026-10-m7-wx-ci-design.md` sections 1.2 to 2.1 and 3; ruling R-1 (C149).

The exact route pins (minors, factorizations, `dep_*` / certificate / saddle / latch counters, the
status of a capped or knife-edge fixture) were measured on one build: Linux, x86-64, clang, MKL
Pardiso at its AUTO dispatch. They are now gated by `HVEN_TEST_ROUTE_REFERENCE`
(`tests/common_support/route_reference.h`); on any other build -- macOS/Accelerate and Windows/MKL
alike -- the cell asserts the fixture's portable contract and records the route with
`RecordProperty` (`<key>_route`, tagged `UNOBSERVED-ROUTE`). This is the opposite of a per-backend
counter arm, which this register's convention would otherwise prescribe: for knife-edge routes
the lane's own nondeterminism (M3-8) and Accelerate's absent perturbed-pivot count (WX design
section 1.3, WX-R2) make an Apple counter neither stable nor a statement about the algorithm.
Nothing observed on Apple is committed as a pin by this entry. The reference arm is the old
assertion text byte for byte (reviewed by diff against `aa19f364`); nothing on the reference
build is relaxed. The pilot is `QpNc4ConvexCertificate.BritgasRestorationLpQp4` and
`...SteenbrbRestorationLpQp3` (batch B0); later batches convert the remaining cells of the
design's section 3 table.

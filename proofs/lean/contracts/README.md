# Oracle contract sheets: SQP driver model

Status: **P0, statements only. UNREVIEWED.** No Lean in this directory compiles, and no model
code exists yet. These sheets go to the lead reviewer for statements-first review (PROCESS rules 1
and 2) before P1 writes any model code.

**Code pin: `f651ed1f8`** (`f651ed1f848f9be498d034e498e4f77da3c7ab51`). Every C++ anchor in these
sheets was read at that pin with `git show f651ed1f8:<path>`. Nothing was read from a working tree.
When the driver moves (v0.2.1 changes the failure-step commit, the restoration hand-back gates
and the radius handling), each sheet must be re-pinned row by row. A row whose anchor changed
meaning is struck, not edited silently.

## What a contract sheet is (PROCESS rule 9)

The SQP driver model (P1) is a Lean transcription of `run_major` and its caller arm. Wherever
the driver calls something the model does not transcribe (a QP solve, a model evaluation, a
restoration sub-solve, the clock), the model takes that call as an **oracle**: a
nondeterministic relation `oracle : Input → Output → Prop`. The model then quantifies over
every output that the relation admits.

A contract sheet is the complete list of what the model may assume about one oracle. Each
assumption is a **row**. For each row, the sheet states:

| Column | Meaning |
|---|---|
| id | A stable row id, for example `QP-2`. Theorem docstrings cite rows by id. |
| statement | The postcondition, over the oracle's inputs and outputs. It carries a tag: **[R]** read directly at the cited lines, or **[I]** inferred from code that was read but not traced end-to-end. |
| code anchor | File and lines at `f651ed1f8`. |
| assertable? | **yes**: the shape of the assert or test, and where it would sit. **NOT ASSERTABLE**: why not. |
| consumed by | The design constructor (N1, T1 … A6, R0 … R6, W1 … W7) or discharge target ((a) … (f), the P2 items) that uses the row. "none in P1/P2" is a legal entry. It means the row is recorded for a HELD phase. |

Rule 9 needs a mapping from each hypothesis to the shape of an assert or test, or a mark that it
is not code-assertable. The "assertable?" column is that mapping. It uses these shapes:

- **ASSERT @ S:L**: an `#ifdef HVEN_TESTING` check in `src/sqp/sqp_solver.cpp` at line L. It
  throws `std::logic_error` in the standalone test executable. This is the same regime as the
  existing `SqpLadderSeam` points (S:10661-10742, S:10960-10969). `docs/testing.md` governs the
  mechanism: the production library never sees it.
- **TRACE @ S:L**: a value emitted under `HVEN_TESTING` (or a trace key) at line L. The Linux
  conformance replay asserts it per major. This is the mechanism of condition 1 and of
  `sqp-driver-conformance-labels.md`.
- **UNIT**: a unit test against a pure helper (`qp_failure_is_retryable`, `shrink_hits_floor`,
  `trust_region_grows`, …) at the pin.
- **NOT ASSERTABLE**: no finite check can decide the row. Examples are quantifiers over all
  inputs and existence claims. Or the check would need state the code does not keep. The reason
  is always given.

Some rows are **transcribed predicates**: a definition the model copies from driver code, such
as `qp_failure_is_retryable`. These are not assumptions about an oracle. The model computes them
from oracle outputs. They are listed so that the oracle boundary is explicit.

## The no-convergence rule (condition 4)

No contract row may smuggle in a convergence fact. Every sheet ends with a **NOT promised**
list. It names the tempting rows that were deliberately left out (for example "the QP returns a
descent step", "restoration terminates with h reduced", "the probe finds a lower point"). A
theorem that needs one of them must carry it as a **named hypothesis**, never as an oracle
contract.

## Sheets

| Sheet | Oracle (design §1.4 / §4) | Rows | Assertable | Not assertable |
|---|---|---|---|---|
| [qp-subproblem.md](qp-subproblem.md) | `Qp`: the whole QP dispatch | 12 | 11 | 1 |
| [model-evaluation.md](model-evaluation.md) | `Ev`: model evaluation | 9 | 8 | 1 |
| [linear-algebra.md](linear-algebra.md) | factorization outcomes the driver branches on | 7 | 5 | 2 |
| [kkt-measurement.md](kkt-measurement.md) | `measure_kkt` and the feasibility gates | 6 | 6 | 0 |
| [second-order-probe.md](second-order-probe.md) | `SO`: the restoration second-order check | 9 | 8 | 1 |
| [soc-subproblem.md](soc-subproblem.md) | `Soc`: build (non-reduced) and re-solve | 9 | 8 | 1 |
| [elastic-ladder.md](elastic-ladder.md) | `Lad`: the elastic ladder's QP outcomes | 10 | 9 | 1 |
| [restoration-subsolve.md](restoration-subsolve.md) | `Resto` with the `Sub` sub-solve oracle | 18 | 17 | 1 |
| [equality-basis.md](equality-basis.md) | `EqbSt`: the opaque equality basis | 8 | 7 | 1 |
| [multiplier-proposals.md](multiplier-proposals.md) | `Pol`: polish and Hessian-free multipliers | 5 | 5 | 0 |
| [environment.md](environment.md) | `Env`: callback, stop token, QP stop flag, clock | 9 | 8 | 1 |
| [floating-point.md](floating-point.md) | the driver's own arithmetic | 18 | 15 | 3 |
| **Total** | | **120** | **107** | **13** |

Also here: [sqp-driver-conformance-labels.md](sqp-driver-conformance-labels.md). It is the
condition 1 LABEL table, drafted now so that labels and contract rows line up. It holds the 22
path-ending push sites, a stable label for each, the code anchor, and the guard as a predicate
over quantities the code has in hand at the push.

## Conventions

File abbreviations, all at `f651ed1f8`:

| Abbrev. | Path |
|---|---|
| S | `src/sqp/sqp_solver.cpp` |
| SI | `include/hven/detail/sqp/sqp_solver_impl.h` |
| FH / FC | `include/hven/detail/sqp/globalization/funnel.h` / `src/sqp/globalization/funnel.cpp` |
| TRH | `include/hven/detail/sqp/globalization/trust_region.h` |
| RH | `include/hven/detail/sqp/globalization/restoration.h` |
| EH | `include/hven/detail/sqp/globalization/elastic.h` |
| SOCH | `include/hven/detail/sqp/globalization/soc.h` |
| SER | `src/sqp/globalization/soc_elastic_restoration.cpp` |
| SO2H / SO2C | `include/hven/detail/sqp/globalization/second_order_certificate.h` / `src/sqp/globalization/second_order_certificate.cpp` |
| QIA / QIAC | `include/hven/detail/sqp/qp_inexact_acceptance.h` / `src/sqp/qp_inexact_acceptance.cpp` |
| QPP | `include/hven/detail/qp/qp_problem.h` |
| SST | `include/hven/core/solver_status.h` |
| SOPT | `include/hven/sqp/sqp_options.h` |
| OC | `src/sqp/sqp_options.cpp` |
| SVT | `include/hven/sqp/sqp_solver_types.h` |
| AES | `src/sqp/assembly_eval_seam.cpp` |
| EB | `include/hven/detail/sqp/equality_basis.h` |

- The Lean-like signatures are **text, not compiled code**. `ℝ∞` stands for the extended reals
  the design chose for the radius (condition 5). `Vec n` stands for `Fin n → ℝ`.
- "Production build" means `HVEN_TESTING` is undefined. Every row is about the production
  build unless it says otherwise. The `HVEN_TESTING` seams write only oracle outputs, with one
  exception (`disable_hand_off`, see `equality-basis.md`). So every production behaviour is
  also a test-build behaviour, but not conversely.
- The model fixes `strategy = FunnelStrategy` (design §2.2). `judge` is **not** an oracle: it is
  transcribed (FC:33-115), and its state is threaded through every call.
- Tolerance gaps between the exact model and the toleranced code (PROCESS rule 7) are listed in
  `floating-point.md`. Each theorem docstring that cites a row must repeat the gap the row names.

## Scope limits from the lead's ruling

- **Restoration stays a SUB-SOLVE ORACLE.** `restoration-subsolve.md` is the contract of that
  oracle. The depth-1 recursion (`Sub := Major(role=sub)`) is HELD, and no row here assumes it.
- P3 (box), P4 (SR-2) and P5 (criticality extraction) are HELD. Rows that only those phases
  would consume say so in "consumed by", and no P1/P2 statement may cite them.
- The reduced SOC build (`build_reduced_soc_subproblem`, S:4813-4835) is outside the SOC sheet.

## Design corrections found while writing P0

These are places where re-reading the code at `f651ed1f8` showed the approved design
(`sqp-driver-transition-design.md`) to be wrong or incomplete. Each needs a one-line fix in
the design before P1 transcribes the affected constructor.

1. **§2.3 liveness caveat.** "A run of rejections is bounded only by maxIter" is incomplete.
   - With `Δ ≡ +∞`, a run can still end through the judge's `kRestore` signature (FC:66-74) or
     through the elastic override. The unbounded run needs rejections that never meet those, for
     example Armijo rejections at `h = 0`.
   - The caveat needs a **cold-solve** qualifier: W2's warm clamp gives a finite radius even when
     `Δinit = +∞`.
   - The FP-sound termination hypothesis is `Δmax < ⊤`. `Δinit < ⊤` suffices only over ℝ (FP-2).
   - Classification and path: `sqp-driver-conformance-labels.md`, "Finding".
2. **§4 `SO` row.** "`x_esc ∈ box` (to confirm [I])" is now [R] over ℝ (SO-3). However,
   "`h(x_esc) < h(x)`" is the `h` of `resto_base`, which is **row-restricted** when the equality
   basis reduces. It is not the parent's full-row `h` (SO-2).
3. **§4 `Qp` Q4 (determinism).** The dispatch reads engine hidden state outside the listed
   inputs: the retry engines, the IPQP warm carry and staged seed, and the iteration-0 hot start.
   Q4 is unverified as stated. Only P5 (HELD) consumes it (QP NOT-promised list).
4. **§1.5.d E3.** `Maj.elastic` is also set, without `Eg`, whenever the IPQP certified fallback
   produced a report (S:10655). E3 is not its only source (EL NOT-promised list).
5. **§1.5.b T5 guard.** It is under-specified. The Hessian-free certificate runs only in the main
   driver, only when **H is the only non-finite block**, the gates are within and work is left
   (S:13204-13221; POL-4).
6. **§1.5.h R4 and a stale code comment.** The design's R4 row is right: the resume re-bases the
   funnel unclamped with `h_r`. But the watchdog comment at S:9676-9678 ("the restoration resume
   only calls it when h_restored <= feas_tol") is stale since `reduction_resume` (S:8441-8447).
   No "no widening at resume" lemma may rest on it (RS NOT-promised list).
7. **§2.1 census.** The 22 is right. The stale "ten" occurs at SI:2055, S:5580, S:8790, S:9131
   and S:12009 as well as SI:1999.
8. **Minor anchors.** Design §4 cites FH:207-215 for the definition of `h`. That is the
   generalization note. The computing code is S:655-669 (EV-4). The driver evaluates through the
   seam (AES:733-773), not through `detail::eval_nlp_values` (EV-3).

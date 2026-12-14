# Oracle contract sheets: SQP driver model (IPM: second half of this file)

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

---

# Oracle contract sheets: IPM driver model

Status: **P0, statements only. UNREVIEWED.** Same pin (`f651ed1f8`), same column meanings, same
assertability shapes and the same no-convergence rule as the SQP sheets above. The IPM model's
P1 (approved) covers the acceptance sub-machines (filter and funnel), the line-search ladder and
the recovery chain with the driver's post-ladder dispatch. P2–P5 (outer graph, Layer T,
exhaustiveness, the IU-3/IR-4/IC-3/IL-row discharges) are HELD; a row consumed only there says so.

The P1 statements themselves are in `../notes/ipm-driver-p1-statements.md`.

## Assertability shapes (IPM)

- **ASSERT @ IS:L / IG:L**: an `#ifdef HVEN_TESTING` check at that line of `src/ipm/ipm_solver.cpp`
  (IS) or `src/ipm/ipm_solver_globalization.cpp` (IG), throwing `std::logic_error` in the
  standalone test executable (`docs/testing.md` regime). At the pin the IPM carries one such seam
  only (`IpmDenseSparseFallbackOverride`, IS:213-216); every IPM ASSERT below is new.
- **TRACE @ IS:L / IG:L**: a value emitted per iteration (or per rung) under `HVEN_TESTING` for
  the Linux conformance replay (`ipm-driver-conformance-labels.md`).
- **UNIT**, **NOT ASSERTABLE**, **static census**: as for the SQP sheets.

## Sheets

| Sheet | Oracle (design §4) | Rows | Assertable | Not assertable |
|---|---|---|---|---|
| [ipm-trial-evaluation.md](ipm-trial-evaluation.md) | `TrialEv` (O-1 at trial points): ladder, SOC and soft trials | 12 | 11 | 1 |
| [ipm-kkt-direction.md](ipm-kkt-direction.md) | `Dir` (O-2/O-3): factorization outcome, step solve, SOC back-solve | 12 | 11 | 1 |
| [ipm-barrier-governor.md](ipm-barrier-governor.md) | `Gov` (O-4): μ and the μ-event bit | 10 | 10 | 0 |
| [ipm-soc-subproblem.md](ipm-soc-subproblem.md) | `Soc`: the SOC link's oracle answers | 11 | 10 | 1 |
| [ipm-dispatch-predicates.md](ipm-dispatch-predicates.md) | restoration interface + the dispatch's reads | 13 | 13 | 0 |
| [ipm-floating-point.md](ipm-floating-point.md) | the ladder's, the cap's and the acceptance test's own arithmetic | 14 | 10 | 4 |
| **Total** | | **72** | **65** | **7** |

Also here: [ipm-driver-conformance-labels.md](ipm-driver-conformance-labels.md), condition 1's
LABEL/guard table for the P1 constructors (50 labels).

## Conventions (IPM)

File abbreviations, all at `f651ed1f8`. The approved design (`ipm-driver-transition-design.md`)
writes `S`/`G` for IS/IG; the sheets use IS/IG so they cannot be confused with the SQP sheets' `S`.

| Abbrev. | Path |
|---|---|
| IS | `src/ipm/ipm_solver.cpp` |
| IG | `src/ipm/ipm_solver_globalization.cpp` |
| SA / FA / FU | `include/hven/detail/ipm/globalization/{switching,filter,funnel}_acceptance.h` |
| AM | `include/hven/detail/ipm/globalization/acceptance_mode.h` |
| PM | `include/hven/detail/ipm/globalization/progress_measures.h` |
| RC / NR | `include/hven/detail/ipm/globalization/{recovery_chain,noop_recovery}.h` |
| WD | `include/hven/detail/ipm/globalization/watchdog.h` |
| FSR | `include/hven/detail/ipm/globalization/feasibility_switch_recovery.h` |
| ISOC | `include/hven/detail/ipm/globalization/soc.h` |
| IRS / PR | `include/hven/detail/ipm/globalization/{restoration,proximal_restoration}.h` |
| MG | `include/hven/detail/ipm/monitored_governor.h` |
| SCX | `include/hven/detail/ipm/solver_context.h` |
| IT | `include/hven/ipm/ipm_iterate.h` |
| OPT / OCI | `include/hven/ipm/ipm_options.h` / `src/ipm/ipm_options.cpp` |
| CML / CMK | `CMakeLists.txt` / `cmake/hven_compile_options.cmake` |

- The model fixes `acceptance_mode ∈ {kFilter, kFunnel}` (generic path). The classic/merit fused
  ladder (IG:1013-1015) is out of P1, as the design scopes it.
- Restoration is a set of **reads** in P1 (active, nested, entries, entry_permitted) and an
  `enter`/`resume` event on the acceptance state. The restoration iterations themselves are P2.
- `accTest`, `ladder`, `chainRun` and `dispatch` are **transcribed** (not oracles); their state
  is threaded. Nondeterminism lives only in the oracle answers (`Rung`, `SocCorr`, the `Dir`
  outcome bits, the μ-event bit, the dispatch's restoration reads).

## IPM design corrections found while writing P0

Each needs a one-line fix in `ipm-driver-transition-design.md` (or in the cited Lean docstring)
before P1 transcribes the affected constructor. Details are in the sheets and the statements note.

1. **IC-1(a) wording (IpmConformed, not the design).** At an exhaustion commit no trial in the
   iteration was un-evaluable: any absorbed `EvaluationError` (main ladder, SOC seed or
   accumulation, SOC and extended inner ladders) diverts the `kAcceptAsIs` arm to the
   un-evaluable dispatch (IS:4811) and α := 0. So with extended backtracking on, the committed
   point was evaluated and **rejected**, not "rejected, or un-evaluable" (IpmConformed.lean:35, 173,
   195, 214). The design (§3.4, §8 F-1) already says "tested and rejected".
2. **Phantom registration (design §1.6.B, §3.1).** On `kkt_exhausted ∧ GoodStep` the ladder runs
   (IS:4616-4643) and may register an accept in the acceptance state before IS:4657-4658 forces
   the verdict false; `inertiaRecenter`/`inertiaEntry` do not undo it. The design's breaker list
   for IU-3 (§3.1, "proved complete") misses it. RULE-LEVEL witness stated in P1.
3. **IF-1 epoch accounting (design §3.2).** A resume that finds `init = false` (F-2) restores the
   stashed reset counter and the next test zeroes it again: an epoch opening the design's list
   (phase, μ-event, Enter) does not contain. The bound `5·(1 + E_μ + Mr) + R` survives because the
   wipe can be charged to the episode's last reset, which made no test (the P1 credit invariant).
4. **Un-evaluable rungs (design §1.4).** `L.rungUneval` also sets `first_rejection_iter` (IG:1062)
   but never `theta_at_first_rejection`; an un-evaluable rung 0 therefore disables SOC
   (ISOC:49-56).
5. **Entry-counter anchors (design §3.2).** `entries_` also increments at IG:2551 (the nested
   strategy's base `enter_restoration`, not called by the driver: IS:1542-1591) and is zeroed at
   IG:2511 and IG:2578.
6. **SOC ignores the post-rollback cap (design §1.6.B).** SOC corrections are FTB-scaled only
   (IG:1475-1478); the step cap of IS:4616-4632 is not re-applied, so a SOC commit can be longer
   than the cap a rollback imposed. Candidate finding, reproduce first.
7. **F-9, new: the filter's restoration exit reads a restoration-phase φ.** `cur.objective` is
   `φ_l1` (nested) or `φ_prox` (proximal) while active (IS:3545-3547, 3628-3629; IS:1410), and the
   filter's `is_infeasibility_sufficiently_reduced` compares `φ = objective + auxiliary` against
   the true-objective stash and reference (IG:2196-2218). The IS:3546 comment "the exit test
   reads only infeasibility" holds for the funnel (IG:1977-1979) only. HELD-phase consumer.
8. **Soft step without evaluation.** `try_soft_feasibility_step` returns true without evaluating
   the trial when the current primal-dual error is exactly 0 (IS:1884-1885), so `softStep` can
   commit an unevaluated point. Minor.
9. **FP regime (design §7.3).** Release builds default to `HVEN_FP_MODE=SAFER_FAST`
   (`-ffast-math -fno-finite-math-only`, CML:125, CMK:286-293, 303); "identical
   `XSL + α·DXSL` arithmetic on the trial and commit sides" is codegen-dependent (contraction).
   See `ipm-floating-point.md`.
10. **No numerics after the governor (design §1.6.D `muUpdate.noNumerics`).** When the dense step
   guard's re-run is what leaves no numerics (IS:4501-4504), the governor has already run
   (IS:4395-4415): μ may have moved and a μ-event reset may have fired, unlike the design's
   "kkt_no_numerics → μ unchanged" (KD-4).

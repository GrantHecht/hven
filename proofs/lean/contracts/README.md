# Oracle contract sheets: SQP driver model (IPM: second half of this file)

The authors and readers named in these records are automated; no human review is claimed.

Status: **P0 APPROVED** 2026-12-14, with conditions C1-C3. **P1 REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @ 0c1ffb925):** the P1 top-level definitions are `GlobalizationProofs/SqpDriver.lean`; the P1/P2
statements are `proofs/lean/notes/sqp-driver-p1p2-statements.md`. That review's scope was the six
P1 modules, notes §7 and corrections 15-17. The P1 revisions to these sheets (C1 upgrades
[I] → [R], the C3 header, QP-13, the RS-3 scope, the labels table made final) are REVIEWED
2026-12-18 by an independent review of the P1 sheet revisions, the labels sheet and the
worklist's P1 lines at `3e9570a1b` against `907091f84` (0 blocking findings; its riders are
applied, "Second independent review: the P1 revisions" below). The P2 proofs and corrections 24-34 are REVIEWED
2026-12-16 (`GlobalizationProofs/README.md`, "SQP driver P2 sign-off"). The P3-P5 additions (the
scope paragraphs and the [empirical] definition below, `box.md`, RS-19..RS-22, EV-4 and EV-8
opened, QP-3, EL-5, SOC-6, SO-3 and RS-17 as restated, and the P3, P4 and P5 items of
`LINUX-WORKLIST.md`) are REVIEWED 2026-12-18 (`notes/sqp-driver-p3p5-statements.md` §3.13,
"Final review"). The eight base sheets `model-evaluation.md`, `linear-algebra.md`,
`kkt-measurement.md`, `second-order-probe.md`, `soc-subproblem.md`, `elastic-ladder.md`,
`multiplier-proposals.md` and `environment.md` are REVIEWED 2026-12-18 by an independent review
of their base text (0 blocking findings), with its riders applied ("Independent review of the
base sheets" below; correction 37). **Bounds re-pin to code pin `af040ad00` (the bounds change `d172481b1` and its follow-ups): statements under
review, UNREVIEWED (bounds re-pin statements, 2026-12-18)** (correction 40; `notes/sqp-bounds-repin-statements.md`): the rows it adds or
re-pins carry that tag and take precedence over the sheet headers for those rows. Status
(2026-12-18): the statements of Parts A and B are REVIEWED (statements); Part A is PROVED and its
proofs reviewed; Part B is PROVED at its landing (2026-12-18), proofs pending spot review, and its
rows carry "REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18"; Part C is held, and the
Lean model's Part C content still describes `907091f84`.

Conditions of the P0 approval:
- **C1.** An [I] row a P2 theorem consumes is either upgraded to [R] by reading the code (and the
  sheet updated) or named in that theorem's docstring as "conditional on contract row X ([I],
  assert pending)". The P1/P2 statements document lists, per theorem, the rows it consumes.
- **C2.** [LINUX-WORKLIST.md](LINUX-WORKLIST.md) holds every ASSERT, UNIT, TRACE and static check
  of these sheets, one line each, and the label-instrumentation points. Keep it in sync.
- **C3.** QP determinism (design Q4) is UNVERIFIED and unused until P5 re-opens; the
  `qp-subproblem.md` header says so.

**Code pin: `907091f84`** (`907091f846ec2e705a6e96b8f3b2799c239db94a`, the v0.2.1 release
candidate). The anchors were first read at `f651ed1f8` with `git show f651ed1f8:<path>`, re-pinned
to `ef0cc6796` (tag `v0.2.0`) on 2026-12-16 by a scripted byte-identity check of every cited
range (correction 15), and re-pinned to `907091f84` on 2026-12-17 by a scripted
line map and byte comparison of every cited range (correction 35). Nothing was read from a
working tree.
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
| code anchor | File and lines at `907091f84`. |
| assertable? | **yes**: the shape of the assert or test, and where it would sit. **NOT ASSERTABLE**: why not. |
| consumed by | The design constructor (N1, T1 … A6, R0 … R6, W1 … W7) or discharge target ((a) … (f), the P2 items) that uses the row. "none in P1/P2" is a legal entry. It means no P1/P2 statement reads the row: it is consumed by a later phase (P3, P4 or P5, named in the column when it is) or by none, and is recorded for the replay. (At P0 such rows were recorded for the phases then HELD; P3-P5 are now proved.) |

**Sheet status tags.** A sheet header that reads "UNREVIEWED (P0)" means that the sheet's base text
is the P0 text: APPROVED 2026-12-14 to build on (with conditions C1-C3 above), and not
independently reviewed as a document. Eight sheets no longer carry it: `model-evaluation.md`,
`linear-algebra.md`, `kkt-measurement.md`, `second-order-probe.md`, `soc-subproblem.md`,
`elastic-ladder.md`, `multiplier-proposals.md` and `environment.md` read "REVIEWED 2026-12-18":
their base text was independently reviewed on that date and the review's riders are applied
("Independent review of the base sheets" below). Rows and revisions added later carry their own
dated tags, which take precedence over the header for those rows.

**[empirical]** (tag defined 2026-12-17; REVIEWED 2026-12-18). A hypothesis about how the code behaves on runs, which
neither reading the code nor a proof settles: which branches recur along a run (the regime
hypotheses of P4 and P5), or whether a sub-solve or an engine behaves as the model says. The tag
requires evidence of a fixed shape, all three of:

1. a registered test item in [LINUX-WORKLIST.md](LINUX-WORKLIST.md) that decides the hypothesis on
   one run: an ASSERT, or a TRACE with an exact replay predicate, whose failure is a
   counterexample;
2. a named corpus and configuration (the options, `qp_mode`, the build) that the replay runs over;
3. a recorded artifact of that replay, with a provenance stamp (commit, toolchain, machine, date),
   in which the predicate held on every run.

Until all three exist the hypothesis is tagged [I] with the item named, for example **[I],
pending P3-SUB**, never [empirical]. A
failing replay refutes it on that run and is recorded as such. An [empirical] hypothesis never
becomes [R]: it is evidence over a corpus, not a reading of the code, and every theorem that uses
it names it as a hypothesis (PROCESS rule 3).

Rule 9 needs a mapping from each hypothesis to the shape of an assert or test, or a mark that it
is not code-assertable. The "assertable?" column is that mapping. It uses these shapes:

- **ASSERT @ S:L**: an `#ifdef HVEN_TESTING` check in `src/sqp/sqp_solver.cpp` at line L. It
  throws `std::logic_error` in the standalone test executable. This is the same regime as the
  existing `SqpLadderSeam` points (S:10796-10886, S:11111-11120). `docs/testing.md` governs the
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
| [qp-subproblem.md](qp-subproblem.md) | `Qp`: the whole QP dispatch | 18 | 17 | 1 |
| [model-evaluation.md](model-evaluation.md) | `Ev`: model evaluation | 10 | 9 | 1 |
| [linear-algebra.md](linear-algebra.md) | factorization outcomes the driver branches on | 7 | 4 | 3 |
| [kkt-measurement.md](kkt-measurement.md) | `measure_kkt` and the feasibility gates | 7 | 7 | 0 |
| [second-order-probe.md](second-order-probe.md) | `SO`: the restoration second-order check | 9 | 7 | 2 |
| [soc-subproblem.md](soc-subproblem.md) | `Soc`: build (non-reduced) and re-solve | 9 | 8 | 1 |
| [elastic-ladder.md](elastic-ladder.md) | `Lad`: the elastic ladder's QP outcomes | 11 | 10 | 1 |
| [restoration-subsolve.md](restoration-subsolve.md) | `Resto` with the `Sub` sub-solve oracle | 23 | 22 | 1 |
| [equality-basis.md](equality-basis.md) | `EqbSt`: the opaque equality basis | 9 | 8 | 1 |
| [multiplier-proposals.md](multiplier-proposals.md) | `Pol`: polish and Hessian-free multipliers | 5 | 5 | 0 |
| [environment.md](environment.md) | `Env`: callback, stop token, QP stop flag, clock | 9 | 8 | 1 |
| [floating-point.md](floating-point.md) | the driver's own arithmetic | 18 | 15 | 3 |
| [box.md](box.md) | none: the box readings and the clamp (P3; pin `907091f84`; BX-3′, BX-4′, BX-6, BX-7, BX-8 at `af040ad00`) | 10 | 10 | 0 |
| **Total** | | **145** | **130** | **15** |

Counts revised 2026-12-18 at the review of the base sheets: LA-4 and SO-1 are NOT ASSERTABLE
(they were 120 and 13); no row was added or struck. Counts revised again at the bounds re-pin
(UNREVIEWED (bounds re-pin statements, 2026-12-18), correction 40): twelve rows added, all assertable (QP-10b, QP-16, QP-17, EV-10, KM-7,
EL-11, RS-23, BX-3′, BX-4′, BX-6, BX-7, and BX-8 from the fix round after the statement review); none struck. They were 133, 118 and 15.

Also here: [sqp-driver-conformance-labels.md](sqp-driver-conformance-labels.md), the condition 1
LABEL table (FINAL for P1, with its Lean mapping). It holds the 22 path-ending push sites, a
stable label for each, the code anchor, and the guard as a predicate over quantities the code
has in hand at the push. And [LINUX-WORKLIST.md](LINUX-WORKLIST.md), the v0.2.1 Linux work order
(C2).

## Conventions

File abbreviations, all at `907091f84`:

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
  transcribed (FC:37-119), and its state is threaded through every call.
- Tolerance gaps between the exact model and the toleranced code (PROCESS rule 7) are listed in
  `floating-point.md`. Each theorem docstring that cites a row must repeat the gap the row names.

## Scope limits from the approval decision

- **Restoration stays a SUB-SOLVE ORACLE** for P1/P2. `restoration-subsolve.md` is the contract
  of that oracle. The depth-1 recursion (`Sub := Major(role=sub)`) is proved as P3b
  (2026-12-17, `SqpDriverDepth1`, REVIEWED 2026-12-17), and no P1/P2 row assumes it.
- P3 (box), P4 (SR-2) and P5 (criticality extraction) are proved and reviewed (next two items).
  Rows that only P3, P4 or P5 consume say so in "consumed by", and no P1/P2 statement may cite
  them.
- 2026-12-17: P3 (box) was proved at pin `907091f84` (REVIEWED 2026-12-17;
  `notes/sqp-driver-p3p5-statements.md` §1.11). Its new rows are the sheet [box.md](box.md)
  (BX-1..BX-5) and RS-19..RS-21 in `restoration-subsolve.md`. The sheets' other rows kept their
  pin `ef0cc6796`, except the rows P3 re-pinned, until the P1/P2 re-pin moved every row to
  `907091f84` (merged 2026-12-18). Review fix round, 2026-12-17 (notes §1.12): QP-3, EL-5 and SOC-6 are re-pinned to
  `907091f84` and RESTATED relative, at the engine tolerance `epsQP`; their exact-box form was not
  supported (the box FINDING). SO-3 and RS-17 name their P3 consumers; RS-20 and RS-21 are [R];
  BX-1 is re-anchored and BX-5 restated in ε-form. No row was added or struck, so the counts
  stand. Second review fix, 2026-12-17 (notes §1.12): QP-3 and SOC-6 take EL-5's form (the
  certificate's reading at some magnitude `m ≥ ‖v‖∞`, which covers the quasi-Newton lift), the
  `kInexact` promotion's bound tolerance is corrected to `10 · qp.feasibility_tol`, and RS-20's
  scaled-bridge anchors are corrected. Counts unchanged.
- 2026-12-18: P4 (SR-2; `SqpDriverSr2`, REVIEWED 2026-12-17) and P5 (`SqpDriverP5`,
  `SqpDriverP5Count`, `SqpDriverP5Zero`, `SqpDriverP5Inf`, REVIEWED 2026-12-18) are proved at pin
  `907091f84` (`notes/sqp-driver-p3p5-statements.md` §2, §3). The rows they consume that no sheet
  carried are added: RS-22 in `restoration-subsolve.md`, and the opened forms of EV-4 and EV-8 in
  `model-evaluation.md` (notes §2.2); REVIEWED 2026-12-18. The RS count rises to 22; the opened
  EV rows are the same rows read in a stronger form, so the EV count stands. P5 consumes neither
  Q4 nor QP-4 (the `qp-subproblem.md` header).
- **Named hypotheses of P3-P5 (not rows; condition 4: no row promises progress).** Each is named
  in the theorems that read it, with its test item in [LINUX-WORKLIST.md](LINUX-WORKLIST.md):
  - `StepScale` (P3: the certificate's scale, at the magnitude it used, is at most `S`): not
    assertable as a universal; the QP-3 TRACE records the largest scale per run;
  - `EngineExactBox` (P3: the engines return steps in the exact step box): NOT a code fact (the
    box FINDING); read only by the theorems that name it (`accept_inBox_exact`,
    `box_reach_exact`); the BOX-COMMIT trace is its evidence channel. (UNREVIEWED (bounds re-pin statements, 2026-12-18): at `af040ad00`
    every trial is projected onto the box, and the restated `accept_inBox_exact` and
    `box_reach_exact` do not read it, correction 40);
  - `EvRep` (EV-10; the bounds re-pin's Part C, UNREVIEWED (bounds re-pin statements, 2026-12-18)): a re-evaluation at the same point is read
    alike by the convergence test; NOT a code fact (EV-9); read only by
    `passZero_next_converged`, a conditional schema;
  - `SubRefines` (P3b: the sub-solve is a chain of conforming sub-majors): [I], pending P3-SUB;
  - `RegimeU`'s Rg-B2 and Rg-Z, and Rg-RA (P4): [I], pending P4-RG-B2, P4-RG-Z and P4-RG-RA;
  - `HonestRL` (P5'c): [I], pending P4-ZS-READ;
  - the L-rows L3, L7f and L7h (P5'b, P5'd): read only at the tried radii, where they are
    checkable on a trace given the constants; trace P5-LROWS;
  - `Regime5`, with `JudgedFin` (P5): [I]. Its trace item P5-RG5-CENSUS is a census, not a
    conformance check: its entry index `K₀` is fixed after the fact from the whole trace, so
    nothing it finds is a counterexample. It therefore cannot meet criterion 1 of [empirical]
    above, and cannot upgrade `Regime5` to [empirical]; it records where the regime holds.
- **`advanced.elastic_rung_engine = kWalk` (the default, SOPT:240) is in scope; `kTier` is
  not** (scoped 2026-12-18 at the final review of the P3-P5 package). EL-5's [R] engine reading
  rests on the walk's terminal certificate. Under the experimental `kTier` (SOPT:232-233) each
  rung is solved by the interior-point kernel (`solve_elastic_rung_on_tier`, S:1993-2037) and is
  marked `kOptimal` by `ipqp_exit_is_a_usable_step` (S:2018-2020), with no box certificate. The
  option is read at one place, `elastic_rung_tier` (S:12798-12808), for both ladder call sites. The
  restoration sub-driver forces `kWalk` (S:7651), so a sub-run is always in scope; a parent run
  under `kTier` is not covered by any P3-P5 statement (`elastic-ladder.md`, EL-5 and NOT covered).
- The reduced SOC build (`build_reduced_soc_subproblem`, S:4906-4928) is outside the SOC sheet.
- **Exception unwinding is out of scope** (P1 review fix round 2026-12-16, finding 3). The model
  covers normal returns only. Where a sheet's "consumed by" column names "the exception leaf" or
  "the exception terminal" (ENV-9, EV-5, EV-6, QP-11, RS-14, SO-9), it names no model object:
  those rows are recorded for the replay and the unit tests, and no P1/P2 statement consumes
  them.

## Design corrections found while writing P0

The dated records 1-34 below keep the anchors of the pin they were written at: `f651ed1f8` for
1-14 (identical at those lines to `ef0cc6796`) and `ef0cc6796` for 15-34. Correction 35 says how
those lines map to `907091f84`.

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
   Q4 is unverified as stated. No statement consumes it: P5 closed on 2026-12-18 without Q4 or
   QP-4 (QP NOT-promised list).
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

## Corrections found while writing P1 (2026-12-14)

9. **Labels `kf`.** The `kf` the S:9493 test reads is the S:9474 measurement. The P5 re-measure
   (S:9663-9664) runs later, on the `kf` branch only. The labels table said "after any P5
   re-measure"; corrected.
10. **RS-3 scope.** "A refusal is a frame" holds per call. A refusal of the all-rows continuation
    (the budget check inside the recursive call) follows the first phase's admission, so the
    requester sees `entries + 1`, `used` and the spend. The model's `refused` carries a state.
    Superseded by correction 33: that refusal is unreachable in the code (R3's guard implies the
    budget), and the model no longer has it.
11. **Design §1.5.f, slack-reset gate.** The gate also needs `ev_trial.all_finite` and
    `restoration_wrapper_ != nullptr` (S:11719-11721), and the reset judge runs only when
    `ev_reset.all_finite` (S:11726). The design row omitted them. *(Anchors corrected
    2026-12-18 at the second review, at this record's own pin `f651ed1f8`, where the file is
    byte-identical to `ef0cc6796`: they read S:11716-11718 and S:11723.)*
12. **Design §1.5.e F1 and §2.2 (B2 hazard).** The failure-step judge context has the same split
    as the main one: `f_old = st.ev.f` after any B2 move (S:11238), `h_old = row.violation_l1`
    before it (S:11240). Design §2.2 listed only the main context. *(Anchors corrected
    2026-12-18 at the same pin: they read S:11239-11240.)*
13. **Design §1.5.g C1.** The commit also sets `have_seed := true` (S:12224). *(Anchor corrected
    2026-12-18 at the same pin: it read S:12220.)*
14. **C1 upgrades.** QP-9 and EQ-7 (frames) and FP-5 (radius never NaN) are now [R], by a
    per-field write census of S. QP-13 (the retry rung is fresh) is new, [R].

## Corrections found at the re-pin to v0.2.0 (2026-12-16)

15. **Re-pin `f651ed1f8` → `ef0cc6796` (tag `v0.2.0`), approval condition 2.** Every cited
    `file:line` range in `GlobalizationProofs/SqpDriver.lean`, the P1/P2 note and these sheets
    (including `LINUX-WORKLIST.md` and the labels table, plus the 22 `Label.pushSite` lines) was
    compared byte for byte between the two pins by a script kept outside the repository: 737
    distinct ranges, 733 identical at the same lines, 2 identical at shifted lines, 2 changed.
    - **Shifted (content identical):** SST:53-59 → SST:54-60 (`QpStatus`; `SqpDriver.lean`,
      `qp-subproblem.md`) and SST:162-180 → SST:164-182 (`SolveStatus`; `SqpDriver.lean`,
      `restoration-subsolve.md`). Cause: doc-comment rewording above them in `solver_status.h`.
    - **Changed:** QIA:1-226 and its banner QIA:4-50 (`qp-subproblem.md` "C++ anchors"). Only
      QIA:27-29 differ, a comment: the gloss of "second order unverified" now reads "an H not
      known convex whose inertia read at the answer was not a clean agreement" instead of "a
      nonconvex H without a trusted inertia verdict". No row reads that clause; the cited
      sub-ranges QIA:10, 161 and 196-221 and QIAC:144-175 are identical, so the inexact rule's
      code is unchanged. The anchors stand at the same lines; no model transcription changes,
      and no `Major` constructor cites QIA, so no "INVALIDATED BY" line changes.
    - The v0.2.0 code changes outside these ranges (the walk's mu-free re-read flag in
      `src/qp/walk/walk_engine.cpp`, the SSN `second_order` reset order in
      `src/qp/ssn/ssn_engine.cpp`, the second-order wording in `qp_second_order.h`, `qp_types.h`,
      `qp_options_fields.h`) are not cited by any anchor of these sheets. S, SI, FH, FC, TRH, RH,
      EH, SOCH, SER, SO2H/SO2C, QPP, OC, SOPT, SVT, AES, EB, QIAC, `common_options.cpp` and
      `qn_lift_bridge.cpp` are byte-identical between the
      pins.
    - The other Lean modules of `GlobalizationProofs/` (reviewed batches) keep their own
      `f651ed1f8` pins; this re-pin covers the SQP driver model and its sheets only.
16. **QP-14 (new, [R]).** `pred` is not finite when `p` is not a finite vector. Added to
    `qp-subproblem.md` as the P1/P2 note §3 proposed; the model's `accept_has_step` consumes it.

## Decisions on the P1 long push (2026-12-16)

17. **P1/P2 note §7 correction 8 (`Init` and `funnel.full`) resolved by option (A).** `Init`
    (`SqpDriver.lean` §16) gains `s.funnel.full = false`; `mirror_reach` drops its `hfull`
    hypothesis. Anchors, verified at `ef0cc6796`: S:4380-4384 (one strategy per `solve()`, the
    default a fresh `FunnelStrategy`), FH:469 (`bool full_step_ = false;`), and FC:20-31
    (`reset()` does NOT clear `full_step_`, so the fact rests on construction; this is recorded
    that as a code item). Scope: the default strategy, and a caller-supplied `make_strategy` only
    if it returns a fresh `FunnelStrategy`. Corrections 9 and 10 of that
    note (`Ans.rbBest`; QP-14 and the path-aware restoration answers), the scope additions and
    the re-pin (15 above).

## P1 review fix round (2026-12-16)

The independent review of P1 at `d1741ec25` raised five blocking findings; each was checked
against the Lean source and the v0.2.0 C++, and all five were decided 2026-12-16, plus one addition (finding 6).
P1 stayed UNREVIEWED until the scoped re-review; it is now REVIEWED 2026-12-16 (independent review @ d1741ec25 and dc1f9c46c; checked @ 0c1ffb925).

18. **P1 review fix round 2026-12-16, finding 1: the QP oracle saw the retry rung cleared.**
    `dispS` applies `dispatchState` (`pending := none`, S:10405), and `AnsOk` passed
    `qpIn (dispS …)` to `O.qp`, so the oracle never saw a pending rung. The code READS it first:
    R4's raised regularization at S:10292-10295, R3's algebra engine at S:6942 (in
    `solve_with_walk`, called at S:10403), and clears it only at S:10405. Fix: new
    `preDispS` (prelude, build, the S:10280 disarm, before the clear), `dispS := dispatchState ∘
    preDispS`, and `AnsOk` gives `O.qp` the input `qpIn (preDispS …)`. `O.lad` takes the
    pre-dispatch input too: on the IPQP certified fallback the ladder report is produced inside the
    dispatch (S:10391 → S:2393-2465), before the clear; the direct `run_elastic_ladder`
    (S:10941-10948) runs after it and reads no rung, and one relation covers both. `O.soc` keeps
    the post-dispatch input: the SOC re-solve (S:11555-11570) runs after S:10405 and S:11382 on
    `*engine_` with a fresh override. New lemmas `qpIn_pending` (the dispatch input's `pending`
    is the major-start state's; `dispS`'s is `none`) and `ansOk_qp_pending` (on admitted answers
    the QP oracle admitted `a.qs` at an input carrying that rung).
19. **P1 review fix round 2026-12-16, finding 2: `exitState` never wrote `atStart`.** The code
    sets `st.at_start = false` when it takes the restored point (S:8531) and restores the entry
    value only on the no-worse revert (S:8754, from the S:8528 stash). Fix: `exitState`'s keep
    branch writes `atStart := false`; the revert branch leaves the requester's `atStart`, `x`
    and `λ` (the entry values: the admission writes touch none of them), and the docstring
    lists what moves per branch. **The stop case**, re-checked: when `stopped_in_recovery`
    (S:8333) the revert test is skipped (S:8745-8746), and `return_entry_point` (S:8336-8349)
    puts back `x`, `λ` and `at_start` from the restoration-entry stash (S:7321-7327) on BOTH
    exits (S:8376-8377 non-finite, S:8762-8763 general). The keep branch was right to require
    `stopped = false`. One defect found and corrected: on the non-finite exit the model zeroed
    `λ` even when stopped, but the stash restore undoes the S:8362-8363 zeroing, so a stopped
    non-finite exit now leaves `λ` (only the latch moves). RS-10 and RS-11 in
    `restoration-subsolve.md` gain the same two facts.
20. **P1 review fix round 2026-12-16, finding 3: the exception exit was claimed but not
    modelled.** `FinishArm`'s docstring listed "the exception exit" and the `SqpDriver.lean`
    header said "every code behaviour is a model behaviour", with no arm or constructor behind
    either. Decision: exceptions are OUT OF SCOPE, and no constructor is added. The claim now reads
    "every normal-return behaviour"; the header lists exception unwinding (callback and
    evaluation throws, the sub-solve's rethrow, QP throws, `record_interrupted_solve` via
    `InterruptedSolveRecorder`, S:11942-11952) under "Exclusions"; `FinishArm`'s docstring, the
    consistency model's unexercised list, the P1/P2 note (§1, §7 item 13), the scope limits
    above and the module README say the same.
21. **P1 review fix round 2026-12-16, finding 5: `commit_width` was weaker than its docstring.**
    Its conclusion `∃ a ctx, τ' = τ ∨ τ' = upd ctx τ` let one invented context match any width,
    and `a` was free. Restated: on answers `a` with `AnsOk`, the leaf's guard (`Pfail ∧ F1g`, or
    `Popt ∧ accepts`), the leaf equation computed from `a`
    (`c = .failureStep (f1J …).1 .commit`, or `c = .accept (acceptKind …) .commit`) and the
    installed funnel (`s'.funnel = (f1J …).2.2`, or `(vOut …).F`), the width is unchanged or ONE
    `upd` at that leaf's context with verdict `acceptH`: `f1Ctx …` for a failure step,
    `(vOut …).ctx` for an accept (the forms `f1J_width` and `vOut_width` already carry).
    Proved; no other proof changed.
22. **P1 review fix round 2026-12-16, finding 6 (added at review): the `/START` sub-label read an
    unconstrained answer.** `nonfiniteIterate` and `nonfiniteSubproblem` took the flag from
    `a.atStartPt`, which no oracle constrained, while `at_start_point(st)` reads `st.at_start`
    (S:13184). Fix, the preferred form: the leaves read the STATE's field, `s.atStart` for T1 (read
    at S:9500, before anything writes it) and `(buildState (preludeState …) …).atStart` for T6
    (read at S:10246); the `Ans` field `atStartPt` is removed (no equation in `AnsOk`).
    `runMajor`, `major_nonfiniteIterate_iff` and `major_nonfiniteSubproblem_iff` follow; no proof
    changed beyond the definitions.
23. **P1 review fix round 2026-12-16, finding 4: the consistency model was not realizable.** It
    had `me = mi = 0` with `h = 1` (but `h` is the sum of row violations), and one `x` carried two
    different `h` values. Rebuilt (`SqpDriverModel`): one equality row (`me = 1`, `mi = 0`, no
    bounds), `f(x) = (1 - 2x)²`, `c(x) = 1 - x`, `Ev` the evaluation itself, `Sub` a read-back
    evaluated at its own point. The run keeps its three labels: X1 at `x = 0` (step `p = 1` at
    `Δ = 1`, trial `x = 1`: `f = 1`, `h = 0`, Armijo fails), A1 at `x = 0` (step `p = ½` at
    `Δ = ½`, trial and commit at `x = ½`: `f = 0`, `h = ½`), E2 at `x = ½` (restored point
    `x_r = ¾`: `f = ¼`, `h = ¼`; since one row's inf-norm feasibility is `¼ > feasTol`, it resumes
    by RS-7's REDUCTION disjunct with `rrr = ½`, status `stalled`). Each step fits its radius
    (major 1's step had been a unit step at `Δ = ½`). The docstring states it is a CONTRACT-LEVEL
    witness (the QP and restoration answers satisfy the contract, and are not claimed to be what
    the real engines return); "concrete solve" and "NOT degenerate" are dropped; the unexercised
    list now also names a step strictly inside the radius, a pending rung, the feasible resume,
    restoration exits, and inequality rows and bounds. New deliverables `cm_at_points` (every
    evaluation at its own point, `h = |c(x)|`) and `cm_step_fit`; `cm_graph`, `cm_mirror`,
    `cm_init` and the rest are re-proved.

## Found in the P2 push (2026-12-16; reviewed 2026-12-16)

24. **`IsLeafRun` is unsatisfiable in the model, so three approved P2-B statements are vacuous.**
    `IsLeafRun cfg O seq leaf` asks for an INFINITE run of continuing majors. None exists:
    `iter`, the budget clock (S:10041), rises by one at every continuing major (`cont_iter`);
    every continuing leaf except `ROLLBACK/MEASURE` passed the exit test, so `iter < maxIter` held
    at its start (`cont_budget`, S:10039-10041); and `ROLLBACK/MEASURE` disarms the snapshot it
    consumes (S:9456), so two never follow each other. Proved: `isLeafRun_impossible`
    (`SqpDriverBookPrefix`). LOGICAL COUNTERMODEL class (a fact about the model's hypothesis; the
    code agrees, `eff_max_iter` ends every solve). `book_isSolveRun`,
    `resume_count_le_max_model` and `accept_between_resumes_model` (`SqpDriverRadiusBook`) are
    therefore TRUE BUT VACUOUS (PROCESS rule 6). They stay as approved; the nearest non-vacuous
    forms are the PREFIX forms over a run of `n` continuing majors: `book_isSolveRun_prefix` (the
    run's book, held constant after `n`, is a `SqpRestorationGuards.IsSolveRun`),
    `resume_count_le_max_prefix`, `accept_between_resumes_prefix`. The rule-5 witness applies
    the first two (`p2_book_prefix`); the third needs two resumes and was listed as unexercised (applied since item 21 by
    `p2_accept_between`).
    Superseded in part by correction 26: the three vacuous statements are retired.
25. **Decisions on P2-ST2 and P2-SE1 (2026-12-16), recorded.** `stay_run_bounded` carries its
    bound in the statement, `N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 2)`, instead of the approved `∃ B`, and is
    derived from `stay_run_bounded_sharp`, `N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 3`. Both name
    the effective start radius `Δeff = effRadius cfg Δ₀` (`Δ₀` if finite, `Δmax` at `+∞`,
    S:12452-12454) and disclose the exact-ℝ halving (FP-1) as a tolerance gap. The sharp bound
    holds in the model as stated (no countermodel). `se1_request_or_floorExit` is titled a
    CONDITIONAL SCHEMA: its `hroute` is EMPIRICAL and ORACLE-DEPENDENT.
    Superseded in part by correction 27: the stay set includes Z0, and both bounds are restated.

## Decision on correction 24 (2026-12-16; reviewed 2026-12-16)

26. **The vacuous `IsLeafRun` statements are RETIRED; the prefix forms are approved.** A true but
    vacuous theorem in the axiom list reads as evidence it is not. `book_isSolveRun`,
    `resume_count_le_max_model` and `accept_between_resumes_model` (`SqpDriverRadiusBook`) are
    DELETED, with their `globalization-axioms.txt` entries (no helper was theirs alone). The
    APPROVED P2-B run statements are the prefix forms `book_isSolveRun_prefix`,
    `resume_count_le_max_prefix` and `accept_between_resumes_prefix` (`SqpDriverBookPrefix`), over
    a run of `n` continuing majors. They discharge `SqpRestorationGuards.entries_le_max`'s
    `hrun`, `resume_count_le_max`'s `hR` and `accept_between_resumes`'s `hres₁`/`hnores`/`hadm₂`
    on such a run. `isLeafRun_impossible` stays, restated: under the model no solve has infinitely
    many continuing majors, because `iter` rises at every continuing major and `maxIter` binds.
    New: `cont_run_length_le`, a run of `n` continuing majors from `seq 0` has
    `n ≤ maxIter - (seq 0).iter + 1`, so at most `maxIter + 1` from an initial state.
    `ROLLBACK/MEASURE` also raises `iter` (`cont_iter`); it skips the exit test, but it consumes
    the armed snapshot, so it adds the `+1` at most once. `isLeafRun_impossible` is its
    corollary. `IsLeafRun` moved, unchanged, from `SqpDriver.lean` §16 to `SqpDriverBookPrefix`,
    next to its only use.
    Audit of every `SqpDriver*` theorem with an infinite-sequence hypothesis (notes §7 item 19):
    - the prefix forms, `cont_run_length_le` and `stay_run_bounded(_sharp)` constrain only a prefix;
    - `se1_request_or_floorExit` constrains only the X1 prefix and the first major after it, and
      is witnessed (`p2_se1`, `p2_se1_floorExit`);
    - the P1 modules have no such hypothesis.
    No other vacuous hypothesis set was found.
    New rule-5 witnesses (`SqpDriverP2Model`): `p2_run_length`, and a `FLOOR_EXIT_REJECT` route on
    `cmCfgT` from `x = 1` (`p2_floorExit`, `p2_se1_floorExit`, which reaches se1's floor-exit
    conclusion). That route is DEGENERATE in its QP readings: at `x = 1` the linearised row forces
    `p = 0`, and `pred = 0` is recorded.

## P2 review fix round (review of `90726562e`; 2026-12-16; reviewed 2026-12-16)

27. **Finding 1: the P2-ST2 stay set omitted Z0, and the model allowed repeated Z0s.**
    `EQB_HANDOFF_ZERO` (Z0, S:11447-11457) is a continuing leaf that moves neither `x` nor the
    radius, the funnel or `rej`/`counted` (EQ-3), so it belongs to the stay set with X1, F2 and E1.
    It does NOT preserve the rung set: its state is built from `optS`, and `optState`
    (S:11380-11383, `retry_rungs_used = 0` at S:11381) runs before the Z0 test (S:11451), so a Z0
    CLEARS the rungs and the rung budget restarts after it (`eqbHandoffZero_frame`). Code facts at
    `ef0cc6796`: `hand_off_equality_basis` sets `eb.on = false` and `eb.suspect = false`
    (S:4697-4699); the only write of `eqb.on := true` is the solve start (S:6200,
    `st.eqb.on = opts_.advanced.equality_basis && seam.me() > 0`); every other write sets it
    false (S:4688 `maybe_switch_off_equality_basis`, S:4709 `refuse_equality_basis`, and the
    hand-off reached from the stale rebuild S:10149 and from Z0 S:11452); `refresh_equality_basis`
    and `recompute_equality_basis` never write `on`; `recompute_after_qp_failure` returns at once
    unless `eb.on` (S:4798); no rollback or restoration path writes `st.eqb`. Hence at most one Z0
    per solve. The model recorded the Z0 reading `a.eqbOn` and the written bases (`a.eqbB` at the
    stale rebuild, `a.eqbRung` at `take_rung`, `a.eqbZ` at Z0) as answers tied to nothing (the
    declared `O.eqb` is not consulted by `AnsOk`), so it allowed a Z0 at every major. Fix, in
    `SqpDriverStay` (reviewed 2026-12-16): the new row EQ-9 of `equality-basis.md`, entered as the
    conformance `EqbConform on cfg s a` of a major's answers through a projection
    `on : σ.Eqb → Bool` (the code's `eqb.on`; clauses `rebuild`, `rung`, `view`, `handOff`, one
    per in-loop write and the reading), and `MajorEqb` (a major realized through `runMajor` by
    admitted, conforming answers; a `Major` under QP-14, `MajorEqb.major`). Proved:
    `eqb_on_step` (along a conforming major `on` never rises, and a Z0 starts on and ends off),
    `z0_at_most_once` (at most one Z0 along any conforming run), `stay_run_bounded_count` (every
    X1 / F2 / E1 / Z0 run has `N ≤ 4·(A + Z) + 3`, `A` the halving budget, `Z` the number of Z0s,
    no conformance needed), and the RESTATED `stay_run_bounded_sharp`
    (`N ≤ 4·(⌊log₂(Δeff/Δmin)⌋₊ + [Δ₀ = ⊤]) + 7`) and `stay_run_bounded`
    (`N ≤ 5·(⌈log₂(Δeff/Δmin)⌉₊ + 3)`), over `MajorEqb` runs, with QP-14 added as a hypothesis.
    `se1_request_or_floorExit` keeps its statement (its route has no Z0; its proof now uses
    `stay_run_bounded_count`). Satisfiability: EQ-9 holds for the code by the census above; the
    B2 reduce refusal (S:10202-10207), which `buildState` does not transcribe, only clears `on`,
    so the model's `on` bit bounds the code's from above and each clause stays true. In the
    consistency model the equality basis is now `Bool` (`SqpDriverModel`: `Eqb := Bool`, every
    basis of the P1 run `false`; no P1 statement or proof changes), and `SqpDriverP2Model` adds a
    Z0 at `x = 1` with the basis on, followed by the zero-step commit it leaves (`p2_z0_once`,
    `p2_stay_z0`). The old statements were true of X1 / F2 / E1 runs; the module's claim that
    these are the whole stay set was wrong. The equality-basis sheet's NOT-promised
    item "Z0 fires boundedly often" is now promised by EQ-9. Observation (not changed
    here; P1 is reviewed): `buildState`'s B2 branch also omits the reduce refusal's carry drop
    (`have_seed := false`, S:10206), which the dispatch input `qpIn` reads.
    Superseded in part by correction 34: the B2 reduce refusal fires only on a stale major and is
    covered by the stale branch's `a.eqbB` / `a.dropB`, read as the build's net effect; the
    "not transcribed, upper bound" sentence above no longer describes the model.
28. **Finding 2: the witness headline was false.** `SqpDriverP2Model`'s header and the
    `GlobalizationProofs/README.md` P2 row claimed every non-vacuous P2 theorem was applied to a
    witness; `accept_between_resumes_prefix` and `entries_counts_admissions` were not (the corpus
    had one resume and no exited restoration). Fix: witnesses added and applied: a floor request
    whose restoration EXITS on a third configuration `cmCfgS` (`Δinit = +∞`, `Δmax = 1`,
    `Δmin = ¾`; the sub-solve stops at `iterLimit`, not a resume status; `p2_entries_exited`), and
    the `SqpDriverModel` run extended by an h-type commit and a second resume (`cm_major3`,
    `cm_major4`, `p2_accept_between`). To make the headline exact, `rejectShrink_rungs`,
    `radius_ge_min_init/step/term`, `shrunk_ge_of_not_floor`, `major_radius` and `subCfg_valid`
    are applied too (`p2_reject_nondeg`, `p2_radius_parts`). The headline now reads: every
    theorem named in the P2 README rows is applied to a witness, except the refutation
    `isLeafRun_impossible` (its hypothesis is unsatisfiable by design, correction 24); helper
    lemmas are exercised only through the named theorems.
29. **Finding 6: the SE-1 request witness had a degenerate QP answer.** At `x = 0` the linearised
    row `1 - p = 0` requires `p = 1`; `cmAF` recorded `p = -1/64` (the radius `1/64` excludes
    `p = 1`, so the real QP has no optimal answer there). `p2_se1` now applies
    `se1_request_or_floorExit` to the `cmCfgS` route, whose floor request takes the linearised
    step `p = 1` inside the radius `Δ = 1` (at the floor since `½ < ¾`). The old major T1' remains
    as a witness of `reject_floor_split` (`p2_reject`), labelled DEGENERATE in the module header
    and the README row.

## P2 review fix round, review fix 3, Lean side (2026-12-16; reviewed 2026-12-16)

30. **Review fix 3, Lean side: a non-finite optimal step is EXCLUDED BY ASSUMPTION (QP-15), not
    routed.** Decided 2026-12-16. The Lean prose said that routing treats a mis-sized and a non-finite
    answer alike (`QpOut` docstring) and the P1/P2 note said that "the zero test fails on a
    non-finite norm". Both overclaimed. The zero-step test (S:11439-11441) reads
    `step_norm = lpNorm<Infinity>` (S:11134), a `cwiseAbs().maxCoeff()` under Eigen's default
    `PropagateFast`, whose NaN semantics are undefined, and the optimal branch has no `allFinite`
    guard. So the code may take an optimal answer holding a NaN to the unjudged ZERO accept
    (S:11464-11466). The model reads such an answer as `p = none` (so `ZeroStep` is false); that
    reading was, at `ef0cc6796`, faithful only under QP-15, an [I] assumption and an open code
    defect (planned v0.2.1 guard), not a checked fact. QP-15 is enforced by code since `69dd2182c`
    ([R]; `demote_unusable_optimal_answer` at S:10893 at `907091f84`; correction 35). At
    `ef0cc6796` no QP path had been shown to return `optimal` with a NaN.
    Fixed, prose only (no statement, definition or proof changes): the `QpOut`, `QP_14` and
    `ZeroStep` docstrings (`SqpDriver.lean`), the `accept_has_step` docstring
    (`SqpDriverCases.lean`), the `GlobalizationProofs/README.md` P1 long-push row (QP-15 beside
    "size half on QP-2"), and `notes/sqp-driver-p1p2-statements.md` §3 (the long-push
    obligation) and its "carried" table (a QP-15 row). A grep for other claims that a
    non-finite optimal step is judged or rejected found none: `SqpQuadratic`'s "no judged
    acceptance ever reads a non-finite `pred_df`" is about judged acceptances only and stands.

## P1 model correction (decided 2026-12-16; reviewed 2026-12-16)

The P1 model was signed off at `0c1ffb925`. These four corrections were decided 2026-12-16, each
verified against the code at `ef0cc6796`, in one commit so the re-review can scope it.

31. **The latch on resume.** `resumeState` kept the requester's latch and ignored `o.latch`,
    while both exits write `latch := o.latch`. In the code the phase writes the requester's own
    `st`: the forwarder lambda captures `&st` (S:7906) and a nested callback stop sets
    `st.interrupted` and `st.stop_return_best` (S:7963-7966); an `Interrupted` sub-solve sets
    `st.interrupted` and `st.token_interrupt` (S:8328-8331). Only the two exits clear the latch
    (S:8378-8381, S:8764-8768, for a phase-terminal stop). The resume path S:8451-8503 writes none
    of the three fields, and S:8320-8321 says so ("on a resume the latch ends the solve at the
    restored point at the next boundary"). So the code resumes with the stop set and stops at the
    next C0 poll. Fix: `resumeState` writes `latch := o.latch`. No merge: `SubOut.latch` is the
    latch at the call's return (RS-15), which already contains whatever the requester held at
    entry (the writes are in place, and the callback's `stop_return_best` is an assignment, not an
    OR). Rows: RS-8, RS-15; the sheet's `SubOut.latch` comment.
32. **The continuation's candidate.** `Resto` (and `RestoOk` in `SqpDriverRun`) passed the
    requester's `cand` to the all-rows continuation. The code passes
    `RestorationCandidate{nullptr, nullptr}` (S:8414; "a measured candidate's bundle was consumed
    above"). Fix: `none`. Rows: RS-13; the sheet's `SubIn.cand` comment and `Resto` text.
33. **The continuation's budget refusal is unreachable; removed.** `restoStep` had
    `if RefuseBudget cfg s₁ then .refused s₁` before the continuation. R3's guard (S:8411)
    requires `iter + 1 + restoration_iters < eff_max_iter`. The recursive call refuses on budget
    iff `iter + 1 + restoration_iters ≥ eff_max_iter` (S:7206, 7245), with the same `iter` (passed
    at S:8414) and the same `restoration_iters`: every `fold_phase` of the first call (S:8010,
    8042, 8310) precedes S:8411, and nothing between S:8411 and S:7245 writes it (S:8413 writes
    `escapes_carry`, S:7200-7203 the three flags). In the model `s₁ = admitState s false o₁` has
    `s₁.iter = s.iter` and `s₁.spentResto = s.spentResto + o₁.spent`, `o₁.spent` being the first
    call's folded spend (RS-6), so `RefuseBudget cfg s₁` is exactly the code's recursive test, and
    R3's budget conjunct is its negation. Removal was cheap: only `restoStep_admitted`'s proof
    changed. Its first disjunct (`.refused (admitState s false o₁)`) was then never produced and
    has since been removed from the statement (cleanup after review). Every other proof re-closes unchanged.
    The budget conjunct is recorded in the bit `r3` (`SubOut.r3`, RS-13). RS-3's "Scope (P1
    correction)" note and correction 10 are corrected: the continuation's refusal was a dead
    path, and every model refusal returns the requester's state.
34. **B2's reduce refusal: covered by the stale branch, not an omission of the model.**
    `buildState` applies `haveSeed := s.haveSeed && !a.dropB` (and `eqb := a.eqbB`) only in the
    stale branch. The code's B2 reduce refusal (S:10202-10207: `refuse_equality_basis`,
    `drop_row_coordinate_carries`) sits in the B2 block S:10182-10208, which is not gated on
    `stale`. It cannot fire on a non-stale major. B2 needs `¬subproblem_data_finite(st.qp)`. That
    predicate reads `g`, `be`, `bi`, `H`, `Ae`, `Ai` (S:2954-2957), and only the builders and
    `eqb.basis.reduce` write those fields, inside the build (S:10158-10164, S:10196-10202). The
    tier bodies and `limit_subproblem_step` write only `lower`/`upper` (S:6990-6991).
    `stale := false` is written only at S:10170, and the S:10220 guard follows it in the same
    major. A non-finite subproblem there either ends the major terminally (HF certificate
    S:10227-10240, exit S:10245 onward) or rolls back with `stale := true` (S:10242 → S:9455).
    Every `x` move sets `stale` (S:8491, 9455, 9715, 12219) or ends the solve (restoration exits).
    So on a non-stale major the data already passed S:10220.
    The omission was in the documented reading, not in the definition: `Ans.eqbB`/`dropB` were
    documented as the B1 step only, which left B2's carry drop (read by `qpIn`) out of the model on
    a stale major. Fix (docstrings only; no definition changes): they are read as the build's net
    equality-basis effect, S:10131-10207, B2 included. EQ-2 and EQ-9 are updated, and
    correction 27's "not transcribed, upper bound" sentence is superseded. The EQ-9 (rebuild)
    clause still holds, because B2's refusal only clears `on`. The model's unconstrained `a.b2`
    still admits a B2 on a non-stale major with no drop. The code never takes that path, so the
    model only over-approximates there.

## Re-pin to the v0.2.1 release candidate (2026-12-17)

Pin note (2026-12-17): the anchors were computed at `f6d11276a`; `907091f84` is `f6d11276a` plus one comment-only commit (`switching_acceptance.h`:105-112, the same eight lines reworded, line count unchanged), so every anchor holds unchanged at `907091f84`.

35. **Re-pin `ef0cc6796` → `907091f84` (the v0.2.1 release candidate); no statement changed.**
    *REVIEWED 2026-12-18 (second independent review), with correction 36: re-checked
    mechanically, 2,610 old/new line pairs, consistent with the line map.*
    - **Method.** Every cited `file:line` range was classified by a script kept outside the
      repository. Scope: the docstrings of `GlobalizationProofs/SqpDriver*.lean`, the P1/P2 note,
      and the 15 sheets pinned at `ef0cc6796` (with `LINUX-WORKLIST.md` and the labels table's
      push-site and caller columns). From `git diff -U0 ef0cc6796 907091f84 -- <file>` each old
      line maps to its new line or into a changed hunk. Each range's text at `ef0cc6796` was then
      compared byte for byte with the text at the mapped lines.
    - **Result.** 849 distinct ranges: 102 unchanged (same lines, same bytes), 700 shifted (same
      bytes at new lines) and 47 changed. Every anchor now names its `907091f84` lines.
    - **Not re-anchored.** The dated records 1-34 above and the 2026-12-16 re-pin note in
      `qp-subproblem.md`. `Label.pushSite` (`SqpDriver.lean`) is a definition, not a docstring:
      its 22 values are re-pinned in a separate change that touches only definitions, with no
      statement change (correction 36). The push-site census itself is unchanged: `push_history(` still occurs
      at exactly 23 lines of S (S:9543 and the 22 sites S:9579 … 12074).
    - **Byte-identity with the delta analysis's pin.**
      `git diff --stat 69dd2182c 907091f84 -- src/sqp include/hven/detail/sqp include/hven/sqp src/qp include/hven/detail/qp`
      is empty.
    - **Abbreviated files.** Between the two pins, S, SI (the declarations of the three key-gated
      radius helpers), FH (comments only), FC (`reset`), QIA, QIAC, QPP (a comment), SOPT
      (comments), AES (a comment) and `qn_lift_bridge.cpp` changed. TRH, RH, EH, SOCH, SER,
      SO2H/SO2C, SST, OC, SVT, EB and `common_options.cpp` are byte-identical.
    - **The 47 changed ranges, by cause.**
      - **The answer guard**, which sits inside the QP oracle:
        - the tier bodies S:6330-7027, the walk solve S:7037-7082, the dispatch S:10418-10907
          and the cap retry S:10676-10781;
        - the verdict pipeline S:11616-11937 and the SOC micro-step S:11680-11866 with its
          solve S:11704-11728;
        - the IPQP fallback S:2483-2558;
        - the inexact rule QIA:1-311 and QIAC:151-173. Its refusal moved from inline code
          (QIAC:163-174 at `ef0cc6796`) to `take_back_qp_answer` (QIAC:170 → 242-293): the
          same `numError` with zeroed multipliers.
      - **`HVEN_TESTING`-only insertions:** `enter_restoration` S:7318-8903 and the phase
        S:7925-8139 (the lines inserted are S:8114-8120), and the seams S:10796-10886.
      - **The two experimental radius keys** `sqp.trust_region_shrink_to_step` and
        `sqp.trust_region_reset` (both default off):
        - the rollback S:9565-9605 (admission S:9566-9567, write S:9584);
        - the reject branch S:11954-12041 (floor test S:11997, shrink S:12035);
        - the commit S:12292-12400 (the `rollback.step_inf` arm S:12293 and
          `start_of_iteration_radius` S:12322);
        - the snapshot S:5452-5464 and the state defaults S:5122-5577;
        - the radius helpers S:12623-12629 and 12655-12659, with the new ones S:12631-12653
          between them;
        - the enclosing ranges of `run_major` S:9097-12080 and of the caller arm.
        Where an edited line was itself an anchor (S:9435, 9452, 11830, 11864 at
        `ef0cc6796`), the new anchor names the edited line (S:9567, 9584, 11997, 12035).
      - **`FunnelStrategy::reset`** clears `full_step_` and the last reject cause since
        `5b7da3e57` (FC:20-35; the funnel range FC:20-137). FH:417-473 differs in comments only.
    - **At the shipped defaults no definition or statement changes meaning.** The answer guard
      is inside the QP oracle, and the oracle relation already admits a `numError` answer with
      any `p`. Off both keys, `rejected_radius` is `shrunk_radius`, `rejection_hits_floor` is
      `shrink_hits_floor`, and `start_of_iteration_radius` is the identity (S:12631-12653).
      The model covers both keys at their defaults only, and does not model them. The
      docstrings of N1, N2, T1, T6, X1, T13, X2, `commitState`, `InitRadius`, `RB` and `Snap`
      say so. FP-1, FP-4, FP-5 and FP-18 state the key-gated forms, and FP-18's census gains
      S:6194 and S:12322.
    - **QP-15 and QP-2 are [R], enforced by code since `69dd2182c`.** `demote_unusable_optimal_answer` (S:10893)
      checks the major's answer after every producer. Every elastic rung is checked (S:2200,
      2202, 2218), `elastic_project` copies the checked rung's `head(n)` (SER:230), and the SOC
      answer is checked at S:11738. Both rows are rewritten: the "open code defect" status and
      the placeholder sentence are struck. The two ASSERTs stay as cross-checks, so the counts
      are unchanged (`qp-subproblem.md`: 15 rows, 14 assertable).
    - **Stale docstrings fixed.**
      - `QpOut`, `ZeroStep` and `QP_14` (`SqpDriver.lean`), and `accept_has_step` and
        `runMajor_cases` (`SqpDriverCases.lean`), no longer call QP-15 an open defect.
      - `Init` no longer says that `reset` leaves the full-step mode set.
      - The P1/P2 note §7 item 8 is closed.
    - **Audit.** No Lean definition or statement text changed in this step: each modified
      `.lean` file is identical to its parent once comments and docstrings are removed.
      `axioms.txt`, `qp-kernel-axioms.txt` and `globalization-axioms.txt` are byte-identical
      after the build.
36. **Two definition changes at the `907091f84` re-pin; no statement text changed.**
    - **`Label.pushSite`** (`SqpDriver.lean` §7) holds the 22 push-site lines of S at
      `907091f84`: 9579, 9635, 10165, 10179, 10370, 10408, 11209, 11224, 11253, 11343, 11408,
      11482, 11490, 11504, 11516, 11523, 11606, 12003, 12020, 12030, 12065, 12074. Each site
      moved with its line byte-identical (correction 35), and the order is unchanged.
      `Label.pushSite_sorted` and `Label.pushSite_injective` (`SqpDriverInvariants`) re-check.
    - **`FunnelSt.reset`** now sets `full := false`, as `FunnelStrategy::reset()` does since
      `5b7da3e57` (FC:33). The last reject cause the code also clears (FC:34) is not a
      `FunnelSt` field. No reachable state changes: `reset` runs only in `seedState` on a
      not-yet-started funnel, where `Init` and the mirror companion `fs.isSome → started`
      already give `funnel.full = false`. Every proof that unfolds `reset` re-checks
      (`mirror_step` and `mirror_reach` in `SqpDriverInvariants`, the `SqpDriverModel` and
      `SqpDriverP2Model` witnesses).
    - The audit files are byte-identical after the change.

## Independent review of the base sheets (2026-12-18)

An independent review of the base text of eight sheets (`model-evaluation.md`,
`linear-algebra.md`, `kkt-measurement.md`, `second-order-probe.md`, `soc-subproblem.md`,
`elastic-ladder.md`, `multiplier-proposals.md`, `environment.md`) signed off with 0 blocking
findings and thirteen riders. All are applied. Every anchor a rider cited was re-read at
`907091f84` before use; the corrections are listed below. One rider weakens one Lean definition
(correction 37); the others change sheet text, the worklist and two docstrings (comments only).
The eight sheet headers now read "REVIEWED 2026-12-18".

37. **EV-2 is restricted to values evaluations (the one Lean change; an assumption weakened).**
    - Old (`SqpDriver.lean` §6):
      `def EV_2 {σ : Sig} (O : Oracles σ) : Prop := ∀ k x v, O.ev k x v → v.finite = false → v.f = .nan`
    - New:
      `def EV_2 {σ : Sig} (O : Oracles σ) : Prop := ∀ k x v, O.ev k x v → v.finite = false → k = .values → v.f = .nan`
    - Why. The old form quantified over every `EvKind`, but the code forces `f := NaN` only in
      `trial_values` (S:2968-2977; on a caught `EvaluationError`, `unevaluable_bundle`,
      S:2980-2982). A refresh with a non-finite gradient leaves a finite `f` (AES:772); a refresh
      that throws sets `grad := NaN` and `all_finite := false` and leaves `f` (S:3008-3009);
      `trial_full` (S:2988-2996) forces nothing. So the old row was false for `.refresh` and
      `.full`.
    - Effect. None on any theorem: `AnsOk` invokes `O.ev` only at `.values` (`SqpDriver.lean`
      §14). The hypothesis `k = .values` is placed after `v.finite = false` so that the binder
      order is unchanged, and the one instance, `cm_contract` (`SqpDriverModel`), re-checks with
      its proof text unchanged. The definition's name is unchanged. Every proof re-checks;
      stripped of comments, `SqpDriver.lean` differs from its parent only in `EV_2`, and no other
      `.lean` file differs in code. `axioms.txt`, `qp-kernel-axioms.txt` and
      `globalization-axioms.txt` are byte-identical after the build.
    - Text: the `EV_2` docstring, row EV-2 of `model-evaluation.md`, and the P1/P2 and P3-P5
      notes where they state EV-2.
38. **The text riders, by sheet** (anchors at `907091f84`).
    - `model-evaluation.md`: the scope gains the slack-reset `trial_values` (S:11888 →
      S:13577); the signature is aligned with Lean (`Vals` has the opaque `bundle`, no `jacFin`;
      `EvKind` has no `hessianBuild`); EV-2 states the values-only form (correction 37) and its
      anchor is S:2968-2977 (was S:2967-2977); the old-form EV-8 ASSERT @ S:12365 misses the SOC
      commit and now points to P4-EV-8 @ S:12381.
    - `kkt-measurement.md`: KM-1 is [R] (the body S:720-803 and S:1289-1312 read: no model
      call); KM-2's bundle half is [R] (both measure paths reach S:743; S:744-750 sets the four
      readings to NaN; S:1302 re-takes `dual_sign` only when finite; the restoration read-back
      uses the same function, S:8205-8206). "A finite bundle gives a finite `h`" is NOT KM-2 (an
      l1 sum of finite entries can overflow, S:678-692); a resume's finite `h_r` follows from the
      resume gate (the feasible arm bounds every `\|cE_i\|` and positive `cI_j` by `feasTol`,
      S:8567; the reduction arm bounds `h_r` by `rrr · h_in`, S:8576), and the docstrings of `resumeState`
      (`SqpDriver.lean` §12) and `SqpDriverSr2` ("Tolerance gaps") now cite that. KM-2b (ASSERT
      after S:8486, the read-back) is added to the worklist. KM-5 states that after the B2
      projection (S:10324-10325, no re-measure) the judged `h_old` is the pre-projection one.
      The KM-4, KM-6 and REC-converged traces move from S:10179 (inside the exit branch
      S:10171-10179) to S:10171, before the exit test.
    - `environment.md`: the engine stop flag is the stop token's flag (S:12129,
      S:12661-12675), so ENV-2's "nowhere else on the major's path" was false. The token is also
      read through the flag at S:10414, 10627, 11106 (`abandon_stopped_qp` ends the solve as a token
      stop, S:10251), in the tier bodies (S:6456, 6791, 6857, 6862), the SSN warm grade (S:12877) and
      the IPQP certified fallback (S:2493). ENV-2, ENV-3, the scope and the `PollSite` text are
      restated; Lean is unaffected (`token`, `tokC`, `s1`..`s3` are independent Bools, an
      over-approximation). ENV-1: the `stop_return_best` write has no Lean counterpart
      (`pushLatch` updates only `intr`; `Latch.retBest` is never read or written). ENV-6: C0 ends
      at `x_k` except under `stopReturnBest` with a valid snapshot (S:12274-12275). ENV-8's trace
      moves to the four `enter_restoration` call sites (S:11228, 11498, 12014, 12052).
    - `elastic-ladder.md`: EL-1 lists `next_rung` (S:10948-10962), `st.qp` and the options among
      its inputs, and its trace recomputes each predicate before the test; EL-2's trace, which was
      near-tautological, now reads the `elastic_activations` delta; EL-3 names the quasi-Newton
      `predicted_decrease` (S:2402); EL-6 cites S:2417 and SER:225 (SI:922-933 is a doc comment)
      and its ASSERT moves from S:11268 (the usable branch, where it could never fail) to
      S:11110; EL-10 names the seams S:2209-2213, 2359-2364, 2388-2390; the signature is aligned
      with Lean's `LadReport` (`usable`, `weightExh`, `pE`, `proj`; no `status`, window or
      fallback input).
    - `linear-algebra.md`: the channel table names the QP diagnostic counters routing branches on
      (S:10921-10923, 10938-10945); LA-3 cites SO2C:1213-1291 and SO2C:1389-1395; LA-4 is NOT
      ASSERTABLE (a finite, in-box garbage step is undetectable, and the counters record only
      handled failures); LA-5's census gains S:2220, 1571, 1583, 1815 and 6946 (QP-8's and
      POL-5's ASSERT sites are subsets of it); LA-7 is recorded as not discharged by any model
      run.
    - `second-order-probe.md`: SO-1 is NOT ASSERTABLE, as the worklist already had it; SO-4 is
      restated: a base-point, Jacobian or Hessian evaluation failure gives `kEvaluationFailed`,
      while a probe value evaluation maps a throw or non-finite value to `+inf` (SO2C:218-221,
      1412-1414), which only drops the candidate; its UNIT is split accordingly.
    - `soc-subproblem.md`: SOC-8 cites the non-finite reject FC:51-55; the scope's demand that
      SOC-consuming theorems carry `¬ eqb.reduces` is withdrawn (no Lean file carries it; SOC-1,
      SOC-4 and SOC-5 hold on the reduced branch too; only SOC-2 is branch-specific); the
      signature notes that `SocAns` carries `ev`, so EV-2 is not available for the SOC trial.
    - `multiplier-proposals.md`: POL-5 points to LA-5's complete census.
    - Counts: `linear-algebra.md` 7 rows, 4 assertable, 3 not (was 5 and 2);
      `second-order-probe.md` 9 rows, 7 assertable, 2 not (was 8 and 1); total 133 rows, 118
      assertable, 15 not (was 120 and 13). No row was added or struck.
    - **Anchor corrections** found while applying the riders: EV-2's `f := NaN` block is
      S:2968-2977 (the sheet and the `EV_2` docstring had S:2967-2977); the stop read at S:2493 is
      in `certified_feasibility_fallback`, after its ladder run, not inside `run_elastic_ladder`;
      the catch for `NumericalFailure` and `std::exception` in SO2C is S:1389-1395 (not
      1389-1393); SO-4's `kEvaluationFailed` also covers the Hessian evaluations (SO2C:290-298,
      841-842, 880-881, 1112-1118), not only the base point and the Jacobians; the failed-QP
      line of the P1 consistency model's NOT-exercised list is `SqpDriverModel.lean`:60 (the list
      is lines 49-75), and the P2 and P3 models do exercise single failed QPs, though no run has
      every channel failing (LA-7).

**Not covered in depth by the review** (recorded here; the review makes no claim about them):
- EV-3's sentence on the NlpModel-level twins (S:616-642, S:559-614) and their use by the
  restoration's `resto_base` evaluations (S:8162, 8341);
- EV-5 beyond the catch at S:13467-13476;
- LA-3's call sites beyond the handlers (the review read where `kNumerical` is produced and
  caught, not every path into them);
- SO-2: whether `h0` (the base-point reading, SO2C `read_point`) and `h_escape` (the probe's
  `restoration_violation_l1`) are the same measure.

## Second independent review: the P1 revisions (2026-12-18)

A second independent review, of the P1 sheet revisions, the labels sheet and the worklist's P1
lines, at `3e9570a1b` against `907091f84`, signed off with 0 blocking findings. It was partial:
the worklist lines were sampled, about one third. Its eleven riders are applied (text only; no
`.lean` file changes); every anchor was re-read at `907091f84`, and the corrections of records
11-13 at their own pin `f651ed1f8`.

39. **The riders.**
    - **Full SHA.** The pin's full id in this file's header was not an object; it is
      `907091f846ec2e705a6e96b8f3b2799c239db94a`. A search of `proofs/lean` for every
      40-hex id found one other, the mathlib revision in `lakefile.toml`, which is a commit of the
      mathlib repository (left unchanged).
    - **QP-9's census** (`qp-subproblem.md`). The row's "census sites" were not the census; they
      now list every write site of the listed fields (S:5770, 5789-5796, 6190-6194, 7326-7404,
      9105, 9568, 9588, 9742-9745, 9766-9781, 10412, 10967-11000, 11194, 11203-11204,
      11403-11404, 11446, 11456-11457, 11531-11532, 11964-11965, 12035-12038, 12398-12399,
      12491-12492 added). The other `SolveState&` holder, `InterruptedSolveRecorder::state`
      (S:12115), is used only during exception unwinding and is out of scope. The worklist's
      static check also scans the tier bodies and `solve_with_walk` (S:6330-7027, 7037-7082), its
      field list is the row's (all of `rollback`, all of `st.resto`, `fs`), and the runtime
      snapshot is also compared on the dispatch's stop exit (S:10628), which `Major.stopDispatch`
      reads.
    - **EQ-7** (`equality-basis.md`) names `refuse_equality_basis` (S:4801; calls S:10264, 10299,
      10337) and the hand-off at S:11603; the worklist ASSERT covers S:10337.
    - **Status text.** The P1 revisions no longer "go into the P2 review" (this file's status
      line, the labels sheet's header); the P1/P2 note's §5 table no longer lists LA-4 as a
      non-negativity row; the Q4 hidden-state anchor is S:7059, where the engine is chosen (S:7058
      is a comment).
    - **Records 11-13** had wrong anchors at their own pin `f651ed1f8` (identical to `ef0cc6796`
      in S): 11 is S:11719-11721 and S:11726; 12 is S:11238 and S:11240; 13 is S:12224. Fixed in
      place with a dated note.
    - **The "Also here" paragraph** above: the sentence on the 22 push sites describes the labels
      sheet and now follows it.
    - **Labels sheet.** The rejection-run consequence of the `+∞/+∞` finding lists the exit
      test's other exits (S:10171-10173). The verdict-rewrite census behind `/SLACK_RESET` is [R]:
      `verdict` is initialized at S:11616 and written only at S:11658, 11839 and 11919.
    - **Worklist REC placement.** REC-eg moves to S:11079 (before the `Eg` test); REC-rung-in to
      S:10961, inside the `next_rung` lambda; REC-inbox covers the reads at S:10945, 11017
      (`Eg`) and S:11378 (`F1g`) as well as S:11434.
    - **Worklist checks.** LA-1 has an exact regex (a literal `Factor` matched
      `kFailureStepViolationFactor`, S:11388, and `kTrGrowFactor`, S:12318); ENV-2's S:8111-8112
      is named a token pass, not a read; LA-4's trace was already withdrawn (correction 38).
    - **The NOT ASSERTABLE list** in the worklist now has FP-11 (its sheet marks it so) and SO-1
      (NOT ASSERTABLE on its sheet since correction 38): 15 rows, this file's total; the earlier
      13 matched only by coincidence. The counts are unchanged by this review.
    - **Tags.** The P1 sheet revisions (`qp-subproblem.md`, `restoration-subsolve.md`,
      `equality-basis.md`, `floating-point.md` headers) and the labels sheet's sections from
      "Exhaustiveness" through the "Finding" are REVIEWED 2026-12-18. The worklist's P1 lines
      are "sampled 2026-12-18 (about one third)". Corrections 35 and 36 are REVIEWED 2026-12-18:
      the review re-checked them mechanically, 2,610 old/new line pairs, consistent with the line
      map.

**Not covered by the second review** (recorded here; no claim is made about them):
- the labels sheet's "Purpose" and its "Contract rows ↔ labels" cross-reference (prose);
- a full audit of condition C1 against every P2 theorem;
- the meaning of the re-pinned anchors outside S, beyond spot reads;
- the two thirds of the worklist's P1 lines that were not sampled.

## Bounds re-pin to `af040ad00`: statements under review (2026-12-18)

40. **Re-pin `907091f84` → `af040ad00` (the bounds change `d172481b1` and its two follow-ups), statements first; UNREVIEWED (bounds re-pin statements, 2026-12-18).** Four code commits project
    every trial point onto the variable box, refuse a QP answer whose step projects to zero
    unless the convergence test passes with its prices (the probe), floor the funnel at the
    restoration resume (`admit_restored_point`), project the warm start, and put the
    second-order check's points on the box. The statements are
    `notes/sqp-bounds-repin-statements.md`, in three parts: A, the funnel floor; B, the exact box;
    C, the refusal, the probe and the zero step. **Part C is expected to change within v0.2.2**: the
    refusal's terminal routing and the failure-step offer's raw gate are deferred to a later v0.2.2
    termination item. Parts A and B name no Part C definition (the note's §D.1).
    - **Proof state (2026-12-18).** The statements of Parts A and B are REVIEWED (statements).
      Part A is PROVED (its proofs reviewed). Part B is PROVED at its landing, proofs pending spot
      review: the projected step, the exact box at every commit and along every run from an
      in-box start, Rg-B2, the restated commit and evaluation points; `exact_box_refuted_at_F1` is
      retired (restated as the historical `exact_box_refuted_at_F1_v021`), `failureStep_inBoxTol`
      renamed `failureStep_inBox_exact`, and `hq : QP_14 O` dropped as unused from every statement
      that threaded it (the note's Appendix E.B). Part C is held. (This bullet first read "No
      `.lean` file changes; nothing here is proved", the state of the statements-first rounds.)
    - **Rows added** (each tagged UNREVIEWED (bounds re-pin statements, 2026-12-18)): QP-10b, QP-16, QP-17 (`qp-subproblem.md`); EV-10, a named
      hypothesis that is not a code fact (`model-evaluation.md`); KM-7 (`kkt-measurement.md`);
      EL-11 (`elastic-ladder.md`; the name EL-7 was taken); RS-23 (`restoration-subsolve.md`);
      BX-3′, BX-4′, BX-6, BX-7, BX-8 (`box.md`; BX-8 from the fix round); with their lines in
      `LINUX-WORKLIST.md`.
    - **Rows re-pinned with a dated note** (the earlier text kept as the `907091f84` reading):
      QP-3, QP-5, QP-10, QP-14, EL-1, EL-5, SOC-5, SOC-6, RS-8, RS-19, EV-8, EQ-5, SO-3, BX-1..BX-5;
      the worklist item P4-RG-B2; FP-6 (`floating-point.md`, and its worklist line), whose stale
      trace bound "`≤ feasibility_tol` after F1" is resolved at the final pin: every committed
      point lies in the box exactly, so the trace asserts `box_violation_inf(x) = 0` from an in-box
      start (an off-box start under `project_start_point = false` stays where it is until a step
      moves it).
    - **Every other row keeps pin `907091f84`.**
    - **The final pin is `af040ad00`; the final anchor pass is done** (fix round, 2026-12-18).
      `c643734d2` (comments, counter text, a one-ulp test check) and `af040ad00` (the probe-pass
      counter `sqp.box_projection_converged_steps`, id 51; the large tier of the second-order
      check holds the strong and held-weak coordinates, and `box_differenced_hv` validates its
      argument sizes; the refused certified fallback's ladder row built unusable, a field no code
      decides on; the CHANGELOG's off-box-start sentence) follow `d172481b1`; no model fact moves.
      Line map, verified line by line over both files (every line equal to its image except the
      four changed lines): an `sqp_solver.cpp` anchor `n` of `d172481b1` is `n` up to 11076,
      `n + 5` for 11077-11085, `n + 7` for 11086-11359 and `n + 9` from 11360; a
      `second_order_certificate.cpp` anchor is `n` up to 1135, `n + 9` for 1136-1422 and `n + 16`
      after; `experimental_counter_registry.h` gains five lines after its line 290. Every anchor
      of the note and every row and worklist line marked for this re-pin is at `af040ad00`
      (the contract sheets were converted by this map in a follow-up of the fix round: 37 rows and
      lines, 148 anchors moved, only anchors attributed to the re-pin, each checked against the
      line it cites at `af040ad00`; BX-1's and BX-5's notes, which deferred their `S:` anchors to
      this pass, now give them; on a line that also quotes
      the `907091f84` reading, the re-pin note says its anchors are at `af040ad00` and the rest is
      the `907091f84` reading). SO-3's re-pin note also states the held-weak coordinates and the
      size check, and QP-16 the new counter.
    - **Fix round 2026-12-18 after statement review** (the statement review returned SIGNOFF no):
      blockers A1 (`resumeStep_reductionArm` and `_runLS` retired, the floored forms and
      `reduction_theorem1_floor` added, the `sr2_tail_*` theorems re-routed), A2
      (`HvenCritRun.r_coh'` floored, `extract_hvenCritRun` changed in meaning), B1
      (`stepP_inStep` gains `hne`), B2 (the `.f1` arm of `finish`), B3 (BX-8; the Cases lemmas,
      `p5_reject`, `prefix_core`, `trialVal`, `predVal` on the projected `pred`), B4 (`ConformAt`
      on the recorded trial point; the zero-step lemmas restated in Part B), B5 (the F1 witness
      rebuilt on a partially clamped step) and the Part C quarantine note applied; riders 1-8
      applied (the trimmed `hκ`, the `hmem` docstrings, the Eq. (13)-only relabels and the
      re-anchored `HvenResume`, BX-6 on every committed point, `rgB2_reach`, the walk anchor
      closed, QP-10 in the note's counts, the counts redone); a witness of an ACTIVE floor
      planned; the edit list of the Lean tree derived by grep and closed under consumers (the
      note's §E: 481 declarations, 55 changed, 49 changed in meaning, 112 proof-only, 3 retired);
      the code pin moved to `af040ad00` with the final anchor pass. Still UNREVIEWED; a scoped
      re-review of the added and restated items follows.
    - **Open decisions recorded, not resolved**: a refusal at a feasible, non-stationary point
      ends the solve (C1); the two elastic refusal routes disagree below `feasibility_tol`, and a
      refused answer can enter the elastic route at any `h` through a certificate row refusal
      (C2); the failure-step offer gates on the raw step (C3).
41. **The certified exit of the restoration read the wrong status (2026-12-22); REVIEWED.** The
    exit writes keep the restored point on a certified infeasible verdict, else only if it is no
    worse than the entry point (RS-11). The code tests the status that the parent reports,
    `st.resto.status == kInfeasible && infeasibility_certified` (S:8877). `exitState` had
    `o.status = .infeasible ∧ o.certified = true`, but `SubOut.status` is the status of the
    SUB-SOLVE, which is `kOptimal` in that case: only its arm writes `kInfeasible` and the certified
    flag (RS-9). So a certified point that is worse than the entry point was reverted in the model
    and is kept by the code. **The code is right, the model was wrong.** Now `o.status = .optimal ∧
    o.certified = true`. The test is the same at `22b0d355d`. No theorem became false and no
    statement text changed; the statements that contain `exitState` or `restoStep` change in
    meaning with it. Lean: `exitState_certified`, and an example with three rows on which the two
    exits end at different points (`certified_exit_differs`, `certified_can_be_worse`), in the new
    module `SqpDriverRestoExit`. Row: RS-11.
    After the review (2026-12-22, one automated reader) the field `certified` is described as the
    code writes it: the flag also needs a claim and no refutation by the second-order check. The
    sheet had named one factor of it only. The model does not enforce this: `exitState` keeps an
    answer that is `optimal` and certified without a claim. The code has no such answer, so the
    model allows more than the code there.
42. **RS-10 after a decided change (2026-12-22); REVIEWED, with the changes named at the end. This
    describes the code AFTER a change that is decided and not merged yet; at the pins of the sheet
    the code has one flag.** Today `kkt_r.finite` covers the constraints and the objective, and
    every answer that is not finite takes the non-finite exit. After the change there are two
    flags: `rowsFin`, the `finite` of the measurement in which a missing `f` or gradient is
    replaced by 0 (the constraints, their Jacobians, the row multipliers and the gradient of the
    Lagrangian formed there), and `objFin` (`f` and its gradient). Today's flag is their
    conjunction. An overflow of the Lagrangian sum belongs to `rowsFin`, so such a point ends as
    it does today. The non-finite exit is taken if the point or `rowsFin` fails, or if only
    `objFin` fails and the phase does not claim infeasibility (`NonFinExit`, `Claims`). With a
    claim the exit is the general one: whether a point is infeasible is read from the constraints
    alone. The resume needs both flags; the second run over all rows needs `rowsFin` of the first
    answer only. That the second run follows although the first answer misses the objective is a
    choice of this project; today such a case ends in the non-finite exit. The model has the new
    rule since this item. If both flags are true or `rowsFin` is false, nothing changes (for the
    first case `nonFinExit_of_objFin`). `exitState` takes the options as an argument, because the
    claim reads the feasibility tolerance; the theorems that name it change only in this argument,
    and `exitState_certified` now asks for an answer that does not take the non-finite exit. No
    theorem is retired. The lines of the new code are to be read off the commit that makes the
    change, and the rows re-pinned to it. Rows: RS-7, RS-9, RS-10, RS-11, RS-13, RS-15, RS-18,
    KM-2 (its read-back half), and the worklist items RS-10 and KM-2b; RS-8 and RS-22 are
    unchanged. The model does not tie the certified bit to a claim (item 41). Changed after the
    review (2026-12-22, one automated reader): the definition of `rowsFin`, the notes at KM-2 and
    KM-2b, the remarks "not merged yet" in the model, and the choice about the second run, all
    asked for by the reader; `resumed_finite` in a stronger form, and other entry multipliers in
    `missing_objective_exits`, both suggested by the reader. The reader has read the final form
    too and asked for one more sentence at KM-2, which is there now.

---

# Oracle contract sheets: IPM driver model

Status: **REVIEWED 2026-12-17** (with the P1 proofs). Code pin `907091f84` (re-anchored 2026-12-17 from `d1b883faf`, itself re-pinned from `f651ed1f8`: the six sheets, the P1 statements and the labels file; the re-anchor is recorded below), same column meanings, same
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
| [ipm-trial-evaluation.md](ipm-trial-evaluation.md) | `TrialEv` (O-1 at trial points): ladder, SOC and soft trials | 11 (of 12 ids) | 10 | 1 |
| [ipm-kkt-direction.md](ipm-kkt-direction.md) | `Dir` (O-2/O-3): factorization outcome, step solve, SOC back-solve | 12 (of 12 ids) | 11 | 1 |
| [ipm-barrier-governor.md](ipm-barrier-governor.md) | `Gov` (O-4): μ and the μ-event bit | 9 (of 10 ids) | 9 | 0 |
| [ipm-soc-subproblem.md](ipm-soc-subproblem.md) | `Soc`: the SOC link's oracle answers | 8 (of 11 ids) | 7 | 1 |
| [ipm-dispatch-predicates.md](ipm-dispatch-predicates.md) | restoration interface + the dispatch's reads | 13 (of 13 ids) | 13 | 0 |
| [ipm-floating-point.md](ipm-floating-point.md) | the ladder's, the cap's and the acceptance test's own arithmetic | 13 (of 14 ids) | 9 | 4 |
| [ipm-driver-v021-hypotheses.md](ipm-driver-v021-hypotheses.md) | not an oracle: the [EMPIRICAL] hypotheses of the v0.2.1 statements (a)–(c) and their tail schemas (added 2026-12-17; not in the total) | 6 | 3 | 3 |
| **Total** | | **66 (of 72 ids)** | **59** | **7** |

Counts at `907091f84` (unchanged from `d1b883faf`; the six sheets re-pinned 2026-12-17): live rows; the other 6 ids are 3
OBSOLETE and 3 SUPERSEDED one-liners (each sheet's triage).

Also here: [ipm-driver-conformance-labels.md](ipm-driver-conformance-labels.md), condition 1's
LABEL/guard table for the P1 constructors (69 ids, 64 live).

## Conventions (IPM)

File abbreviations, all at `907091f84` (paths unchanged from `f651ed1f8`). The approved design (`ipm-driver-transition-design.md`)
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
  ladder (IG:1135-1137 at `907091f84`) is out of P1, as the design scopes it.
- Restoration is a set of **reads** in P1 (active, nested, entries, entry_permitted) and an
  `enter`/`resume` event on the acceptance state. The restoration iterations themselves are P2.
- `accTest`, `ladder`, `chainRun` and `dispatch` are **transcribed** (not oracles); their state
  is threaded. Nondeterminism lives only in the oracle answers (`Rung`, `SocCorr`, the `Dir`
  outcome bits, the μ-event bit, the dispatch's restoration reads).

## Re-anchor to `907091f84` (2026-12-17)

Pin note (2026-12-17): the anchors were computed at `f6d11276a`; `907091f84` is `f6d11276a` plus one comment-only commit (`switching_acceptance.h`:105-112, the same eight lines reworded, line count unchanged), so every anchor holds unchanged at `907091f84`.

Every IPM code anchor of the sheets, the labels file, the P1 statements, the v0.2.1 statements,
their hypotheses sheet and the Lean modules `IpmDriverModel`, `IpmDriverStep`,
`IpmDriverModelProofs`, `IpmDriverStepProofs`, `IpmV021Barrier`, `IpmV021Positivity` and
`IpmV021Conform` was moved from `d1b883faf` to `907091f84`, the 0.2.1 release candidate. The
IPM code differs by `git diff d1b883faf 907091f84 -- src/ipm include/hven/detail/ipm
include/hven/detail/barrier` (CI fixes; `62980eda2` the rollback restores `slack_relaxation_`;
`59a035b63` the soft test runs at the step's barrier parameter under `ipm.line_search_alpha_min`;
`15df022b0` the watchdog revert and cancel restore the relaxation vector; `c0c9f163f` comments,
the stale "default off" ones included), plus `include/hven/detail/core/experimental_registry.h`
(the key's description) and `CHANGELOG.md`. Line numbers were mapped through the diff's hunks;
every line outside a hunk maps to an identical line (checked for all 16,545 such lines of the ten
cited files that changed). Each cited range was classified: **unchanged** (same lines, same
text), **shifted** (same text, new numbers), **changed** (a hunk inside the range; re-read).
Counts, over 2,186 citations (842 distinct ranges; a list continued onto the next line or past
a parenthesis counted with its file): 378 unchanged (151 ranges), 1,713 shifted (654), 95 changed
(37). Files cited that did not change (SA, FA, FU, ISOC, IRS, OPT, OCI, MG, …)
keep their numbers. The changed ranges, by what changed:

- **Comments only** (meaning unchanged): BM:100-125 (`kSlackMove` a `constexpr`, the same value
  `2^-39`); IG:1121-1336, 1157-1216, 1177-1216, 1181-1183 and IS:3733-3735, 3742-3743 (the stale
  "default off" comments, now fixed; also IS:3745-3746); IS:2188-2322, 2218-2322, 2229-2318 (a comment in
  `try_soft_feasibility_step`); REG:136-299 (the key's description).
- **The rollback restores the relaxation vector** (F3, `62980eda2`): IS:3904-3963, 3905-3967,
  3940-3963, 3950-3963 (the restore, IS:3958-3962), IS:6374-6388, 6374-6383 (the commit clears the
  copy's flag, IS:6375), IS:6444-6496, 6450-6496, 6480-6496 (the commit's relaxation run saves the
  copy before it relaxes, IS:6485-6491). `capCommit`, `capRollback` and the relaxation run's
  arithmetic are unchanged: no P1 or (b)/(c) statement reads the relaxation vector's copies.
- **The watchdog revert and cancel restore it** (F3 widened, `15df022b0`): IG:1623-2183,
  1623-2182 (the chain), IG:1952-1966, 1952-1970 (arming clears the saved flag, IG:1964),
  IG:1951-2026 (the watchdog, H-C-PATHS), IG:1985-2010 (the revert restores, IG:2006), IG:2016-2031 (the cancel restores, IG:2027;
  `restore_slack_relaxation` IG:2033-2043), WD:209-225, 217-225 (`reset()` drops the copy).
  `chainRun`'s arms and the watchdog machine are unchanged.
- **The soft test's barrier parameter** (F4, `59a035b63`): IS:5619-6401, 5732-6135, 6003-6118,
  6022-6118, 6048-6072, 6049-6072, 6055-6064. Under the key the soft step's two primal-dual errors
  are taken at `soft_mu` = `step_mu` while the governor is in monotone mode (always in scope),
  where `d1b883faf` read `eval_mu` (TE-10 updated). The dispatch's arms are unchanged;
  `DispIn.softReduced` is an oracle bit, so no statement changes.

No theorem statement changed. Findings F3 and F4 (`../notes/ipm-driver-v021-statements.md`) are
recorded as fixed at the pin.

## IPM design corrections found while writing P0

Each needs a one-line fix in `ipm-driver-transition-design.md` (or in the cited Lean docstring)
before P1 transcribes the affected constructor. Details are in the sheets and the statements note.

1. **IC-1(a) wording (IpmConformed, not the design).** At an exhaustion commit no trial in the
   iteration was un-evaluable: any absorbed `EvaluationError` (main ladder, SOC seed or
   accumulation, SOC and extended inner ladders) diverts the `kAcceptAsIs` arm to the
   un-evaluable dispatch (IS:4811) and α := 0. So with extended backtracking on, the committed
   point was evaluated and **rejected**, not "rejected, or un-evaluable" (IpmConformed.lean:35, 173,
   195, 214). The design (§3.4, §8 F-1) already says "tested and rejected".
   **At `907091f84` (re-anchored from `d1b883faf`): obsolete.** Under `ipm.line_search_alpha_min` an exhausted ladder commits nothing (α := 0, IS:5926-5968) and extended backtracking is inert (IG:1867-1868), so no exhaustion commit exists; the merged `Commit` (no `commitFb`) covers the rule.
2. **Phantom registration (design §1.6.B, §3.1).** On `kkt_exhausted ∧ GoodStep` the ladder runs
   (IS:4616-4643) and may register an accept in the acceptance state before IS:4657-4658 forces
   the verdict false; `inertiaRecenter`/`inertiaEntry` do not undo it. The design's breaker list
   for IU-3 (§3.1, "proved complete") misses it. RULE-LEVEL witness stated in P1.
   **At `907091f84` (re-anchored from `d1b883faf`): still applies, re-anchored.** The ladder on `exhausted ∧ GoodStep` (IS:5574-5609, now with its first-trial corrections, IG:1313-1330) can register an accept before IS:5642-5643 forces the verdict false (KD-6).
3. **IF-1 epoch accounting (design §3.2).** A resume that finds `init = false` (F-2) restores the
   stashed reset counter and the next test zeroes it again: an epoch opening the design's list
   (phase, μ-event, Enter) does not contain. The bound `5·(1 + E_μ + Mr) + R` survives because the
   wipe can be charged to the episode's last reset, which made no test (the P1 credit invariant).
   **At `907091f84` (re-anchored from `d1b883faf`): obsolete.** Under the key the filter's clear budget is the phase's and survives μ-events (IG:2573-2575, 2592-2593; SA:213-215), and a resume restores θ_min/θ_max with their flag (SA:197-203); the epoch list and the bound must be re-derived, with returning nested phases outside `Mr` (DP-1).
4. **Un-evaluable rungs (design §1.4).** `L.rungUneval` also sets `first_rejection_iter` (IG:1062)
   but never `theta_at_first_rejection`; an un-evaluable rung 0 therefore disables SOC
   (ISOC:49-56).
   **At `907091f84` (re-anchored from `d1b883faf`): still applies, re-anchored.** IG:1254-1255 set `first_rejection_iter` and never `theta_at_first_rejection`; ISOC:49-56. Now also the merged `no_soc_after_eval_error`.
5. **Entry-counter anchors (design §3.2).** `entries_` also increments at IG:2551 (the nested
   strategy's base `enter_restoration`, not called by the driver: IS:1542-1591) and is zeroed at
   IG:2511 and IG:2578.
   **At `907091f84` (re-anchored from `d1b883faf`): still applies, re-anchored.** Increments IG:3217, 3268, 3397; zeroed IG:3227, 3295; a `returned_` count (IG:3228, 3296; IS:2041) is subtracted by the budget under the key (DP-3).
6. **SOC ignores the post-rollback cap (design §1.6.B).** SOC corrections are FTB-scaled only
   (IG:1475-1478); the step cap of IS:4616-4632 is not re-applied, so a SOC commit can be longer
   than the cap a rollback imposed. Candidate finding, reproduce first.
   **At `907091f84` (re-anchored from `d1b883faf`): obsolete.** Under the key no correction runs on a capped iteration: the capped path bypasses `compute_step` (IS:5574-5595; IG:1106-1112, 1313-1314) and the chain's SOC link is inert (IG:1632-1633) (KD-8).
7. **F-9, new: the filter's restoration exit reads a restoration-phase φ.** `cur.objective` is
   `φ_l1` (nested) or `φ_prox` (proximal) while active (IS:3545-3547, 3628-3629; IS:1410), and the
   filter's `is_infeasibility_sufficiently_reduced` compares `φ = objective + auxiliary` against
   the true-objective stash and reference (IG:2196-2218). The IS:3546 comment "the exit test
   reads only infeasibility" holds for the funnel (IG:1977-1979) only. HELD-phase consumer.
   **At `907091f84` (re-anchored from `d1b883faf`): still applies to the proximal switch only, re-anchored.** `cur.objective = φ_prox` (IS:4318-4321) meets the filter's exit test (IS:4385-4386; IG:2756-2795); the nested return now reads the original problem's measures (IS:4258-4261).
8. **Soft step without evaluation.** `try_soft_feasibility_step` returns true without evaluating
   the trial when the current primal-dual error is exactly 0 (IS:1884-1885), so `softStep` can
   commit an unevaluated point. Minor.
   **At `907091f84` (re-anchored from `d1b883faf`): obsolete.** Under the key `curr_pd = 0` no longer short-circuits: the trial is evaluated and tested (IS:2264; TE-10).
9. **FP regime (design §7.3).** Release builds default to `HVEN_FP_MODE=SAFER_FAST`
   (`-ffast-math -fno-finite-math-only`, CML:125, CMK:286-293, 303); "identical
   `XSL + α·DXSL` arithmetic on the trial and commit sides" is codegen-dependent (contraction).
   See `ipm-floating-point.md`.
   **At `907091f84` (re-anchored from `d1b883faf`): still applies.** CML:125, CMK:286-293, 303 are unchanged.
10. **No numerics after the governor (design §1.6.D `muUpdate.noNumerics`).** When the dense step
   guard's re-run is what leaves no numerics (IS:4501-4504), the governor has already run
   (IS:4395-4415): μ may have moved and a μ-event reset may have fired, unlike the design's
   "kkt_no_numerics → μ unchanged" (KD-4).
   **At `907091f84` (re-anchored from `d1b883faf`): still applies, re-anchored.** A re-run of any of the three guards (IS:5344-5420) can leave no numerics after the governor ran (IS:5136-5190) and after a μ-event reset (IS:5287-5290) (KD-4).

# Contract sheet: linear algebra and factorization outcomes, where the driver branches on them

Code pin `ef0cc6796`. UNREVIEWED (P0). Abbreviations are in `README.md`.

## Scope

Design §4 says linear algebra is "not modelled separately". This sheet makes that precise. It
lists every place a factorization or decomposition outcome can change the major's path, and the
oracle field it arrives through. **Finding [R, grep-level]:** `run_major` (S:8965-11909) and its
caller arm (S:11979-12421) contain no branch on a raw factorization or inertia status. Every
linear-algebra outcome arrives through one of these:

| Channel | Oracle that carries it | Where the driver branches |
|---|---|---|
| a QP status (`numError`, `iterLimit`, refused `inexact`) | `Qp`, `Soc`, `Lad` | §1.5.d-f routing |
| an optional proposal (`none` on factorization failure) | `Pol` | S:9954 (polish), S:13230-13237 (Hessian-free) |
| `SecondOrderOutcome::kLimited` (`kNumerical`) | `SO` | the escape loop exit, S:8296-8298 |
| an equality-basis refusal, hand-off or split change | `EqbSt` | S:10131-10169, 10851-10855, 11541-11549, 12165-12168, 12197-12201 |
| the `factorizations` counter | every oracle's `work` | `work_exhausted` (S:10001-10002), polish/HF budget gates (S:9941-9943, 13218-13221), the SO `factorizations_left` (S:8156-8159) |

So there is **no separate linear-algebra oracle** in the Lean signature. The rows below
constrain how the channels above may carry such outcomes.

## Lean signature (text, not compiled)

```lean
-- No standalone relation. LA outcomes are fields of other oracles' outputs:
--   QpOut.status, SocOut.status, LadReport.usable / status   (qp-subproblem / soc / elastic)
--   PolOut = Option (Vec me × Vec mi)                          (multiplier-proposals)
--   SoOut.outcome = limited .numerical                         (second-order-probe)
--   EqbStep effects                                            (equality-basis)
--   work : ℕ × ℕ  (factorizations)                             (all of the above)
```

## C++ anchors (verified at `ef0cc6796`)

- `run_major` S:8965-11909 and the caller arm S:11979-12421: searched for factorization/inertia
  branches (none found outside counter accumulation).
- `polish_stationarity_multipliers` call: S:9948-9952. Hessian-free certificate: S:13201-13257.
- SO: SO2H:112-137 (`kNumerical` at SO2H:121). Equality basis: `equality_basis.h:100-113` (`kLift`,
  `kCertificate` refusal causes).

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| LA-1 | **No direct branch.** The driver's major (S:8965-11909) and caller arm (S:11979-12421) never branch on a factorization or inertia status. Every such outcome reaches routing only through the five channels in the table above. [R, grep-level census] | S:8965-12421 | yes: a **static check**, a grep in CI for `Factor`/`inertia`/`LinearStatus` identifiers inside `run_major` outside `counters.` accumulation; re-run on each re-pin | the P1 signature choice (no LA oracle); the faithfulness review |
| LA-2 | **An LA failure in a proposal can only remove an adoption.** `Pol` returning `none` (a failed factorization included) leaves `converged := false` for polish (S:9970-9984), or skips T5 for the Hessian-free path (S:13230-13237). A failed factorization can never create a convergence or a certificate, because adoption re-measures the KKT test (S:9954-9966, 13232-13246). [R] | S:9954-9984, 13230-13250 | yes: **UNIT** with a `dense_policy` that forces factorization failure: expect no adoption and `stationarity_polish_adoptions` unchanged | T2 (converged), T5 |
| LA-3 | **An SO decomposition failure is never a refutation.** `kNumerical` yields `kLimited`, never `kRefuted` (SO2H:121, 180-183). In the escape loop, `kLimited` ends the loop with the first-order verdict standing (S:8296-8298). [R] | SO2H:121, 180-183; S:8296-8298 | yes: **UNIT** through `second_order_certificate_testing.h`, injecting a decomposition failure and expecting `kLimited/kNumerical` | `restoration-subsolve.md` RS-12 (escape bound); SO-4 |
| LA-4 | **A QP factorization failure is a non-optimal status.** A factorization failure inside the walk/SSN/IPQP surfaces as `numError` (or a refused `inexact`, which becomes `numError`, QIAC:163-174) or `iterLimit`. It never surfaces as `optimal` with garbage `p`. [I: engine internals not read; the QIA banner states the refused route] | QIA:46-49; QIAC:163-174 | yes: **TRACE**: the replay checks that each major whose QP counters show a failed factorization (`dense_singular_refactors`, `dense_shifted_terminations` > 0) and status `optimal` also satisfies QP-3 | design §1.5.e routing; QP-3 |
| LA-5 | **The factorization counter is monotone.** Each channel adds a non-negative count (S:10441, 10586, 11593, 9952, 13234, 8194; the restoration fold S:7588). [I: non-negativity of each addend] | S:7588, 8194, 9952, 10441, 10586, 11593, 13234 | yes: **ASSERT** that each addend is `>= 0` at those lines | T4 `work_exhausted` absorbing (with QP-8) |
| LA-6 | **Backend nondeterminism is admitted.** MKL Pardiso (Linux) and Apple Accelerate (macOS) may produce different pivots, inertia verdicts and hence different channel outputs on the same input. The model's relations admit every such output, so a conformance replay on Linux says nothing about the Mac's trajectory. [I] | `hven/linear/` backends (not read for this sheet) | **NOT ASSERTABLE**: a claim about the relation's width, not about one run. Recorded so that no theorem cites a Linux replay as evidence for a Mac trajectory. Never fabricate Apple values (CLAUDE.md §6). | conformance replay scope (labels file) |
| LA-7 | **No promise of success or of a stable inertia verdict.** The model must survive every channel reporting failure at every major. [I] | — | **NOT ASSERTABLE**: universal over runs; it is the content of the NOT-promised list made into a modelling obligation. P1's consistency model must include an all-failure run. | rule 5 consistency model |

**Counts: 7 rows. 5 assertable, 2 not assertable.**

## NOT promised (condition 4)

- **Factorizations succeed**, or succeed eventually.
- **Inertia verdicts are correct.** The QP's second-order labels are report-only
  (QIA:196-221, `kCertified` never produced at 0.2.0).
- **The backends agree** (LA-6), bit-identically or otherwise.
- **The equality basis's rank decision is exact rank.** EB:21-47 states it is numerical rank at
  declared thresholds.
- **A finite number of factorizations per major.** Each oracle's `work` is a natural, but no bound
  is promised. Only the `max_factorizations` option (a T4 guard) bounds it.

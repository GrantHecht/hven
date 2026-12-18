# Contract sheet: linear algebra and factorization outcomes, where the driver branches on them

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README "Independent review of the base sheets"). Abbreviations are in `README.md`.

## Scope

Design §4 says linear algebra is "not modelled separately". This sheet makes that precise. It
lists every place a factorization or decomposition outcome can change the major's path, and the
oracle field it arrives through. **Finding [R, grep-level]:** `run_major` (S:9097-12080) and its
caller arm (S:12150-12596) contain no branch on a raw factorization or inertia status. Every
linear-algebra outcome arrives through one of these:

| Channel | Oracle that carries it | Where the driver branches |
|---|---|---|
| a QP status (`numError`, `iterLimit`, refused `inexact`), and the QP diagnostic counters routing branches on: `dep_blocker_terminations`, `zero_motion_cap_hits`, `dep_certificate_rejections`, `certificate_bound_refusals`, `certificate_row_refusals` (named 2026-12-18 at the review) | `Qp`, `Soc`, `Lad` | §1.5.d-f routing; the counters at S:10921-10923, 10938-10945 (`Eg`), S:10958-10959 (`next_rung`) and S:11376-11377 (F1) |
| an optional proposal (`none` on factorization failure) | `Pol` | S:10086 (polish), S:13435-13442 (Hessian-free) |
| `SecondOrderOutcome::kLimited` (`kNumerical`) | `SO` | the escape loop exit, S:8428-8430 |
| an equality-basis refusal, hand-off or split change | `EqbSt` | S:10263-10301, 11002-11006, 11692-11700, 12340-12343, 12372-12376 |
| the `factorizations` counter | every oracle's `work` | `work_exhausted` (S:10133-10134), polish/HF budget gates (S:10073-10075, 13423-13426), the SO `factorizations_left` (S:8288-8291) |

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

## C++ anchors (verified at `907091f84`)

- `run_major` S:9097-12080 and the caller arm S:12150-12596: searched for factorization/inertia
  branches (none found outside counter accumulation).
- `polish_stationarity_multipliers` call: S:10080-10084. Hessian-free certificate: S:13406-13462.
- SO: SO2H:112-137 (`kNumerical` at SO2H:121). Equality basis: `equality_basis.h:100-113` (`kLift`,
  `kCertificate` refusal causes).

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| LA-1 | **No direct branch.** The driver's major (S:9097-12080) and caller arm (S:12150-12596) never branch on a factorization or inertia status. Every such outcome reaches routing only through the five channels in the table above. [R, grep-level census] | S:9097-12596 | yes: a **static check**, a grep in CI for `Factor`/`inertia`/`LinearStatus` identifiers inside `run_major` outside `counters.` accumulation; re-run on each re-pin | the P1 signature choice (no LA oracle); the faithfulness review |
| LA-2 | **An LA failure in a proposal can only remove an adoption.** `Pol` returning `none` (a failed factorization included) leaves `converged := false` for polish (S:10102-10116), or skips T5 for the Hessian-free path (S:13435-13442). A failed factorization can never create a convergence or a certificate, because adoption re-measures the KKT test (S:10086-10098, 13437-13451). [R] | S:10086-10116, 13435-13455 | yes: **UNIT** with a `dense_policy` that forces factorization failure: expect no adoption and `stationarity_polish_adoptions` unchanged | T2 (converged), T5 |
| LA-3 | **An SO decomposition failure is never a refutation.** Every decomposition or eigen-solve failure the checker detects calls `limited(kNumerical)` and returns (SO2C:1213, 1260, 1281, 1291, in SO2C:1213-1291), and a `NumericalFailure` or any other `std::exception` thrown inside the check is caught as `limited(kNumerical)` with no escape point (SO2C:1389-1395); `limited` sets the outcome to `kLimited`, never `kRefuted` (SO2C:251-254). In the escape loop, `kLimited` ends the loop with the first-order verdict standing (S:8428-8430). [R] (Re-cited 2026-12-18 at the review: the P0 anchors were the enum's comment and the header contract.) | SO2C:251-254, 1213-1291, 1389-1395; SO2H:121; S:8428-8430 | yes: **UNIT** through `second_order_certificate_testing.h`, injecting a decomposition failure and expecting `kLimited/kNumerical` | `restoration-subsolve.md` RS-12 (escape bound); SO-4 |
| LA-4 | **A QP factorization failure is a non-optimal status.** A factorization failure inside the walk/SSN/IPQP surfaces as `numError` (or a refused `inexact`, which becomes `numError`, QIAC:170, 242-293) or `iterLimit`. It never surfaces as `optimal` with garbage `p`. [I: engine internals not read; the QIA banner states the refused route] | QIA:46-49; QIAC:170, 242-293 | **NOT ASSERTABLE** (changed 2026-12-18 at the review; the P0 entry was a TRACE). A garbage step from an undetected factorization failure can be finite and inside the box, so no check on the answer (QP-3, QP-15) decides it, and the counters (`dense_singular_refactors`, `dense_shifted_terminations`) record only failures the engine detected and handled. The answer guard (QP-15) and QP-3's box reading are the checks that exist; they bound what a wrong `optimal` can be, not whether one occurred. | design §1.5.e routing; QP-3 |
| LA-5 | **The factorization counter is monotone.** Each channel adds a non-negative count (S:10573, 10721, 11757, 10084, 13439, 8326; the restoration fold S:7713; and, completed 2026-12-18 at the review, each elastic rung S:2220, the SSN and IPQP tier charges S:1571, 1583 and 1815, and the IPQP tier's refinement S:6946). [I: non-negativity of each addend] | S:1571, 1583, 1815, 2220, 6946, 7713, 8326, 10084, 10573, 10721, 11757, 13439 | yes: **ASSERT** that each addend is `>= 0` at those lines. This list is the complete census of writes to the solve's `factorizations` counter in S; QP-8's sites (S:10573, 10721, `qp-subproblem.md`) and POL-5's (S:10084, 13439) are subsets of it, and the sites they miss (S:1571, 1583, 1815, 2220, 6946, all inside the QP and ladder oracles) are covered here | T4 `work_exhausted` absorbing (with QP-8) |
| LA-6 | **Backend nondeterminism is admitted.** MKL Pardiso (Linux) and Apple Accelerate (macOS) may produce different pivots, inertia verdicts and hence different channel outputs on the same input. The model's relations admit every such output, so a conformance replay on Linux says nothing about the Mac's trajectory. [I] | `hven/linear/` backends (not read for this sheet) | **NOT ASSERTABLE**: a claim about the relation's width, not about one run. Recorded so that no theorem cites a Linux replay as evidence for a Mac trajectory. Never fabricate Apple values (CLAUDE.md §6). | conformance replay scope (labels file) |
| LA-7 | **No promise of success or of a stable inertia verdict.** The model must survive every channel reporting failure at every major. [I] | — | **NOT ASSERTABLE**: universal over runs; it is the content of the NOT-promised list made into a modelling obligation. P1's consistency model must include an all-failure run. **Not discharged** (recorded 2026-12-18 at the review): no model run has every channel failing. The P1 consistency model does not exercise a failed QP (`SqpDriverModel.lean`, its NOT-exercised list, lines 49-75, a failed QP at line 60); the P2 and P3 models exercise single failed QPs (`SqpDriverP2Model.lean`, the `numError` answer at `cmT1`; `SqpDriverBoxModel.lean`, the `iterLimit` failure step), not an all-failure run. The obligation stays open. | rule 5 consistency model |

**Counts: 7 rows. 4 assertable, 3 not assertable.** (LA-4 became NOT ASSERTABLE 2026-12-18; it was 5 and 2.)

## NOT promised (condition 4)

- **Factorizations succeed**, or succeed eventually.
- **Inertia verdicts are correct.** The QP's second-order labels are report-only
  (QIA:196-221, `kCertified` never produced at 0.2.0).
- **The backends agree** (LA-6), bit-identically or otherwise.
- **The equality basis's rank decision is exact rank.** EB:21-47 states it is numerical rank at
  declared thresholds.
- **A finite number of factorizations per major.** Each oracle's `work` is a natural, but no bound
  is promised. Only the `max_factorizations` option (a T4 guard) bounds it.

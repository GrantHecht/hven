# AMENDMENT-QPCS-M8 -- QPC-S re-premised on m8 after QPC shipped QPC-C1 alone (settler ruling C671 follow-up, option (a))

Status: FROZEN 2026-11-30 at stage 1 (bars and instrument specs); stage-2 instruments per r3-3. Review chain: Codex session 01a22a8f..., REWORK x3, then settler verification. R0 desk work. No source edited, nothing run. Base: m8 191b6d310
(branch `qpcs-m8`). This amends the QPC-S design (the frozen `.superpowers/qpcs-design-v3-delta-2026-11-26.md` as amended by settler
C601 A1-A12, and the row-snap amendment `AMENDMENT-QPCS-SNAP.md` at qpcs-amend 7121e69a4, settler C640). Everything in those stands
except what is changed below. The legs are declared separately in `DECLARATION-QPCS-legs-r3.md` (this directory).

Premise tags: **[production]** = a statement about what m8 191b6d310 ships; **[offline]** = measured on bench arms or read from
stored rows, nothing in production; **[derived]** = follows from reading the code, confirmed at first build (R1). A [derived]
expectation that the first build contradicts is a STOP for diagnosis (DECLARATION-QPCS-legs-r3 r3-7), never an edit of the
expectation.

## 0. Why

- [production] QPC landed on m8 at 191b6d310 with component C1 (converged refinement at the release re-admission) ONLY. C2, the
  certificate's data half, was reverted by DECLARATION-QPC section 5.3 rule 2 (RESULTS-QPC.md). At m8 `src/qp/walk/walk_engine.cpp`
  :1893-1985 the certified exit reads the bound half, then the sign half, then the row contract, and ends in
  `status = QpStatus::kOptimal;` (:1985) with no data-half read. The reading functions (`detail::certificate_reading`,
  `detail::certificate_data_half_holds`, the `kCertificateGate*` constants; `include/hven/detail/qp/walk/walk_engine.h`:1130, 1584,
  1594, 1734) remain in the headers, unenforced. m8 has no `CertificateRefusal` type and no write of `certificate_gate_refusals`
  outside the five SQP folds (`src/sqp/sqp_solver.cpp`:1599, 6970, 9019, 9136, 9992).
- QPC-S was built on base B = ff371b35e, which carries C2. It depends on C2 in three places:
  1. **The extraction** (98e109d45) moves the data half into `QpEngine::terminal_certificate_gate` (qpcs-c3 `walk_engine.cpp`
     :3615-3680; `certificate_reading` at :3671). Rebased as is, it would put C2's enforcement back.
  2. **The read population.** v3 delta section 1: "It runs only when the production data-half verdict `holds` is true" (call site
     qpcs-c3 `walk_engine.cpp`:1959, `if (gate.holds && eff_opts.stationarity_witness_reading)`). On m8 no such verdict exists.
  3. **The test seams.** The stamp seam (commit 2) and `witness_reads` (commit 3) sit beside
     `detail::testing::qp_certificate_gate_verdict` (qpcs-c3 `walk_engine.cpp`:1971-1972; `certificate_seam.h`:133-170). That seam
     is declared at m8 but called nowhere, so `gate_reads` is always 0. The host files of two QPC-S tests were deleted by the revert:
     `tests/qp/seam/test_qp_certificate_data.cpp` (QpCertificateData.WitnessReadsAnchorTheGateSeamCounts) and
     `tests/sqp/seam/test_sqp_qpc_fold_seams.cpp` (F20, the witness fold at the five SQP driver sites).
- [offline] On the B store of the L1/L2 run (qpcs-c3 `.scratch/legs/store/*/B/**/counters-hven-sqp.csv`), 39 of the 749 compared
  corpus cells have `certificate_gate_refusals` > 0 (TRAIN-238 10, CAP-238-1 10, CAP-238-01 12, NLP-46 7); SENS-Q B rows: 0 of 134.
  Those cells' trajectories are expected to differ on m8. That is why no B-era leg result transfers.
- The reading itself (`detail::stationarity_witness_reading`) uses only the header functions, which m8 keeps. It does not need the
  gate to be live.
- Governing clauses (settler ruling: both govern the partial ship as they govern "ships nothing"):
  - v3 delta section 7: "**B:** the landing base."
  - Ledger C624(1): "QPC-S is therefore COUPLED to QPC (C622 item 4): if QPC ships nothing, QPC-S rebases onto m8 with L1/L2 re-run
    there."

## 1. The extraction without the data half (commit 1'), and the C2 guard

### 1.1 The extraction

- `QpEngine::terminal_certificate_gate(qp, ws, x, lambda_e, lambda_i, z, ai_row_norm1, ae_row_norm1, defer_on_row_gray, opts)`
  judges the bound half, then the sign half (RDV-5), then the row contract (KOPT-1X R2, 1x), stopping at the first that refuses.
  **It reads no data half.** That is exactly m8's inline sequence at the certified exit.
- `detail::CertificateRefusal` has exactly four enumerators: {kNone, kBound, kSign, kRowGrayDefer}. There is no `kDataHalf`.
- `detail::TerminalGateVerdict` has no `data_half_read`. `holds == (kind == kNone)`, and `row_gray` is still recorded when it is not
  deferred.
- The kOptimal site keeps the walk-side actions (polish revert, gray return, `optimal_row_gray_exits`, status). It is a pure
  refactor of m8. The neutrality bar is DECLARATION-QPCS-legs-r3 L1 (X' bitwise against B').
- The extraction comment and `walk_engine.h` doc state the order without a data half (section 6).

### 1.2 The C2 static guard (`legs-r3/c2_static_guard.py`; instrument spec frozen in DECLARATION-QPCS-legs-r3 r3-4.6)

Run by R1 on each of commits 1', 2', 3', 4' and again on the pinned RDA' head as part of L0. Any rc != 0 is a STOP. It reads every
file under `src/` and `include/` that `git diff --name-only 191b6d310 <commit> -- src include` lists (added and deleted files included), at both
191b6d310 and `<commit>`, in two views: the **production view** (every `#ifdef HVEN_TESTING` ... `#else`/`#endif` arm that is
compiled only with `HVEN_TESTING` removed, the `#else` arm kept) and the **test view** (`HVEN_TESTING` defined). Comments are stripped
in both views before matching. It rejects (rc 1), naming file and line:

- **G1.** The token `kDataHalf` anywhere under `src/` or `include/` at `<commit>`, in either view (whole tree, not only the diff).
- **G2.** No `enum class CertificateRefusal` declaration, in either view of any changed file, lists an enumerator outside
  {kNone, kBound, kSign, kRowGrayDefer}. G2 bans adding `kDataHalf`, or any other enumerator beyond those four. It does not require
  the type to exist: at 191b6d310 there is no `CertificateRefusal` (section 0), so G2 passes there with nothing to inspect, and an
  opaque declaration (`enum class CertificateRefusal;`) lists nothing and passes. That the extraction does introduce all four is a
  build and test fact (the walk compiles against them), not G2's.
- **G3.** Any write of `certificate_gate_refusals` (prefix or postfix `++`/`--`, or any assignment operator other than `==`) in either
  view of any changed file, beyond the writes present at 191b6d310 in that file. At 191b6d310 the only writes are the five `+=`
  folds in `src/sqp/sqp_solver.cpp`; every other file's allowance is zero. The test view is checked too: the re-homed forced refusal
  (section 4) writes no counter.
- **G4.** Direct call syntax only: any occurrence of the text `certificate_reading(` or `certificate_data_half_holds(` in either view of any changed file other than
  `src/qp/walk/stationarity_witness.cpp`, beyond the occurrences present in that file and view at 191b6d310. At 191b6d310 the only
  occurrences are the three inline definitions in `include/hven/detail/qp/walk/walk_engine.h` (:1138, :1594, :1734); every other
  file's allowance, `src/qp/walk/walk_engine.cpp` included, is zero. G4 does not see a function pointer, an alias, a `using`, or a
  wrapper that reaches those functions.
- **G5.** In `src/qp/walk/stationarity_witness.cpp` (both views): any token `QpStatus`, `status =`, `certificate_gate_refusals`,
  `certificate_bound_refusals` or `certificate_sign_refusals`. The reading cannot set a status or touch a non-witness counter.
- **G6.** A lexical multiset check of direct status assignments. For every changed file under `src/`, take the production-view lines that
  match `status\s*=\s*QpStatus::k\w+` and diff them (as a multiset of their right-hand values) against the same file at 191b6d310:
  the added values must be a sub-multiset of the removed values. A refactor may move or merge m8's status assignments; it may not add
  one by this syntax. G6 does not see an assignment made through a variable or a ternary, and it does not see an existing assignment
  moved under a new branch (the multiset is unchanged). At m8 the certified exit carries `kNumericalError` twice (bound, sign) and `kOptimal` once (:1960, :1963, :1985). In the test
  view, exactly one additional `status = QpStatus::kNumericalError` is allowed, inside the re-homed seam block of section 4, and
  nothing else.
- **Fail closed (rc 2).** Five branches, each rehearsed by its own case (DECLARATION-QPCS-legs-r3 r3-8 cases 36-40; case 41 rehearses the expected-absence rule):
  1. an `HVEN_TESTING` conditional in any form other than `#ifdef HVEN_TESTING` / `#else` / `#endif` (for example
     `#if defined(HVEN_TESTING)`, `#ifndef HVEN_TESTING`, `#elif`);
  2. unbalanced preprocessor nesting (an unclosed `#ifdef`/`#if`, or an `#endif`/`#else` with no opener);
  3. an unreadable file: a path that `git diff --name-status` says exists at a revision (status A: exists at `<commit>`; D: exists at
     191b6d310; M: both), where `git show <rev>:<path>` fails or the bytes are not valid UTF-8. A path absent on one side (status A at
     191b6d310, status D at `<commit>`) is an EXPECTED absence, not an error: it is read as the empty file for G3, G4 and G6 counting
     and allowances (an added file's baseline is zero writes, zero occurrences, no status assignments; a deleted file's head side is
     empty), and G5 applies to an added `stationarity_witness.cpp` in full;
  4. a commit (either revision argument) that does not resolve;
  5. with `--require-src-change`, an empty changed-file list. R1 passes that flag at 2', 3', 4' and RDA' (those commits must change
     `src/` or `include/`). Without the flag an empty list is rc 0 (the m8-against-itself control runs without it).

**What the static guard is and is not.** It is a lexical screen, necessary and not sufficient. It sees the shapes by which C2 came
back on qpcs-c3 when they are written in the direct syntax above (an enumerator, a counter write, a direct data-half call in a
changed file, a direct status assignment), and nothing else. It does not see: indirect calls (pointers, aliases, wrappers), status
assignment through a variable or ternary, an existing assignment moved under a new branch, or enforcement routed through one of the
four permitted refusal kinds (kBound, kSign, kRowGrayDefer used to refuse on a data-half condition), which is outside G1-G3 by
construction. The guarantees against C2 re-entry are these three, not the guard:

- (a) the behavioural fixture `QpWitnessSeam.C2Guard_*` (section 1.3), on both algebras;
- (b) L1 neutrality: B8 and X8 counters identical on the corpora (DECLARATION-QPCS-legs-r3 L1);
- (c) the R2 review of the rebase diff.

The guard's value is that it fails fast and cheaply on the known shapes; a pass from it is never evidence that C2 is absent.

### 1.3 The C2 behavioural guard fixture

`QpWitnessSeam.C2Guard_DataHalfFailingPointCertifiesKOptimal` (seam executable `hven_qp_seam_tests`, in the new
`tests/qp/seam/test_qp_witness_seams.cpp`), on BOTH algebras (`kSchurBorder`, `kRefactorize`), option OFF. Its QP and presented point
are FX3's (section 3.6): a point C2 refused at B (59178fcc5 `tests/qp/seam/test_qp_certificate_data.cpp`
`AnOffStationaryExportedPointIsRefused`, :311-342: status kNumericalError, `certificate_gate_refusals == 1` at d = 10.1 opt_tol;
that fixture presented `x` and `z` and kept the walk's own lambda_e = c - 0.5 = 0.5, while FX3 also presents lambda_e = (0.5) so
that every input is fixed). On m8 it asserts, per algebra: status kOptimal; `certificate_gate_refusals == 0`; `certificate_bound_refusals == 0`;
`certificate_sign_refusals == 0`; `QpCertificateSeam::presentations >= 1`; the exported `x` equals the presented `x` exactly;
`counters.witness == StationarityWitnessCounters{}`. A gate that re-reads the data half fails it on both algebras.

## 2. Which exits are read, and what "off" means

- With `QpOptions::stationarity_witness_reading` on, the reading runs at **every kOptimal exit of the walk**, i.e. wherever the
  extracted gate returns `kind == kNone` at the single kOptimal site. It is read before the HVEN_TESTING forced-refusal seam
  (section 4), so a seam-forced refusal is still read.
- **Off.** With the option off the walk takes **no reading, makes no allocation for one, and writes no witness counter**: the call
  site's `++counters.witness.witness_reads`, the reading (whose result holds heap vectors) and `fold_witness_reading` are all inside
  the option-on branch. Stated precisely, so that nothing broader is claimed:
  - `QpCounters` and `SqpCounters` carry the 26 witness fields (fixed-size `Index` members, zero-initialised) whether or not the
    option is on. That is struct size, not allocation.
  - The SQP driver's `accumulate_witness_counters` at the five sites executes on every fold whether or not the option is on; with the
    option off it adds 26 zeros per fold, so every witness counter stays 0. That cost belongs to the scaffolding (commit 2').
  - Checkers: the branch not being entered is asserted by `QpWitnessSeam.OptionOffTakesNoReading` (the seam counter
    `QpCertificateGateSeam::witness_reads == 0` and `counters.witness == {}` over solves with the option off); witness counters
    staying 0 on every off row is asserted by L2; the scaffolding's fold cost is covered by L1/L2 counter identity and reported by the
    L5 wall ratio (informational). That the reading's allocations sit inside the branch is a code-structure fact checked by R2 review,
    not by an instrument.
- Consequence, stated: the read population is now "what m8 certifies", which is not the B-era population ("data half held"). The exit
  data-half reading (section 3) counts **the m8 kOptimal exits whose exported point fails the old C2 predicate, on the m8
  trajectory**. It does not recover the B-era subset: on the 39 cells where C2 refused at B, the m8 trajectory differs from the B
  trajectory, so the m8 count and any B-era count are counts over different exits. No B-era population figure is derived from it or
  compared with it.

## 3. The exit data-half reading (adopted by settler ruling)

### 3.1 What, where, counter

- **What.** A non-enforcing reading of the data half on the EXPORTED point and multipliers:
  `!detail::certificate_data_half_holds(detail::certificate_reading(qp, ws, x, lambda_e_hat, lambda_i_hat, z_hat), opts.feasibility_tol, opts.optimality_tol)`,
  with the same `eff_opts` the reading receives.
  - It is distinct from the existing `witness_data_half_refusals`, which reads the data half on the WITNESS's (lambda*, z*) in the
    exact and floor tiers only.
- **Where.** Inside `detail::stationarity_witness_reading`, as `StationarityWitnessReading::exit_data_half_refusal` (bool). It is
  computed on every reading that does not end in `kContractError`, whatever its tier (column_local, exact, floor, component_only,
  rowless, refusal, and both skip tiers). A non-finite exported vector reads as a refusal: `CertificateReading::finite` is false and
  the verdict refuses.
  - Placing it in the reading, not at the call site, means the L4 replay and its offline reference cover it.
  - The reading runs only inside the option-on branch (section 2).
- **Counter.** `StationarityWitnessCounters::witness_exit_data_half_refusals`, appended LAST in `HVEN_WITNESS_COUNTERS_FIELDS` (after
  `witness_contract_errors`), so every existing offset is unmoved. `kWitnessCountersFieldCount` goes 25 -> 26.
  - `fold_witness_reading` adds 1 per refusal.
  - It is folded at the five SQP sites through the existing `accumulate_witness_counters` (the X-macro table, no per-site code).

### 3.2 Not a tier, and not part of `clean`

- It is orthogonal to the tier partition. The partition identity is unchanged:
  sum(the 11 tier counters) + witness_contract_errors == witness_reads.
  - New identity: `witness_exit_data_half_refusals <= witness_reads - witness_contract_errors`.
- **It does not redefine `clean`.** `StationarityWitnessReading::clean` stays exactly as qpcs-c3 defines it
  (`include/hven/detail/qp/walk/stationarity_witness.h`:92-98; `src/qp/walk/stationarity_witness.cpp`:717): a pass tier with
  `sign_refusal`, `bound_sign_flip` and `data_half_refusal` (the WITNESS's data half) all false. `exit_data_half_refusal` is not one of
  its terms, and `witness_clean_passes` counts what it counted before. A reading can be `clean` and carry
  `exit_data_half_refusal = true`; FX5 asserts exactly that combination.
- **What it does not give** (limitation, stated): per-tier splits. "column_local passes whose exit data half refuses" cannot be
  derived from the counters. That cross-tab is available per dump from the L4 replay, which records `exit_data_half_refusal` per
  reading.
- **Assertion class** (C639 principle): asserted across builds in L4, as the existing data-half reading is (a verdict, not a
  rounding-scale exact/floor sub-classification).

### 3.3 The reading-level QP and point notation

Reading-level fixtures use `tests/qp/test_stationarity_witness.cpp`'s own helpers (`make_qp`, `point`, `read`, `vec`, `T`;
qpcs-c3 :56-111). **L(c)** = `make_qp(2, {T(0,0,1), T(1,1,1)}, vec({-c, -c}), 1, {T(0,0,1), T(0,1,1)}, 0, {})` with `be = vec({1.0})`:
min 1/2|x|^2 - c(x0 + x1) s.t. x0 + x1 = 1, the box the whole line, both columns `kFree`, no working inequality rows. Its optimum is
x = (0.5, 0.5), lambda_e = c - 0.5. Column i's stationarity residual is r_i = x_i - c + lambda_e, its scale t_i = 1 for c = 1, and the
row's scale is max(1, |b|, |a|_1 |x|inf).

### 3.4 Fixtures (R1, test-first; every one MANDATORY; names are the ctest names frozen in DECLARATION-QPCS-legs-r3 r3-5)

| id | test | input | expected (exact unless a tolerance is stated) |
|---|---|---|---|
| FX1 | `StationarityWitness.FX1_ColumnLocalExitRowPastTenFeasTolRefuses` | L(1); x = (0.5 + 1e-8, 0.5 + 1e-8), lambda_e = (0.5 - 1e-8), z = 0; opts feasibility_tol = 1e-9, optimality_tol = 1e-6 | tier kColumnLocal; `exit_data_half_refusal == true` (row residual 2e-8 = 20 feas_tol at row scale 1 + 2e-8, past 10 feas_tol; stationarity 0 up to rounding); `data_half_refusal == false` (not a searched tier) |
| FX2 | `StationarityWitness.FX2_ExactKktPointExitHolds` | L(1); x = (0.5, 0.5), lambda_e = (0.5), z = 0; default opts | tier kColumnLocal; `exit_data_half_refusal == false` |
| FX4 | `StationarityWitness.FX4_ContractErrorCountsNoExitRefusal` | FX2's point; opts optimality_tol = 0 | tier kContractError; `exit_data_half_refusal == false`; folded once: `witness_contract_errors == 1`, `witness_exit_data_half_refusals == 0` |
| FX5 | `StationarityWitness.FX5_SearchedExactTierReadsTheExportedMultipliers` | L(1); x = (0.5, 0.5), lambda_e = (0.5 + 2e-8), z = 0; default opts (both tols 1e-9) | tier kExact; `winning_candidate >= 2`; `abs(reading.lambda_e(0) - 0.5) <= 1e-12` (so lambda* != lambda^ by >= 1.9e-8); `exit_data_half_refusal == true` (exported stationarity 2e-8 = 20 opt_tol, past 10 opt_tol); `data_half_refusal == false`; `clean == true` |
| FX6 | `StationarityWitness.FX6_NonPassTierStillReadsTheExit` | L(1); x = (0.5 + d, 0.5 - d), d = 10.1e-9, lambda_e = (0.5), z = 0; default opts | tier kRefusal; `exit_data_half_refusal == true` (exported stationarity d = 10.1 opt_tol); `data_half_refusal == false`; `clean == false` |
| FX3 | `QpWitnessSeam.FX3_KnownC2RefusalIsReadAndCountedOnBothAlgebras` | section 3.6 | section 3.6 |

[derived] tiers, by hand from qpcs-c3 `stationarity_witness.cpp` (:355-725):
- FX5: r(lambda^) = (2e-8, 2e-8) against tau t = 1e-8 fails both columns (rho^ = 2). Component C = {0, 1}, U = {e0}. The null
  candidate fails. Stage 1 (weights 1/m_i, m_i = 2 + 2e-8 on both columns, symmetric) solves for lambda = 0.5; the regularisation bias
  (kWitnessDelta = 1e-8 against B'WB = 0.5) is O(1e-16) before the two refinement steps, inside the rounding allowance
  c_i u m_i = 3 u 2 ~ 6.7e-16. So a stage candidate has rho <= 1: kExact. The witness's data half at lambda* = 0.5 holds
  (`data_half_refusal == false`), and the sign and flip readings are vacuous here (no inequality rows, no pinned columns), so
  `clean == true`. The exported lambda^ = 0.5 + 2e-8 fails the data half's stationarity bound, so `exit_data_half_refusal == true`.
- FX6 and FX3: r(lambda) = (lambda - 0.5 + d, lambda - 0.5 - d), so min over lambda of max |r_i| is d, at lambda = 0.5, and every
  candidate has rho >= (d - 6.7e-16) / 1e-8 > 1.0099. The floor and component allowances are 100 u (mA or |a| lambda_max) <= 5.6e-15,
  so rho_loc > 1 and rho_comp > 1: not floor, not component-only. Both failing columns touch row e0 (degree 1): not rowless.
  Hence kRefusal.

FX1 and FX6 tolerances are chosen with a 2x (FX1) and 1% (FX6, FX3) margin over the bound they test, against rounding of order 1e-15.
The identities of section 3.2 are added to `StationarityWitness.F18_ReadingIsNeutral`,
`HsBattery.WitnessReadingPartitionIdentityAndNeutrality` and `StationarityWitness.FoldWritesExactlyOneTierPerReading`.

### 3.5 Mutants (added to `tests/qp/witness_mutations/run_mutations.py`; each names its killer)

| mutant | change | killer(s) | why the killer kills it |
|---|---|---|---|
| ME1 | the exit reading reads (lambda*, z*) instead of the exported multipliers | **FX5** | FX5 is a searched tier with lambda* != lambda^; the data half holds at lambda* and refuses at lambda^, so ME1 flips `exit_data_half_refusal` to false. FX1 cannot kill it (column-local: lambda* = lambda^) |
| ME2 | the exit reading is constant false | FX1, FX5, FX6, FX3 | each expects true |
| ME3 | the exit reading is skipped (false) on non-pass tiers | **FX6** (reading level), FX3 (engine level) | both are tier kRefusal with an expected `true` |
| ME4 | feasibility_tol and optimality_tol swapped in the call | FX1 | swapped, the row bound is 10 x 1e-6 and the 2e-8 row holds; stationarity ~1e-16 holds against 10 x 1e-9: false |
| ME5 | counted on contract errors | FX4 | FX4 expects `witness_exit_data_half_refusals == 0` with one contract error |

The runner records which listed killer killed each mutant; DECLARATION-QPCS-legs-r3 L6 requires the named killers above to be among
them (killer parity).

### 3.6 FX3, frozen: the engine-level exit fixture

- **Host.** `tests/qp/seam/test_qp_witness_seams.cpp`, seam executable `hven_qp_seam_tests` (it needs the certificate seam,
  `QpCertificateSeam`, which m8 declares and calls at `walk_engine.cpp`:1913-1917).
- **QP.** `line_qp(1.0)` exactly as 59178fcc5 `tests/qp/seam/test_qp_certificate_data.cpp`:69-84 defines it: H = I (2x2),
  g = (-1, -1), Ae = [1 1], be = (1), no inequality rows, lower = (-10, -10), upper = (10, 10). Copied verbatim into the new file.
- **Presentation.** `QpCertificateSeam` armed with `x = (0.5 + d, 0.5 - d)`, `d = 10.1 * QpOptions{}.optimality_tol` (= 10.1e-9),
  `z = (0, 0)`, `lambda_e = (0.5)`, `lambda_i` empty (the walk's own, size 0), `first_only = false`. `QpEngine(opts, 0,
  DensePolicy::kNever)`, `opts` default except `working_set_algebra` and `stationarity_witness_reading = true`.
- **Expectations, identical on `kSchurBorder` and on `kRefactorize`:**
  - status kOptimal; `certificate_gate_refusals == 0`; `certificate_bound_refusals == 0`; `certificate_sign_refusals == 0`;
    `QpCertificateSeam::presentations >= 1`; exported `x` equal to the presented `x` exactly.
  - `witness.witness_reads == 1`; `witness.witness_refusals == 1`; every other tier counter 0; `witness.witness_contract_errors == 0`;
    `witness.witness_exit_data_half_refusals == 1`; `witness.witness_data_half_refusals == 0`;
    `QpCertificateGateSeam::witness_reads == 1`.
- **[derived] why m8 certifies it.** Bound half: x inside its box, z = 0. Sign half: no inequality rows and z = 0. Row contract:
  x0 + x1 - 1 = 0 up to one rounding, ratio << 1, so no gray return. The status is kOptimal; nothing on m8 reads the data half. The tier
  is kRefusal by the FX6 derivation (same point, same multiplier).
- **No fallback.** There is no alternative fixture. The expectation is derived above; a first-build result that differs on either
  algebra (status, any listed counter, or the tier) is DECLARATION-QPCS-legs-r3 STOP 16, for diagnosis.

## 4. Re-homed seams (HVEN_TESTING only, standalone seam executables; production untouched)

- **The exit seam.** At the kOptimal site, in this order: extracted gate (`kind == kNone`) -> (option on) witness reading ->
  status. Normative shape, so the production view is m8's single statement:

  ```
  if (eff_opts.stationarity_witness_reading) { ...reading, fold... }      // production
  status = QpStatus::kOptimal;                                              // m8 :1985, unchanged
  #ifdef HVEN_TESTING
  detail::testing::qp_certificate_stamp_witness(counters.witness);
  if (!detail::testing::qp_certificate_gate_verdict(true)) {
      status = QpStatus::kNumericalError;                                   // forced refusal; writes NO counter
  }
  #endif
  ```

  - The forced refusal's whole branch is inside `#ifdef HVEN_TESTING`. It sets the status the bound and sign refusals already set;
    the statements downstream of the status are m8's. It writes no `certificate_gate_refusals` (C2 guard G3 checks both views).
  - This re-uses m8's existing, currently uncalled `QpCertificateGateSeam` (`certificate_seam.h`; m8 still declares it).
  - `gate_reads` now counts every verdict at the kOptimal site (every exit with `kind == kNone`). There is no natural refusal at the
    seam on m8, so `gate_refusals` counts forced refusals only.
  - The seam's doc comment is re-worded: it no longer says "data-half verdict"; it is the certified-exit verdict.
  - It sits in `src/qp/walk/walk_engine.cpp` (hven's own Apache-2.0 code, not an MPL-derived session file). It is not a sanctioned
    inside-the-session deviation, so nothing goes to `notices/`.
  - `docs/testing.md` lists it under the HVEN_TESTING seams with this site description.
  - Cost to the production build: none by construction (`#ifdef HVEN_TESTING`, defined only on standalone seam executables). The
    counter evidence of neutrality is legs-r3 L1/L2.
- **`witness_reads` seam counter** (`qp_certificate_note_witness_read`) stays at the witness call site, inside the option-on branch.
- **`stamp_witness`** stays as defined. It runs on **every** exit-seam verdict, whether or not the option is on (it is not inside
  the witness branch). The F20 fold fixtures run with the option OFF, so every witness field they see is pure stamp.
- The two new seam files are added to the explicit source lists of `hven_add_seam_executable(hven_qp_seam_tests ...)`
  (`tests/qp/CMakeLists.txt`) and `hven_add_seam_executable(hven_sqp_seam_tests ...)` (`tests/sqp/CMakeLists.txt`).

## 5. Fixture re-premise list (each SUPERSEDED, NOT WEAKENED: the old premise was "C2 enforces"; m8's is "nothing enforces the data half")

`Gate` in rows 1-5 is the gtest fixture class of `tests/qp/test_terminal_certificate_gate.cpp`; in rows 7-8 `Gate` is the alias the
deleted files used for `detail::testing::QpCertificateGateSeam`. The new files name the alias `ExitSeam` to avoid the clash.

| # | test (qpcs-c3 location) | change on qpcs-m8 | why it is not a weakening |
|---|---|---|---|
| 1 | `Gate.HoldsOnAnExactPoint` (`tests/qp/test_terminal_certificate_gate.cpp`:82) | drop `data_half_read` (field removed); keep `holds`, `kind == kNone`, `signs_hold`, `bound_worst == 0`, `!row_gray` | the field no longer exists; the verdict assertions stay |
| 2 | `Gate.BoundHalfRefusesFirstAndStopsTheSequence` (:92), `Gate.SignHalfRefusesAWrongSignedRow` (:103) | drop `data_half_read == false`; keep kind and stop order | as above |
| 3 | `Gate.GrayRowDefersOrIsRecorded` (:113) | keep defer/record assertions; drop `data_half_read` | as above |
| 4 | `Gate.DataHalfVerdictIsTheReturnedVerdict` (:130) | REPLACED by `Gate.DataHalfIsNotRead`: the same point (`lambda_i(0) = 0.5`, right sign, wrong size) asserted to fail `certificate_data_half_holds` in the test, and the gate returns `holds`, `kind == kNone` | pins m8's production behaviour, which is the inverse premise; a mutant re-adding the data half to the gate is killed by it |
| 5 | `Gate.ExtractedNeutral` (:141) | Described accurately: it is a **determinism** check. Two calls of the gate on the exact point return equal `holds`, `kind`, `bound_worst` (and, at qpcs-c3, `data_half_read`). It has **no** reference sequence and proves nothing about m8's inline order. On qpcs-m8 it keeps those assertions minus `data_half_read`. Added beside it, an independent hand-derived order assertion, `Gate.SignPrecedesRowContract`: the exact point with `lambda_i(0) = -0.75` (row 3's wrong sign) AND `x(1)` moved 3 feas_tol row-scales (row 3's gray shift), read with `defer = true`, returns `kind == kSign`, not `kRowGrayDefer`, and `!signs_hold` | the per-kind outcomes are asserted by hand in rows 1-4 and the new order test (bound before sign: row 2; sign before row: new). Neutrality of the extraction against m8's inline sequence is NOT claimed by any unit test; it is L1's bar (X' bitwise against B' over four corpora and SENS-Q) |
| 6 | `Witness.ScaffoldingIsNeutral` (:155) | add `witness_exit_data_half_refusals == 0` on the exact point; keep off/on equality with `.witness` zeroed | strictly more |
| 7 | `QpCertificateData.WitnessReadsAnchorTheGateSeamCounts` (deleted host, qpcs-c3 `tests/qp/seam/test_qp_certificate_data.cpp`:1228-1268) | RE-HOMED to `tests/qp/seam/test_qp_witness_seams.cpp`, `QpWitnessSeam.WitnessReadsAnchorTheExitSeamCounts`. Same three `decoupled_ineq_qp` cases ((1, 1e9), (1, 1e8), (0.5, 0)), both algebras, option on, each solve kOptimal. **Kept unchanged from the old test:** `reads > 0`; the tier-partition sum `tiers == reads`, with `tiers` the same 12-term sum (the 11 tier counters plus `witness_contract_errors`, :1230-1236); the independent seam-counter anchor `ExitSeam::witness_reads == reads` (the seam's own count against the counters' count). **Re-derived for m8's seam:** unarmed `ExitSeam::witness_reads == ExitSeam::gate_reads` and `ExitSeam::gate_refusals == 0` (old: `== gate_reads - gate_refusals`). **Forced-refusal leg kept:** armed on read 0 of `decoupled_ineq_qp(1, 1e8)`: status kNumericalError; `ExitSeam::gate_refusals == 1`; `s.counters.witness.witness_reads == 1`; the tier sum of that solve == 1; `ExitSeam::witness_reads == 1`; `ExitSeam::witness_reads == ExitSeam::gate_reads - ExitSeam::gate_refusals + 1` (the old line, :1268); and, new, `s.counters.certificate_gate_refusals == 0` | every old assertion survives except the one whose premise (natural data-half refusals) m8 removed; that one is replaced by its m8 form, which is stricter (equality with gate_reads, refusals 0) |
| 8 | F20, the witness fold (deleted host, qpcs-c3 `tests/sqp/seam/test_sqp_qpc_fold_seams.cpp`:139-169, :433-505) | RE-HOMED to `tests/sqp/seam/test_sqp_witness_fold_seams.cpp`, `SqpWitnessFold.*`: one test per fold site (`MainSubproblemReadsAreFolded`, `SocResolveReadsAreFolded`, `CapRetryReadsAreFolded`, `ElasticRungReadsAreFolded`, `RestorationPhaseReadsAreFolded`), with the deleted file's models and its `qp.mode` trace-sink attribution (59178fcc5 `tests/sqp/seam/test_sqp_qpc_fold_seams.cpp`:68-169, :413-490), attributing exit-seam reads (the `gate_reads` delta between `qp.mode` events) where it attributed refusals. Option OFF, `stamp_witness` on. Forced refusals through the re-homed exit seam drive the retry, elastic and restoration sites. **Assertions:** (a) each of the 26 `SqpCounters::witness` fields equals `ExitSeam::gate_reads`, the TOTAL number of exit-seam verdicts across every walk solve the SQP solve ran, at every site together; (b) the target site's attributed read count is `>= 1`; (c) `SqpCounters::certificate_gate_refusals == 0` on every run; (d) no unattributed read. **What (b) proves and does not:** attribution proves only that the target site contributed at least one read in that run, so dropping that site's fold (mutant MFk) leaves every field short of the total; it does not apportion field values per site, and no per-site field equality is claimed | the old file's coverage of the witness fold at each of the five sites is restored, with the premise asserted; killers are the five fold-drop mutants MF1-MF5 (drop `accumulate_witness_counters` at site k), killed by the test of site k, added to the mutation table |
| 9 | `HsBattery.WitnessReadingPartitionIdentityAndNeutrality` (`tests/sqp/test_hs_battery.cpp`:419) | add the exit identity; rewrite the comment at :457 ("refused later (the data half) are not read") to "every certified exit is read"; `certificate_gate_refusals` equality stays (0 on both) | identities strictly more; only the false comment changes |
| 10 | Engine-level F1 (`F1_ProbeW_EngineLevel`), F21, `EngineLevel_DecoupledProbesReadRowless`, F18, `OptionIsOffByDefault` (`tests/qp/test_stationarity_witness.cpp`:730-890) | unchanged | [derived] these probes took no data-half refusal at B, so m8 runs them identically. Confirmed at first R1 build; any change is a STOP for diagnosis, never an edit of the expectation |
| 11 | Mechanical schema tests: `test_threads.cpp`, `test_sqp_solver.cpp`, `test_start_point_projection.cpp`, `test_callback.cpp`, `test_counters_dump.cpp`, `test_options.cpp`, trace tests and golden `tests/trace/golden/trace_v1/sqp_complete.jsonl` | field count 26; golden re-derived with `HVEN_REGEN_GOLDENS=1` as one DECLARED BREAK in commit 2' (additive nested `witness` object, 26 keys) | declared, re-derived, not silent (CLAUDE.md section 7) |
| 12 | `tests/qp/witness_mutations/run_mutations.py`, L4 tooling (`tests/qp/witness_replay/`) | anchors re-validated on the rebased files; ME1-ME5, MF1-MF5 added; the L4 offline reference (`witness_eval_aligned.py`) gains the exit reading | strictly more |

New tests not in the table: FX1, FX2, FX4, FX5, FX6 (section 3.4), FX3 (section 3.6), `QpWitnessSeam.C2Guard_DataHalfFailingPointCertifiesKOptimal`
(section 1.3), `QpWitnessSeam.OptionOffTakesNoReading` (section 2; the three row-7 QPs and FX3's presentation, both algebras, option
off: `ExitSeam::witness_reads == 0`, `ExitSeam::gate_reads > 0`, `counters.witness == {}` on every solve). The complete ctest name list
is frozen in DECLARATION-QPCS-legs-r3 r3-5.

R1 also carries over, unchanged, the m8 revert's own re-premises of C2-pinned tests (they are m8's, not QPC-S's).

## 6. Docs wording changes (R1, docs and comments only)

- `include/hven/detail/qp/walk/stationarity_witness.h`:10: "whose production data half has held" becomes "at every kOptimal exit
  of the walk (m8 enforces no data half)". Also document `exit_data_half_refusal`, and that it is not a term of `clean`.
- `include/hven/qp/qp_types.h` (doc of `stationarity_witness_reading`): "after the certificate's data half has held" becomes "at
  every kOptimal exit".
- `include/hven/detail/qp/qp_options_fields.h`: help text unchanged ("at the walk's kOptimal exit"). `docs/options-reference.md`
  regenerated.
- `include/hven/detail/qp/walk/walk_engine.h`: the header contract's data-half paragraph (m8 :489-505) still describes the data half
  as in force. It is re-worded: "reading functions only; not enforced since 191b6d310 (QPC shipped C1 alone); read by the
  stationarity-witness reading". The `terminal_certificate_gate` doc says it has no data half. Also the certificate_reading /
  data-half-verdict declaration comments (:1134-1139, :1549-1583) say "reading, not enforced".
- `src/qp/walk/walk_engine.cpp`: m8's stale comment at :1983 ("QPC-C1 ARM ... never shipped as such") is replaced by the extraction's
  comment.
- `include/hven/detail/qp/walk/certificate_seam.h`: the seam docs become "certified-exit verdict"; the forced refusal writes no
  counter; `stamp_witness` stamps every exit-seam verdict (section 4).
- `docs/counters.md`: the witness section says "every kOptimal exit"; it adds `witness_exit_data_half_refusals` and its identity. It
  notes that `certificate_gate_refusals` reads 0 on m8 (observed, not owned by this round; no field change).
- `docs/testing.md`: the re-homed seam (section 4) and the two new seam test files.
- `docs/trace-schema-v0.md`, `docs/migration-0.2.md`: the 26th witness key.

## 7. Cleanup withdrawal

The m8 follow-up "cleanup candidate: the unused `detail::certificate_reading` in the headers (C2 residue)" (ledger C670 item 5) is
**WITHDRAWN** by settler ruling while QPC-S is live. On qpcs-m8, `certificate_reading`, `certificate_data_half_holds` and the
`kCertificateGate*` constants are read by `src/qp/walk/stationarity_witness.cpp` (qpcs-c3 :58, :64, :411, :694-697) and by the exit
reading (section 3). They are not dead code. Any future removal must first retire or re-home those readers.

## 8. Commit shape (R1)

Rebased onto 191b6d310 on branch `qpcs-m8`, one built state per hand-off; `legs-r3/c2_static_guard.py` run on each (section 1.2):
- **1'** the extraction without the data half.
- **2'** counters scaffolding (26 fields incl. the exit counter's slot) and the option, the exit seam re-homed with the stamp (section
  4), golden break declared, re-homed test #8 (F20, option off, stamp only),
  `QpWitnessSeam.C2Guard_DataHalfFailingPointCertifiesKOptimal`.
- **3'** the reading and its call site with the `witness_reads` seam counter, plus the C640 snap amendment (qpcs-amend
  df0c3ca6f..7121e69a4, code and test commits; docs carried as records); re-homed test #7 and `QpWitnessSeam.OptionOffTakesNoReading`
  (both need the call site's seam counter, as #7 did at qpcs-c3 14d0d3e6e).
- **4'** the exit data-half reading, FX1-FX6 (FX3 needs the exit counter), ME1-ME5, MF1-MF5, docs (section 6).

No trailers. X' = 1'; RDA' = 4' (DECLARATION-QPCS-legs-r3 pins both before any row).

# AMENDMENT-QPCS-M8 -- QPC-S re-premised on m8 after QPC shipped QPC-C1 alone (settler ruling C671 follow-up, option (a))

Status: R0 desk work. No source edited, nothing run. Base: m8 191b6d310 (branch `qpcs-m8`). This amends the QPC-S design (the
frozen `.superpowers/qpcs-design-v3-delta-2026-11-26.md` as amended by settler C601 A1-A12, and the row-snap amendment
`AMENDMENT-QPCS-SNAP.md` at qpcs-amend 7121e69a4, settler C640). Everything in those stands except what is changed below. The legs
are declared separately in `DECLARATION-QPCS-legs-r3.md` (this directory).

Premise tags: **[production]** = a statement about what m8 191b6d310 ships; **[offline]** = measured on bench arms or read from
stored rows, nothing in production; **[derived]** = follows from reading the code, to be confirmed at first build (R1).

## 0. Why

- [production] QPC landed on m8 at 191b6d310 with component C1 (converged refinement at the release re-admission) ONLY. C2, the
  certificate's data half, was reverted by DECLARATION-QPC section 5.3 rule 2 (RESULTS-QPC.md). At m8 `src/qp/walk/walk_engine.cpp`
  :1983-1985 the certified exit is `status = QpStatus::kOptimal;` with no data-half read. The reading functions
  (`detail::certificate_reading`, `detail::certificate_data_half_holds`, the `kCertificateGate*` constants;
  `include/hven/detail/qp/walk/walk_engine.h`:1130, 1584, 1594, 1734) remain in the headers, unenforced.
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

## 1. The extraction without the data half (commit 1')

- `QpEngine::terminal_certificate_gate(qp, ws, x, lambda_e, lambda_i, z, ai_row_norm1, ae_row_norm1, defer_on_row_gray, opts)`
  judges the bound half, then the sign half (RDV-5), then the row contract (KOPT-1X R2, 1x), stopping at the first that refuses.
  **It reads no data half.** That is exactly m8's inline sequence at the certified exit.
- `detail::CertificateRefusal` loses `kDataHalf`: {kNone, kBound, kSign, kRowGrayDefer}.
- `detail::TerminalGateVerdict` loses `data_half_read`. `holds == (kind == kNone)`, and `row_gray` is still recorded when it is not
  deferred.
- The kOptimal site keeps the walk-side actions (polish revert, gray return, `optimal_row_gray_exits`, status). It is a pure
  refactor of m8. R1 runs a mechanical check: `git diff 191b6d310 <1'> -- src include` adds no call to `certificate_reading` or
  `certificate_data_half_holds` in `walk_engine.cpp`. The neutrality bar is DECLARATION-QPCS-legs-r3 L1.
- The extraction comment and `walk_engine.h` doc state the order without a data half (section 6).

## 2. Which exits are read

- With `QpOptions::stationarity_witness_reading` on, the reading runs at **every kOptimal exit of the walk**, i.e. wherever the
  extracted gate returns `kind == kNone` at the single kOptimal site. It is read before the HVEN_TESTING forced-refusal seam
  (section 4), so a seam-forced refusal is still read.
- With the option off nothing is read and nothing is computed (unchanged).
- Consequence, stated: the read population is now "what production certifies", a superset of the B-era population ("data half
  held"). The exit data-half reading (section 3) recovers the B-era subset as a count.

## 3. The exit data-half reading (adopted by settler ruling)

- **What.** A non-enforcing reading of the data half on the EXPORTED point and multipliers:
  `!detail::certificate_data_half_holds(detail::certificate_reading(qp, ws, x, lambda_e_hat, lambda_i_hat, z_hat), opts.feasibility_tol, opts.optimality_tol)`,
  with the same `eff_opts` the reading receives.
  - It is distinct from the existing `witness_data_half_refusals`, which reads the data half on the WITNESS's (lambda*, z*) in the
    exact and floor tiers only.
- **Where.** Inside `detail::stationarity_witness_reading`, as `StationarityWitnessReading::exit_data_half_refusal` (bool). It is
  computed on every reading that does not end in `kContractError`, whatever its tier (column_local and both skip tiers included).
  A non-finite exported vector reads as a refusal: `CertificateReading::finite` is false and the verdict refuses.
  - Placing it in the reading, not at the call site, means the L4 replay and its offline reference cover it.
  - It runs only inside the option-on branch, so the default path computes nothing.
- **Counter.** `StationarityWitnessCounters::witness_exit_data_half_refusals`, appended LAST in `HVEN_WITNESS_COUNTERS_FIELDS` (after
  `witness_contract_errors`), so every existing offset is unmoved. `kWitnessCountersFieldCount` goes 25 -> 26.
  - `fold_witness_reading` adds 1 per refusal.
  - It is folded at the five SQP sites through the existing `accumulate_witness_counters` (the X-macro table, no per-site code).
- **Not a tier.** It is orthogonal to the tier partition. The partition identity is unchanged:
  sum(tiers) + contract_errors == witness_reads.
  - New identity: `witness_exit_data_half_refusals <= witness_reads - witness_contract_errors`.
- **What it does not give** (limitation, stated): per-tier splits. "column_local passes whose exit data half refuses" cannot be
  derived from the counters. That cross-tab is available per dump from the L4 replay, which records `exit_data_half_refusal` per
  reading.
- **Assertion class** (C639 principle): asserted across builds in L4, as the existing data-half reading is (a verdict, not a
  rounding-scale exact/floor sub-classification).
- **Fixtures** (R1, test-first):
  - FX1, reading-level, must fire: an exported point that passes column-locally (tier column_local) and whose equality row sits
    past `kCertificateGateRowFactor * feas_tol`. Expect `exit_data_half_refusal = true` and tier column_local.
  - FX2, reading-level, must not fire: an exact KKT point. Expect false.
  - FX3, engine-level, both algebras: a QP whose walk m8 certifies but C2 refused. The shape is taken from the deleted fixture
    `QpCertificateData.ARowPastTenFeasTolIsRefusedAndOneInsideIsCertified` (59178fcc5
    `tests/qp/seam/test_qp_certificate_data.cpp`:188), or `Qc8DallasmQp7TheP1aFalseCertificateShapeIsRefused` (:385) if it reaches
    the walk's kOptimal exit unarmed. Expect status kOptimal on m8, `witness_reads = 1`, `witness_exit_data_half_refusals = 1`.
  - FX4: a contract-error reading (non-positive optimality_tol). Expect the exit reading not counted.
  - The partition and exit identities are added to F18, HsBattery and FoldWritesExactlyOneTierPerReading.
- **Mutants** (added to `tests/qp/witness_mutations/run_mutations.py`; each names its killer):
  - ME1: the exit reading reads (lambda*, z*) instead of the exported multipliers. Killer FX1 (the column-local tier has
    lambda* = lambda^, so FX3 at engine level is the second killer; the runner records which kills).
  - ME2: the exit reading is constant false. Killer FX1, FX3.
  - ME3: the exit reading is skipped on non-pass tiers. Killer FX3 (rowless at engine level) or a dedicated FX1b with a refusal tier.
  - ME4: feasibility_tol and optimality_tol swapped in the call. Killer FX1 (tolerances chosen so the swap flips it).
  - ME5: counted on contract errors. Killer FX4.

## 4. Re-homed seams (HVEN_TESTING only, standalone seam executables; production untouched)

- **The exit seam.** At the kOptimal site, in this order: extracted gate -> (option on) witness reading -> HVEN_TESTING block
  `holds = detail::testing::qp_certificate_gate_verdict(holds); detail::testing::qp_certificate_stamp_witness(counters.witness);` -> status.
  - This re-uses m8's existing, currently uncalled `QpCertificateGateSeam` (`certificate_seam.h`; m8 still declares it).
  - `gate_reads` now counts every kOptimal-site verdict with `gate.holds` true. There is no natural refusal at the seam on m8, so
    `gate_refusals` counts forced refusals only.
  - The seam's doc comment is re-worded: it no longer says "data-half verdict"; it is the certified-exit verdict.
  - It sits in `src/qp/walk/walk_engine.cpp` (hven's own Apache-2.0 code, not an MPL-derived session file). It is not a sanctioned
    inside-the-session deviation, so nothing goes to `notices/`.
  - `docs/testing.md` lists it under the HVEN_TESTING seams with this site description.
  - Cost to the production build: none by construction (`#ifdef HVEN_TESTING`, defined only on standalone seam executables). The
    counter evidence of neutrality is legs-r3 L1/L2.
- **`witness_reads` seam counter** (`qp_certificate_note_witness_read`) stays at the witness call site.
- **`stamp_witness`** stays as defined. It now runs beside the re-homed verdict seam (above), so it stamps on every certified-exit
  verdict that the witness branch read.

## 5. Fixture re-premise list (each SUPERSEDED, NOT WEAKENED: the old premise was "C2 enforces"; m8's is "nothing enforces the data half")

| # | test (qpcs-c3 location) | change on qpcs-m8 | why it is not a weakening |
|---|---|---|---|
| 1 | `Gate.HoldsOnAnExactPoint` (`tests/qp/test_terminal_certificate_gate.cpp`:82) | drop `data_half_read` (field removed); keep `holds`, `kind == kNone` | the field no longer exists; the verdict assertions stay |
| 2 | `Gate.BoundHalfRefusesFirstAndStopsTheSequence` (:92), `Gate.SignHalfRefusesAWrongSignedRow` (:103) | drop `data_half_read == false`; keep kind and stop order | as above |
| 3 | `Gate.GrayRowDefersOrIsRecorded` (:113) | keep defer/record assertions; drop `data_half_read` | as above |
| 4 | `Gate.DataHalfVerdictIsTheReturnedVerdict` (:130) | REPLACED by `Gate.DataHalfIsNotRead`: a point failing `certificate_data_half_holds` but passing bound, sign and row returns `holds`, `kind == kNone` | pins m8's production behaviour, which is the inverse premise; a mutant re-adding the data half to the gate is killed by it |
| 5 | `Gate.ExtractedNeutral` (:141) | unchanged in intent; its inline reference sequence is m8's (no data half) | same neutrality claim against the new base |
| 6 | `Witness.ScaffoldingIsNeutral` (:155) | add `witness_exit_data_half_refusals == 0` on the exact point; keep off/on equality with `.witness` zeroed | strictly more |
| 7 | `QpCertificateData.WitnessReadsAnchorTheGateSeamCounts` (deleted host, qpcs-c3 `tests/qp/seam/test_qp_certificate_data.cpp`:1228) | RE-HOMED to a QPC-S-owned `tests/qp/seam/test_qp_witness_seams.cpp`, `QpWitnessSeam.WitnessReadsAnchorTheExitSeamCounts`: same three `decoupled_ineq_qp` cases, both algebras; unarmed `witness_reads == gate_reads` and `gate_refusals == 0` (no natural refusal on m8); a forced refusal is read (`witness_reads == 1`, `gate_refusals == 1`, status kNumericalError) | the identity is re-derived for m8's seam (old: `reads == gate_reads - gate_refusals`, where gate_refusals included natural data-half refusals, which m8 has none of); the forced-refusal leg is kept |
| 8 | F20, the witness fold (deleted host, qpcs-c3 `tests/sqp/seam/test_sqp_qpc_fold_seams.cpp`:142, :164) | RE-HOMED to a QPC-S-owned `tests/sqp/seam/test_sqp_witness_fold_seams.cpp`, `SqpWitnessFold.*`: one fixture per fold site (main subproblem, SOC re-solve, cap retry, elastic rung, restoration phase), with models and per-site attribution by the `qp.mode` trace sink as in the deleted file (59178fcc5 `tests/sqp/seam/test_sqp_qpc_fold_seams.cpp`:68-169, :413-490); forced refusals via the re-homed exit seam drive the retry/elastic/restoration sites; stamp +1 on every read; each `SqpCounters::witness` field == the attributed read count; each site asserts >= 1 attributed read (premise asserted, not assumed) | the old file's coverage of the witness fold is restored in full, per site, with the premise asserted; killers are five fold-drop mutants MF1-MF5 (drop `accumulate_witness_counters` at each site), added to the mutation table |
| 9 | `HsBattery.WitnessReadingPartitionIdentityAndNeutrality` (`tests/sqp/test_hs_battery.cpp`:419) | add the exit identity; rewrite the comment at :457 ("refused later (the data half) are not read") to "every certified exit is read"; `certificate_gate_refusals` equality stays (0 on both) | identities strictly more; only the false comment changes |
| 10 | Engine-level F1 (`F1_ProbeW_EngineLevel`), F21, `EngineLevel_DecoupledProbesReadRowless`, F18, `OptionIsOffByDefault` (`tests/qp/test_stationarity_witness.cpp`:730-890) | unchanged | [derived] these probes took no data-half refusal at B, so m8 runs them identically. Confirmed at first R1 build; any change is a STOP for diagnosis, never an edit of the expectation |
| 11 | Mechanical schema tests: `test_threads.cpp`, `test_sqp_solver.cpp`, `test_start_point_projection.cpp`, `test_callback.cpp`, `test_counters_dump.cpp`, `test_options.cpp`, trace tests and golden `tests/trace/golden/trace_v1/sqp_complete.jsonl` | field count 26; golden re-derived with `HVEN_REGEN_GOLDENS=1` as one DECLARED BREAK in commit 2' (additive nested `witness` object, 26 keys) | declared, re-derived, not silent (CLAUDE.md section 7) |
| 12 | `tests/qp/witness_mutations/run_mutations.py`, L4 tooling (`tests/qp/witness_replay/`) | anchors re-validated on the rebased files; ME1-ME5, MF1-MF5 added; the L4 offline reference (`witness_eval_aligned.py`) gains the exit reading | strictly more |

R1 also carries over, unchanged, the m8 revert's own re-premises of C2-pinned tests (they are m8's, not QPC-S's).

## 6. Docs wording changes (R1, docs and comments only)

- `include/hven/detail/qp/walk/stationarity_witness.h`:10: "whose production data half has held" becomes "at every kOptimal exit
  of the walk (m8 enforces no data half)". Also document `exit_data_half_refusal`.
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
- `include/hven/detail/qp/walk/certificate_seam.h`: the seam docs become "certified-exit verdict" (section 4).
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

Rebased onto 191b6d310 on branch `qpcs-m8`, one built state per hand-off:
- **1'** the extraction without the data half.
- **2'** counters scaffolding (26 fields incl. the exit counter's slot), seams re-homed, golden break declared, re-homed tests
  #7 and #8.
- **3'** the reading plus the C640 snap amendment (qpcs-amend df0c3ca6f..7121e69a4, code and test commits; docs carried as records).
- **4'** the exit data-half reading, FX1-FX4, ME1-ME5, MF1-MF5, docs (section 6).

No trailers. X' = 1'; RDA' = 4' (DECLARATION-QPCS-legs-r3 pins both before any row).

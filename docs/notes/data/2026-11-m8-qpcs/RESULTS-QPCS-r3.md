# RESULTS-QPCS-r3 -- the QPC-S measurement round on m8 (DECLARATION-QPCS-legs-r3 as amended by r4)

> Governing text. `DECLARATION-QPCS-legs-r3.md` (frozen 2026-11-30) governs, **as amended by `DECLARATION-QPCS-legs-r4.md`**. r4 is a
> delta: it supersedes r3 only on the base re-pin (B' = m8 f02e11035 instead of 191b6d310, r4-1 to r4-6) and states that "in every other
> respect r3 governs unchanged". Every bar, STOP rule, instrument spec and the RESULTS contents below are r3's; every B' reference
> reads f02e11035. `AMENDMENT-QPCS-M8.md` stands, read through r4-4. `AMENDMENT-QPCS-SNAP.md` (C640) stands as amended by it.
> `INTERPRETATIONS-r4.md` readings 1-19 are the settler's readings of the frozen text and are applied as recorded.
>
> Premise tags, as r3/r4: **[production]** = what m8 f02e11035 ships; **[offline]** = measured on bench arms, stored rows or test
> runs on this box. **Every number in this file is [offline] unless tagged [production].** Nothing in this round ran in production.
>
> The r3-1 evidence (the B-era L1/L2/L2W/L4 runs on qpcs-c3: 884ad4ffb, 8331d9cd2, 7cbfe0f4c, 37fc04c35, 7121e69a4) is **superseded**
> and is not evidence for this landing; nothing below draws on it.
>
> Method. Every verdict below was re-derived from the recorded gate files under `gate-r3/` (sha256 in section 8), not from a summary
> line alone. Where I could, I also re-derived it from the raw inputs without the round's instruments (section 3, "independent
> re-derivation"). No leg was re-run for this file.

## 0. Summary

The round asked whether the QPC-S code, a read-only "stationarity witness" that judges how well each certified QP exit is
supported, can sit on m8 without changing anything m8 computes, and whether its counters are internally consistent. On the four
corpora (760 cells per arm) and the 134 SENS-Q rows, the code with the reading switched off (X' and RDA') matches m8 bit for bit on
every compared counter, status, objective and solution hash: 750 cells compared, 0 differences, and 10 cells that time out on every
arm. A 1200-second follow-up brought 6 of those 10 to a result, also with 0 differences; 4 still time out everywhere and their
neutrality was not observed. Switched on (RDA'-on), the reading leaves every non-witness column identical as well. Its 26 counters
satisfy the declared identities on every row, and it reads all six declared positive controls. The C++ replay agrees with the offline
Python reference on every asserted field on all 1,116 p7 dumps, under three pairings. All 52 soundness mutants are killed by their
named killers, and the test pass-set at RDA' is m8's set plus exactly the 69 declared new tests, with none failing. Every bar of the
legs that ran passes. The round is not finished, though. L5 (the informational wall-clock leg) was deferred and did not run. L7 (CI on
the landing PR) is still to come, and its instrument does not exist yet. Two 2026-12-03 stops (an incomplete options-digest table at
L1, and the p7 dumps deleted by a disk cleanup at L4) were diagnosed and resumed without changing any row. Section 4 records both.

## 1. Decision

Applying r3-7 and the r3-4 bars to the recorded outputs:

- **Bars of the legs that ran in r3 (L0, L1, L2, L2W, L3, L4, L6): all PASS. No STOP of r3-7 stands.** The STOPs that occurred are
  recorded in section 4: L0 reader defect (reading 18), L1 digest-table refusal (reading 19), L4 missing dumps. Each was resolved
  without patching a row or changing an instrument. Every INSTRUMENTS.txt blob equals its HEAD blob (31/31 lines), and every
  post-leg `preflight_leg.sh` returned rc 0, so STOP 15 did not fire.
- **What this clears.** RDA' = qpcs-m8 5466e5367 (commits 1' 3929c36f6, 2' d75a4d7aa, 3' cea63964f, 4' f16d89393, plus the R1 review
  fixup 5466e5367, on m8 f02e11035) may proceed to its landing PR. If landed, it adds the extracted certificate gate (L1-neutral),
  the 26-field `StationarityWitnessCounters` scaffolding (zero when off), and the option `qp.stationarity_witness_reading`, default
  off. The non-enforcing reading runs only with that option on, and the HVEN_TESTING seams compile only in seam executables. It also
  adds the declared schema break of AMENDMENT section 5 row 11 (the 26-key `witness` object in counters and traces). The landing
  changes no counter, status, objective or x hash on any compared cell (L1/L2). It enforces nothing.
- **What it does not yet clear: shipping.** L7 is a bar (r3-4, STOP 13: "The PR does not merge on a STOP"), and it has not run.
  **L7 = OPEN.** Its precondition is unmet: `legs-r3/l7_check.py` is not committed, and it has no rehearsal and no INSTRUMENTS line.
  `preflight_leg.sh L7` therefore returns rc 1 today, which is STOP 14. Stage 2 for L7 (r3-3) must be completed before the landing
  PR's CI can be read as L7.
- **L5 = DEFERRED (not run).** L5 carries no bar (r3-4), so its absence does not change any verdict above under the frozen bars. Its
  consequences are in section 4.1, and its status needs a ruling (section 5, item 1).

Round decision as the declaration yields it: **QPC-S proceeds to its landing PR. It merges (ships, default off) only if L7 passes
there. Until then, nothing ships.**

## 2. Per-leg verdicts

| leg | bar (r3-4, as r4 reads it) | recorded result | verdict | primary evidence (sha256, first 16 hex; full in section 8) |
|---|---|---|---|---|
| L0 | per build type names(RDA') == names(B') union NEW(69), NEW disjoint from B', FAILED empty, skipped equal; c2_static_guard rc 0 on 1', 2', 3', 4', RDA' | Release: B' 4263 / RDA' 4332, 0 failed, 3 skipped each; Debug: 4263 / 4332, 0 failed, 9 skipped each; MISSING/UNDECLARED/ABSENT/COLLIDING/FAILED/SKIP-MISMATCH none; guard G1-G6 PASS on all five commits | **PASS** | `gate-r3/L0/passset.txt` 2929e540b75a9233; guards 51702efc.., 37e26061.., c7cd234f.., ef485dd4.., 4b1df694.. |
| L1 | X8 vs B8 bitwise on declared columns, four corpora + SENS-Q | 760 cells, 750 compared, 0 differences, 10 NOT-REACHED (NLP-46); SENS-Q 134 rows, 0 differences; rc 0 both | **PASS** | `gate-r3/L1/corpora.txt` 2ab6cef4ea6a679e; `gate-r3/L1/sensq.txt` 36db4d444bb8513c |
| L2 | RD8 vs B8 as L1, plus every `witness.*` 0 on RD8 | 750 compared, 0 differences, 10 NOT-REACHED; SENS-Q 0 differences; no WITNESS-OFF line; rc 0 both | **PASS** | `gate-r3/L2/corpora.txt` ddc393e41aa8d6d5; `gate-r3/L2/sensq.txt` 9fdc766f3f79ee3f |
| L2W | bitwise B8/X8/RD8 on NOT-REACHED cells at 1200 s; still-walled cells "neutrality unobserved" | n = 10 derived by rule; 6 compared, 0 differences; 4 neutrality unobserved; budget terms checked; rc 0 | **PASS** (4 cells unobserved, by name, counted toward no pass) | `gate-r3/L2W/compare.txt` 4982af0acb976210; `gate-r3/L2W/cells-with-store.txt` b06ba2daa33dc373 |
| L3 | (a) non-witness identical to B8; (b) partition identity; (c) contract_errors 0; (d) exit <= reads - ce; (e) 6 controls read >= 1, per-corpus read sum > 0 | (a) 750 compared, 0 differences; SENS-Q 0 differences; (b)-(d) 0 failures; (e) controls 1,1,1,1,1,1; sums 14438 / 14517 / 17858 / 5416 (SENS-Q 108); rc 0 both | **PASS** | `gate-r3/L3/corpora.txt` 24fa691bf8576d21; `gate-r3/L3/sensq.txt` eb1eff893dfbc328 |
| L4 | every asserted field agrees 1116/1116 in offline-strict, offline-production, strict-production; exact/floor differs only on named dumps | 1116/1116 asserted agreement in all three; exact/floor differences only on qpcs_151002_00001, qpcs_151385_00001 (predicted set); identity CHANGED (expected, L4 re-run as planned); rc 0 x3 | **PASS**, with the vacuity limits of section 4.2 | `gate-r3/L4/compare-offline-strict.txt` 1635dd051ab460c9; `-offline-production.txt` 132841118b3756cb; `-strict-production.txt` 6e7aecdc404158af |
| L5 | informational, no bar; non-vacuity: NLP-46 cell list non-empty | not run | **DEFERRED** (not run; STOP 12's L5 clause unexercised) | none; stage-2 evidence `legs-r3/rehearsal-L5.txt` 372719b5f593f073 |
| L6 | every soundness mutant killed incl. ME1-ME5, MF1-MF5; killer parity | 52 mutants, 52 killed, 0 survived, 0 parity-broken, 0 invalid; rc 0 | **PASS** | `gate-r3/L6/run_mutations.txt` f246a45d32aac378 |
| L7 | four CI jobs success exactly once on the PR head; no other job failed | landing PR not opened; `l7_check.py` absent | **OPEN** (pending; stage 2 incomplete) | none |

## 3. Leg results (r3-11 contents)

### 3.1 Arms and pins

From `runner-r3/BINARIES.txt` (sha256 68f010785f8ab66e): B8 hven_sha f02e11035d117c17a76fcf4528cff4e2acaa4e6a (lane sha256 6c4163c4..);
X8 3929c36f6ce921e9ea109eef821b5e8e08670700 (fea520c7..); RD8 and RD8ON 5466e5367680fdc6b39f3a1d4291b0ba7a52ef07 (baebd1f3.., same
binary, RD8ON by lane override). Compiler `clang version 22.1.8 (Fedora 22.1.8-4.fc44)`, Release, harness 903675bc42ed8122862d09c87977f7cb3cb085a3,
lane source ea4463c7a. R-PIN/R-PROV/R-PROTO/R-SCHEMA/R-MODE/R-COUNT/R-ERR are instrument-checked on every store file (reader rc 0).
I confirmed the B8 source tree at `.scratch/legs-r3/arms/B8/src` is at f02e11035, clean.

### 3.2 L0

`ctest_passset.py` (blob b918fe31) on the four junit XMLs: see section 2. `c2_static_guard.py` (blob 49c482ad), base f02e11035, with
`--require-src-change`: CHANGED 2 / 10 / 13 / 13 / 13 files at 1' / 2' / 3' / 4' / RDA'; G1-G6 PASS on each. As AMENDMENT section 1.2
states, a guard pass is a lexical screen and not evidence that C2 is absent. The guarantees are the behavioural fixture
`QpWitnessSeam.C2Guard_DataHalfFailingPointCertifiesKOptimal` (passing, unskipped, in both RDA' L0 XMLs), L1 neutrality and R2 review. The RDA'
trees were built from the worktree, whose `src/ include/ CMakeLists.txt cmake dep` are identical to RDA' (checked by the chain at L0,
`gate-r3/L0/provenance.txt`; re-checked by me for HEAD 63b840325: `git diff 5466e5367 HEAD -- src include CMakeLists.txt cmake dep` is
empty, and `tests/` differ only in `tests/qp/witness_mutations/` (1 file) and `tests/qp/witness_replay/` (3 files), L4/L6 tooling with
no ctest name).

Independent re-derivation (my own parser, not the instrument; canonicalizing gtest byte-dump parameters as reading 18 does): Release
B' 4263 testcases, 0 failed, 3 skipped, 0 duplicate names; RDA' 4332, 0 failed, 3 skipped. Debug the same counts with 9 skipped each.
The multiset difference RDA' minus B' is exactly the 69 r3-5 names, each once. Nothing is in B' but not RDA'. No r3-5 name is in B'.
Skipped sets are equal per build type. **Agrees with the instrument.**

### 3.3 L1 and L2: per-corpus compared / differences / NOT-REACHED

| corpus | cells | L1 X8 vs B8: compared / differences / NOT-REACHED | L2 RD8 vs B8: compared / differences / NOT-REACHED | error rows per arm (B8 = X8 = RD8) |
|---|---|---|---|---|
| TRAIN-238 | 238 | 238 / 0 / 0 | 238 / 0 / 0 | 14 |
| CAP-238-1 | 238 | 238 / 0 / 0 | 238 / 0 / 0 | 14 |
| CAP-238-01 | 238 | 238 / 0 / 0 | 238 / 0 / 0 | 16 |
| NLP-46 | 46 | 36 / 0 / 10 | 36 / 0 / 10 | 7 |
| total | 760 | 750 / 0 / 10 | 750 / 0 / 10 | |
| SENS-Q | 134 rows | 134 / 0 | 134 / 0 | -- |

NOT-REACHED (dnf_wall on every arm, no counters row on any arm; compared on status/outcome only, never counted toward a pass), the same
10 cells in L1, L2 and L3: cutest/BIGBANK sqp-qn; MSS2 default; MSS3 default; MSS3 sqp-qn; READING8 default; READING8 sqp-qn;
TAX213322 default; TAX213322 sqp-qn; TAX53322 default; TAX53322 sqp-qn. (The r3-6 expectation "n may be 10 rather than 11" held. It
was an expectation, not a bar.)

The ERRCOUNT rows are `outcome = error` rows whose status is solver-reported (stalled / numerical_error). They are identical across
arms, and R-ERR passed on them (no void row, no exceptions file, no 100%-error arm). They are results, not harness errors (reading 19).

Independent re-derivation of the L2 witness-zero half: over all 750 RD8 corpora counter rows and all 134 RD8 SENS-Q rows, every
`witness.*` value is 0, and every RD8 SENS-Q row has `grid_witness_mode = 0`.

### 3.4 L2W

Cell list by rule (r3-6), n = 10: the NOT-REACHED list above, all NLP-46. Run terms (`gate-r3/L2W/run-terms.txt`): `--budget-iters 2
--budget-wall-s 1200.0`, co-run width 4, one box-lane acquisition per (arm, label) (runner logs `runner-logs/l2w-*.log`, 2 acquisitions
per arm). Result: 6 compared, 0 differences across B8/X8/RD8, 0 error rows. **Neutrality unobserved (still dnf_wall on every arm at
1200 s), by name:** cutest/MSS3/hven-sqp/default, cutest/READING8/hven-sqp/default, cutest/TAX213322/hven-sqp/sqp-qn,
cutest/TAX53322/hven-sqp/sqp-qn.

### 3.5 L3: tier tables, identities, non-vacuity

Tier tables are the 26 witness fields summed per corpus over RD8ON. The r3-4 L3 row names them "the product QPD calibrates against".
Files: `gate-r3/L3/L3-tiers-<corpus>.csv`.

| field | TRAIN-238 | CAP-238-1 | CAP-238-01 | NLP-46 |
|---|---|---|---|---|
| witness_column_local_passes | 13065 | 12914 | 16065 | 4094 |
| witness_exact_passes | 1125 | 1084 | 1257 | 370 |
| witness_floor_passes | 1 | 1 | 3 | 4 |
| witness_component_only_k4 | 5 | 1 | 7 | 0 |
| witness_component_only_k8 | 6 | 3 | 15 | 1 |
| witness_component_only_k16 | 18 | 72 | 27 | 28 |
| witness_component_only_kinf | 0 | 3 | 2 | 4 |
| witness_rowless_refusals | 16 | 19 | 56 | 408 |
| witness_refusals | 202 | 420 | 426 | 480 |
| witness_size_skips | 0 | 0 | 0 | 20 |
| witness_numerical_skips | 0 | 0 | 0 | 7 |
| witness_sign_refusals | 1 | 1 | 0 | 6 |
| witness_bound_sign_flips | 14 | 14 | 106 | 12 |
| witness_data_half_refusals | 16 | 18 | 8 | 6 |
| witness_scale_floor_binds | 998 | 1082 | 1147 | 145 |
| witness_scale_relative_stationarity_refusals | 8 | 8 | 2 | 21 |
| witness_scale_relative_sign_refusals | 38 | 38 | 1 | 4 |
| witness_scale_relative_witnessed | 0 | 0 | 0 | 0 |
| witness_factorizations | 810 | 1402 | 2004 | 1362 |
| witness_factorization_work | 201430159 | 383937760 | 292958258 | 170068458110 |
| witness_reads | 14438 | 14517 | 17858 | 5416 |
| witness_rounding_excused_passes | 205 | 220 | 765 | 170 |
| witness_magnitude_dependent_passes | 0 | 0 | 0 | 1 |
| witness_clean_passes | 1099 | 1054 | 1146 | 362 |
| witness_contract_errors | 0 | 0 | 0 | 0 |
| witness_exit_data_half_refusals | 143 | 143 | 26 | 24 |

(NLP-46 sums are over its 36 cells that end with a counters row; the 10 NOT-REACHED cells have none.)

- **Identities.** (b) sum of the 11 tier counters + contract_errors == reads: 0 row failures (corpora: 750 rows; SENS-Q: 134 rows).
  (c) contract_errors == 0 on every row. (d) exit_data_half_refusals <= reads - contract_errors on every row. (a) non-witness columns:
  750 compared, 0 differences; SENS-Q 134 rows, 0 differences.
- **Non-vacuity.** Positive controls, witness_reads on RD8ON: C10_STEENBRB_qp2 refactorize 1, border 1; C10_STEENBRB_qp3 refactorize 1,
  border 1; A0_YORKNET_qp3 refactorize 1, border 1 (bar: >= 1 each). Per-corpus read sums: 14438, 14517, 17858, 5416 (bar: > 0); SENS-Q
  sum 108.
- **Exit data-half count**, reported as r3-11 requires: these are **m8 kOptimal exits whose exported point fails the old C2 predicate,
  on the m8 trajectory** (AMENDMENT section 2). Counts: TRAIN-238 143, CAP-238-1 143, CAP-238-01 26, NLP-46 24, SENS-Q 0. They are not
  compared with any B-era figure and do not recover the B-era refusal population.
- Independent re-derivation from the store (`.scratch/legs-r3/store/*/RD8ON/**/counters-hven-sqp.csv`, `sensq/RD8ON.csv`, not
  committed; my own script): per-row (b)-(d) 0 failures on 750 + 134 rows. Per-corpus sums equal the four L3-tiers CSVs exactly. The six
  control rows exist once each with witness_reads 1. Every RD8ON SENS-Q row has `grid_witness_mode = 1`. **Agrees with the instruments.**

### 3.6 L4: the C++ replay against the offline reference

Inputs: the p7 corpus, `dumps-train` 1038 + `dumps-sensq` 78 = 1116 dumps, listing sha256
1a7c651d64899f2ebfefe6f7f4bd004594b4e4d6d25fd554afa12d21250c65d8 (`gate-r3/L4/dumps.txt`). `l4_identity.sh` (blob 2db85049): REF
7121e69a4 vs RDA' 5466e5367 CHANGED in `stationarity_witness.h`, `walk_engine.h`, `stationarity_witness.cpp`, rc 1. That is the expected
report, so L4 was re-run as planned (r3-4 L4 row). Offline reference `witness_eval_aligned.py` (blob 10f0b3b7) in the qpcs venv. Replays
`hven_witness_replay` (source blob 2d48cfd1) in the production-flag RDA' Release tree and in a strict-IEEE tree (`-fno-fast-math
-ffp-contract=off`, `HVEN_FP_MODE=STRICT`; the chain verified from compile_commands.json that `stationarity_witness.cpp` compiles
strict). `compare_l4.py` blob c4fd93f0.

| pairing | dumps | asserted agreement | exact/floor differences | on named (C635/C639) dumps | outside named | rc |
|---|---|---|---|---|---|---|
| offline vs strict | 1116 | 1116 / 1116 | 0 | -- | 0 | 0 |
| offline vs production | 1116 | 1116 / 1116 | 2 | qpcs_151002_00001, qpcs_151385_00001 | 0 | 0 |
| strict vs production | 1116 | 1116 / 1116 | 2 | qpcs_151002_00001, qpcs_151385_00001 | 0 | 0 |

Tier counts: offline and strict column_local 506, exact 179, floor 3, component_only 17, rowless 207, refusal 204. Production is the
same except exact 177 and floor 5. The two predicted dumps (an input-identical pair, `dedupe-input-hash.txt`) move exact to floor.
Reported (not asserted) differences: snapped_rows 5 / 20 / 23 dumps, rho-tied winning class 3 / 1 / 3, winning class 0 / 2 / 1,
rounding_excused 0 / 0 / 1 (qpcs_151312_00001, strict vs production), magnitude_dependent 0 in all.

Independent re-derivation (my own script over the three TSVs; asserted = pass/non-pass, tier class with exact and floor merged,
sign_refusal, bound_sign_flip, data_half_refusal, exit_data_half_refusal, and clean derived as a pass tier with sign, flip and data-half
all 0): 0 disagreements in every pairing. Exact/floor differences are exactly {151002_00001, 151385_00001} in the two production
pairings and none in offline-strict, all inside the named set. **Agrees with the instrument.** See section 4.2 for what this agreement
can and cannot show.

### 3.7 L5: informational table

**Not produced. L5 was deferred and did not run in r3** (section 4.1). r3-11 lists "the L5 informational table" as a RESULTS item, so
this item is missing, not empty.

### 3.8 L6: killer table

`tests/qp/witness_mutations/run_mutations.py` (blob 4a4fe8de) on the RDA' Release tree, baseline-first. Baseline: hven_qp_seam_tests
passes all 1 named killer, hven_qp_tests all 35, hven_sqp_seam_tests all 5. Summary: **52 mutations, 52 killed, 0 survived, 0
parity-broken, 0 invalid, rc 0.** ME1-ME5 and MF1-MF5 are each killed by every killer AMENDMENT section 3.5 / section 5 row 8 names (ME1
by FX5; ME2 by FX1, FX5, FX6, FX3; ME3 by FX6, FX3; ME4 by FX1; ME5 by FX4; MFk by the test of site k). Generated from
`gate-r3/L6/run_mutations.txt`:

| mutant | verdict | named killer(s) | named killers all among those that killed | tests failing | change |
|---|---|---|---|---|---|
| M1 | KILLED | F1_ProbeW_NoPassTier | yes | 5 | component-maximum floor admitted as a pass rank (ev.rho_comp in rank) |
| M2 | KILLED | F3_ReviewProbe_RowlessRefusal | yes | 6 | local floor joined through the global gradient magnitude (a pinned column's /g/) |
| M3 | KILLED | F4_DecoupledSmallCRowlessRefusal | yes | 15 | a global u-floor on the column residual (over the whole problem's magnitude) |
| M4 | KILLED | F3_ReviewProbe_RowlessRefusal | yes | 8 | absorption over non-working inequality rows |
| M5 | KILLED | F10_ResidualAtFiveOtolIsColumnLocal | yes | 1 | tau 1x instead of 10x |
| M6 | KILLED | F13b_ExplicitStoredZeroNeverJoins | yes | 1 | component join over explicit stored zeros |
| M7 | KILLED | F14_OverflowAndNaNAreNumericalSkips | yes | 1 | no finiteness guard and a NaN-dropping comparison: a non-finite column reads as a pass |
| M8 | KILLED | F12_SlackRowPricedOnlyByTheWitness | yes | 2 | data-half witness reading taken on lambda^ instead of lambda* |
| M9 | KILLED | F11_BoundSignFlipAndSignRefusal | yes | 4 | z* sign reading dropped (both the flip and the sign refusal) |
| M26 | KILLED | F11_BoundSignFlipAndSignRefusal | yes | 3 | the sign-refusal reading alone dropped |
| M27 | KILLED | F11_BoundSignFlipAndSignRefusal | yes | 2 | z* on a touched pinned column taken incrementally (z^ + a dlambda) instead of from scratch |
| M10 | KILLED | SkipsFoldAsSkipsNeverPasses | yes | 1 | a numerical skip folded as an exact pass |
| M11 | KILLED | F1_ProbeW_NoPassTier | yes | 4 | one-hop component (columns joined by a row are not expanded) |
| M12 | KILLED | F15_PowerOfTwoMetamorphic | yes | 2 | v2 data weights 1/max/a_ji/ instead of 1/m_i (not row-scale invariant) |
| M13 | KILLED | F6_StaleScaleIsARefusal | yes | 3 | stale scale: the candidate check reads t(lambda^) instead of its own t* |
| M13b | KILLED | F6_StaleScaleIsARefusal | yes | 7 | stale magnitude: the rounding allowance reads m(lambda^) instead of m* |
| M18 | KILLED | F18_ReadingIsNeutral | yes | 12 | the reading writes back into the exported point (x) |
| M18z | KILLED | F18_ReadingIsNeutral | yes | 1 | the reading writes back into z at a bound-active variable |
| M20 | KILLED | F8_ZeroObjectiveScaleFloorReadings, F21_ProbeV6_EngineLevel | yes | 3 | the scale-floor reading keeps max(1, S_rel) |
| M22 | KILLED | F22_ThreadInvariant | yes | 1 | the dense factor's threads are not pinned |
| M23 | KILLED | F23_CheckRunsOverTheComponentNotTheFailingColumns | yes | 4 | the candidate check runs over the failing columns F, not the component C |
| M24 | KILLED | F17_TestedWeightsRecoverTheSmallColumn | yes | 2 | stage 2 (the tested weights) removed (a completeness mutation) |
| M25 | KILLED | FN_NullWinsWhenTheRowIsVisible | yes | 4 | the null candidate removed (a completeness mutation) |
| MS1 | KILLED | FS1_NoiseRowSnapsWhateverTheNoise | yes | 11 | no snap: snap(lambda^) never built, iterates not read through |
| MS2 | KILLED | FS3_JointNoiseRowsSnapTogether | yes | 13 | own-included scale: every row's term (S included) counts in T_k |
| MS3 | KILLED | FS2_SmallNeededMultiplierIsNeverSnapped | yes | 2 | data-only liveness: a column is tested only when its snap-proof part t_out is nonzero |
| MS4 | KILLED | FS2_SmallNeededMultiplierIsNeverSnapped | yes | 4 | absolute snap /lambda_u/ <= kappa_z u |
| MS5 | KILLED | FS1_NoiseRowSnapsWhateverTheNoise | yes | 1 | kappa_z x 10 |
| MS6 | KILLED | FS1_NoiseRowSnapsWhateverTheNoise | yes | 3 | kappa_z / 10 |
| MS8 | KILLED | FS2_SmallNeededMultiplierIsNeverSnapped | yes | 2 | one pass instead of the fixed point |
| FL1 | KILLED | FF_FlipCountsBeyondTheNoiseShare | yes | 3 | the flip reading's noise share nu removed (both sides) |
| MEF | KILLED | FBd_ResidualInsideTheExactAllowanceIsExact | yes | 1 | exact turned into floor at the boundary: the candidate evaluation's exact allowance halved |
| MT1 | KILLED | FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible | yes | 1 | t_out ignores equality rows outside U |
| MP1 | KILLED | FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible, FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible | yes | 6 | the snap test skips pinned columns (entries on free columns only) |
| MH1 | KILLED | FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible | yes | 1 | /Hx/ dropped from t_out (data liveness through g only) |
| MI1 | KILLED | FI_InequalityRowSnapAndOutsideInequalityRow | yes | 1 | t_out's in_in test inverted (inequality rows inside U counted, outside ignored) |
| MI2 | KILLED | FI_InequalityRowSnapAndOutsideInequalityRow | yes | 2 | inequality rows of U get no snap entries |
| MS9 | KILLED | F3P_ThreePassEvictionChain | yes | 1 | the fixed point capped at two passes |
| MSW | KILLED | FS2W_StageTwoWinnerIsReadThroughTheSnap | yes | 2 | stage-2 iterates not read through the snap |
| FL2 | KILLED | FNS_UnsnappedFloorWinnerReadsTheStarNoiseShare | yes | 1 | the flip reading's noise share removed on the star side only |
| C3 | KILLED | FH_ZeroMagnitudeColumnHeldInStageOne | yes | 2 | zero-magnitude weight factor 2^53 -> 1 |
| C4 | KILLED | FR_RefinementWinsInStageOne | yes | 2 | refinement steps 2 -> 0 |
| ME1 | KILLED | FX5_SearchedExactTierReadsTheExportedMultipliers | yes | 1 | the exit reading reads (lambda*, z*) instead of the exported multipliers |
| ME2 | KILLED | FX1_ColumnLocalExitRowPastTenFeasTolRefuses, FX5_SearchedExactTierReadsTheExportedMultipliers, FX6_NonPassTierStillReadsTheExit, FX3_KnownC2RefusalIsReadAndCountedOnBothAlgebras | yes | 4 | the exit reading is constant false |
| ME3 | KILLED | FX6_NonPassTierStillReadsTheExit, FX3_KnownC2RefusalIsReadAndCountedOnBothAlgebras | yes | 2 | the exit reading is skipped (false) on non-pass tiers |
| ME4 | KILLED | FX1_ColumnLocalExitRowPastTenFeasTolRefuses | yes | 1 | feasibility_tol and optimality_tol swapped in the exit call |
| ME5 | KILLED | FX4_ContractErrorCountsNoExitRefusal | yes | 1 | an exit refusal counted on contract errors |
| MF1 | KILLED | MainSubproblemReadsAreFolded | yes | 4 | the witness fold dropped at the main subproblem site |
| MF2 | KILLED | SocResolveReadsAreFolded | yes | 1 | the witness fold dropped at the SOC resolve site |
| MF3 | KILLED | CapRetryReadsAreFolded | yes | 1 | the witness fold dropped at the cap retry site |
| MF4 | KILLED | ElasticRungReadsAreFolded | yes | 2 | the witness fold dropped at the elastic rung site |
| MF5 | KILLED | RestorationPhaseReadsAreFolded | yes | 2 | the witness fold dropped at the restoration phase site |

Completeness mutants on the p7 dumps (`run_l4_mutations.py`, which declares no rc and no bar, so reported only, reading 15;
`gate-r3/L6/l4-mutations.txt`): baseline replay vs offline 0 tier mismatches. C1 (stage 2 removed) KILLED, 38 tier mismatches. C2 (null
candidate removed) KILLED, 0 tier mismatches, 27 dumps changed. C3 (zero-magnitude weight factor 2^53 -> 1) KILLED, 3 tier mismatches.
C5 (row snap removed) KILLED, 61 tier mismatches. **C4 (refinement steps 2 -> 0) SURVIVED**: 0 dumps changed on p7. Diagnostic D1
(strict FP) 0 tier mismatches, 25 dumps changed. Runner rc 1, recorded as non-gating. C4's analogue in the unit-test mutation table
(`C4`, "refinement steps 2 -> 0") is killed by `FR_RefinementWinsInStageOne`, so the refinement is covered by a fixture, not by p7.

### 3.9 L7

Not run (landing PR not opened). Run id and per-job conclusions: none yet. `l7_check.py` does not exist (section 1).

### 3.10 Instrument blob shas the cited outputs were produced by

From `legs-r3/INSTRUMENTS.txt` (sha256 6bc04b428fa12946). Each equals `git rev-parse HEAD:<path>` at 63b840325, checked line by line:

| leg(s) | instrument | git blob |
|---|---|---|
| L0 | legs-r3/ctest_passset.py | b918fe31cad02b8ab593cfbfe772ec5d779440ed |
| L0 | legs-r3/c2_static_guard.py | 49c482aded8bb90ce58aa77ec4e3fedc362ecceb |
| L1, L2, L2W | legs-r3/qpcs_compare_r3.py | 6397c5bdde82d3ae9a28c3c783881eb913eb94be |
| L1, L2, L3 | legs-r3/sensq_compare_r3.py | a4027ef15a0893e5244d60bce3f1748178db45a0 |
| L1, L2, L2W, L3, L5 | legs-r3/r3core.py | fcd96dedd63223697e2ccde71556bee456e1c0e2 |
| L2W | legs-r3/l2w_cells_r3.py | fd64d8c9dd3cb285d22344a0afb1e456bc047f88 |
| L3 | legs-r3/qpcs_l3_reader.py | 654a63cdce2bb05d30c8140cb3ccc74306d9e4c9 |
| L4 | legs-r3/l4_identity.sh | 2db850491968ce46043bbcc07ed5e760ae5175ab |
| L4 | tests/qp/witness_replay/compare_l4.py | c4fd93f030cb273486d72cc6ce34145d3bce78c4 |
| L4 | tests/qp/witness_replay/witness_eval_aligned.py | 10f0b3b76f4bced38fc9fcce6335d5cded2600cf |
| L4 | tests/qp/witness_replay/witness_replay.cpp | 2d48cfd1fed9f98389cc58d399185153095e1c11 |
| L6 | tests/qp/witness_mutations/run_mutations.py | 4a4fe8de6168836293ffffb7a62e23318e7c9549 |
| L5 (not run) | legs-r3/l5_cells_r3.py, legs-r3/qpcs_l5_report.py | df40b696ac0be834153d3671c6fcf2ff2561da4a, d64bf1967b9d3fb9fd629db4a268b1fcabfd4ae2 |
| all | legs-r3/preflight_leg.sh | 69f4bc5e81c816a26855625169c2805b38cf29b2 |

## 4. Disclosures

### 4.1 L5 deferral

- **What.** L5 (wall-clock, serial `box-lane --exclusive`, SENS-Q plus every NLP-46 cell with witness_factorizations > 0 in its L3
  RD8ON row, RD8ON against RD8) was not run. Its stage 2 was completed: INSTRUMENTS lines for `l5_cells_r3.py` and `qpcs_l5_report.py`,
  `legs-r3/rehearsal-L5.txt`, `runner-r3/L5-RUNMODE.txt` = `serial`. No L5 row exists. `.scratch/legs-r3/store-l5/` holds only
  `NLP-46/tier-assignment.csv`.
- **Recorded reason.** The only records are the header of `runner-r3/chain_r3.sh` ("settler ruling: QPC-S is a tier-1, default-off,
  measurement-only round; L5 is DEFERRED and is not run here, and L7 is the landing PR's CI, not a box leg") and the message of commit
  7e315db91, which introduced the chain ("L5 deferred by settler ruling"). **No frozen document records it**: not the declaration,
  not r4, not either AMENDMENT, not INTERPRETATIONS-r4. r3-10's order places L5 before RESULTS.
- **Consequence for the decision.** None under the frozen bars: L5 is "informational only; no bar". It does not stand between this
  round and the landing PR.
- **What is lost.** (i) The r3-11 RESULTS item "the L5 informational table" is missing (section 3.7). (ii) STOP 12's L5 clause (an empty
  L5 NLP-46 cell list) was never exercised. (iii) AMENDMENT section 2 assigns the scaffolding's fold cost, the 26 zero-adds per fold
  that `accumulate_witness_counters` executes at five SQP sites **with the option off**, to "the L5 wall ratio (informational)". So the
  only runtime cost the default-off landing adds to every production solve is **unmeasured in r3**: L1/L2 prove counter identity,
  not wall time. (iv) The option-on wall cost of the reading is unmeasured. Nothing about the runtime cost of QPC-S, on or off, can be
  claimed from this round. Needs a ruling (section 5, item 1).

### 4.2 L4 vacuity

- **Anticipated limitation (reading 14, `legs-r3/rehearsal/l4/PROVENANCE.txt`).** The exit data-half field `exit_data_half_refusal`
  is 0 on all 1116 p7 dumps on every side, because the p7 exports all satisfy the data half. L4's agreement on that field is therefore
  vacuous: it shows 0 = 0 1116 times and cannot detect a reading that wrongly returns false. The field is covered non-vacuously by
  L0: FX1, FX3, FX5 and FX6 assert `true` and pass, unskipped, in both RDA' junit XMLs (Release and Debug), and L6's ME1-ME5 are each killed. The disagreement path of
  `compare_l4.py` on the field is exercised only by rehearsal case 32 (a planted flip, `legs-r3/rehearsal-L4.txt`).
- **Found while re-deriving it (not stated in reading 14):** on all 1116 dumps, **`sign_refusal` and `data_half_refusal` (the
  witness's data half) are also 0 on all three sides**. L4's agreement on those two asserted fields is just as vacuous. The asserted
  fields with positives on p7 are the tier class (all six tiers populated), pass/non-pass, `bound_sign_flip` (13 dumps) and `clean`
  (692 dumps). Sign and witness-data-half readings do occur on the corpora (L3: sign_refusals 1/1/0/6, data_half_refusals 16/18/8/6),
  but L3 checks only identities there, not agreement with an independent reference. Their correctness rests on the unit fixtures (F11,
  F12, FF, FX5) and their mutants (M8, M9, M26), all killed.
- **What L4 can show:** on this fixed corpus, the production C++ reading, a strict-IEEE build of it, and the offline Python reference
  agree on the pass/non-pass verdict, the non-pass tier, the flip reading and clean on every dump. Exact/floor moves only on the two
  dumps predicted by C635/C639. **What it cannot show:** correctness of exit_data_half_refusal, sign_refusal or data_half_refusal on
  real inputs (no positives); behaviour off the p7 distribution (p7 is the in-sample set of the search constants, r3-12); or
  independence, since 26 input-identical dump pairs leave 1090 distinct inputs (`dedupe-input-hash.txt`).

### 4.3 Reading 19 and the L1 refusal and relaunch it resolved

- **The refusal.** The first L1 corpora read (2026-12-02T19:04:45Z, head e24ae4cc9) returned rc 2. That is STOP 7, and the chain wrote
  `chain-r3.STOPPED`. Every B8 and X8 block containing HS071 was refused with R-MODE "no OPTIONS-DIGESTS entry for (arm, label,
  h1-bootstrap)" (12 refusals, 0 compared). The output is kept as `gate-r3/L1/corpora-run1.txt` (sha256 6e035c186d1eeeca) /
  `corpora-run1.rc` (rc=2).
- **Cause (reading 19).** `OPTIONS-DIGESTS.txt` was produced from health cells that sampled only the first problem per harness set-id.
  HS071 carries set_version `h1-bootstrap`, a declared pin alias of `hs-27 v2`, so the table lacked its keys.
- **Fix.** Commit 63b840325 appended 24 entries (4 arms x 6 labels; 80 lines in all). Each is a copy of the same (arm, label) digest
  under `hs-27 v2`. No instrument blob changed. The L1 rows were neither voided nor re-measured. Only the reader step re-ran, after the
  STOPPED file was removed (relaunch 2026-12-03T11:02:22Z, head 63b840325). Result rc 0, 750 compared, 0 differences.
- **Verified here.** The table has 80 entries, 24 with `h1-bootstrap`. Each h1-bootstrap entry equals its `hs-27 v2` sibling. Over all
  3040 `results.csv` rows of the store (4 arms x 760), 0 rows lack an entry and 0 digests disagree. That includes the 18 B8/X8/RD8 and
  the 6 RD8ON h1-bootstrap rows, the latter measured after the fix at L3 and checked by the L3 reader (rc 0). The fix did not loosen
  R-MODE: every row is still bound to exactly one expected digest.
- **Classification.** The settler recorded this as a reading ("wiring correction, class (a)"). `OPTIONS-DIGESTS.txt` is not an
  INSTRUMENTS blob, but it is an R-MODE input that r3-4.1 says is "written at stage 2 from the R3 health cells". The 24 entries were
  written after L1's first row and derived from the declared alias, not from a health cell. I apply reading 19 as recorded, and so
  L1/L2/L3 PASS. Whether it is a reading or a stage-1/stage-2 change needing a successor (r3-3 non-waiver) is a ruling (section 5,
  item 2). The rehearsal gap is registered in reading 19 as a kit rider.

### 4.4 The L4 stop and restore of 2026-12-03

- **Stop.** At 2026-12-03T19:15:27Z (pid 3489345, head 63b840325) L4 passed preflight, then `l4_identity.sh` (rc 1, CHANGED, expected),
  then STOPPED at step `dumps`: "p7 dump counts 0/0 are not 1038/78". The chain log shows `ls` failing on both dump directories. Cause,
  as reported to me: a disk cleanup removed `/home/ghecht/Projects/hven/.claude/worktrees/qpcs/.scratch/p7` and `.../qpcs/.scratch/venv`.
  The stop record is kept verbatim as `gate-r3/chain-r3.STOPPED.L4-sweep-20261203` (sha256 1fb0e054e8193ea5). No L4 row existed. The
  chain had checked the dumps before building or running anything, so the stop fired before any L4 output.
- **Restore, as reported to me.** p7 was restored from `/home/ghecht/hvb-data/archive/scratch-2026-12-03/` (17304 files + 1116
  symlinks, 100% sha256/size match to MANIFEST). The venv was rebuilt to the committed PROVENANCE record (python 3.13.12, numpy 2.5.5,
  scipy 1.18.1). The offline-p7 reference reproduced byte-identical to the committed rehearsal file. L4 was relaunched with the owner's
  approval and completed at 19:54:22Z (pid 3767364), followed by L6 and `chain-r3.DONE` at 20:03:25Z.
- **What I verified myself.**
  - My own script, read-only, over the archive's `MANIFEST.tsv`: every p7 row matches on disk, 17304 files (sha256 and size) and 1116
    symlinks (target). 0 mismatches. 0 on-disk entries absent from the manifest.
  - Current dump counts 1038 / 78. Listing sha256 1a7c651d64899f2ebfefe6f7f4bd004594b4e4d6d25fd554afa12d21250c65d8, equal to
    `gate-r3/L4/dumps.txt`. **Limit:** `legs-r3/rehearsal/l4/PROVENANCE.txt` records only the 16-hex prefix `1a7c651d64899f2e...`, so
    the committed record can be matched to 64 bits, not in full.
  - The venv interpreter reports python 3.13.12, numpy 2.5.5, scipy 1.18.1. PROVENANCE names numpy 2.5.5 and scipy 1.18.1 but no
    python version.
  - `gate-r3/L4/offline.tsv` is byte-identical to the committed `legs-r3/rehearsal/l4/offline-p7.tsv` (both sha256 2af78c4b3c8a8881..).
    The restore check's own output in the session scratchpad (`offline-check.tsv`) has the same sha256.
  - `gate-r3/L4/replay-production.tsv` is byte-identical to the committed `legs-r3/rehearsal/l4/replay-p7.tsv` (fddd06279c41a22a..),
    built at a different commit (10667c8a2) with the same replay source blob 2d48cfd1. The strict replay has no committed predecessor.
  - The L4 outputs (section 3.6) were re-derived independently.
- **What I could not verify.** The relaunch's own chain log (pid 3767364): `.scratch/legs-r3/chain.log` ends at the 19:15:27Z STOP,
  and I did not find the relaunch's stdout. The L4/L6 run is attested by the step logs (`runner-logs/L4-*.log`, `L6-build.log`), the
  step markers, the gate outputs and the `.done` markers, not by a chain log. The owner's approval of the relaunch is as reported to
  me. The venv package set beyond numpy and scipy was not compared.

### 4.5 Other deviations and observations found in the evidence

1. **L0 ran twice (reading 18).** The first L0 (head 7e315db91, 2026-12-01) stopped at `ctest_passset.py` rc 1 on 176 MISSING lines
   per build type: an instrument defect in gtest byte-dump name identity, 0 failed tests. The instrument was fixed before any L0
   verdict (7b0f0e7b1, 32c1167e2, e24ae4cc9) and L0 re-ran fresh on 2026-12-02 at head e24ae4cc9: builds incremental, all four ctest
   runs fresh. The superseded outputs sit, uncommitted, in `.scratch/legs-r3/superseded/L0-run1/`. As a consequence L0 ran at head
   e24ae4cc9 while every later reader ran at 63b840325. The only difference between them is `INTERPRETATIONS-r4.md` and
   `runner-r3/OPTIONS-DIGESTS.txt` (neither is an L0 input).
2. **Pre-row preflight records were overwritten on relaunch.** `gate-r3/L1/preflight-pre.txt` is the 2026-12-03T11:02:22Z relaunch's.
   `gate-r3/L4/preflight-pre.txt` is the 19:52:45Z relaunch's. The original pre-row preflights (L1 2026-12-02T14:47:15Z rc 0; L4
   19:15:27Z rc 0) are attested only by `runner-logs/chain.log`. r3-3 asks that the leg's first-act preflight output be committed with
   its evidence. Since every INSTRUMENTS blob is unchanged since then, the relaunch preflight is equivalent, but it is not the original
   file.
3. **Co-run on two lanes at once.** The arm runs place co-run legs on both 4-core lanes concurrently (e.g. B8 TRAIN sd/sqp-qn on lane 0
   cpu0-3 while CAP legs ran on lane 1 cpu4-7). Each store file's core map is width 4, distinct physical cores, no SMT siblings
   (R-PROTO passed). This is within the CLAUDE.md section 7 co-run terms for deterministic counter columns, and no wall-clock is quoted.
   NLP-46 solo-tier cells ran under `box-lane: exclusive` (runner logs).
4. **Build trees for L4 production replay and L6.** Both used the worktree's RDA' Release tree at HEAD, not a checkout of 5466e5367.
   They are equivalent for `src/ include/` (empty diff), and the test tooling blobs are the INSTRUMENTS ones.
5. **Completeness mutant C4 survived on p7** (section 3.8). No bar.
6. **Committed evidence beyond the chain's own outputs.** `gate-r3/runner-logs/` holds verbatim copies of `.scratch/legs-r3/chain.log`
   and `.scratch/legs-r3/chain-logs/*` (26 files, byte-compared after copy), committed because r3-10 makes the runner logs and
   box-lane hold lines the attestation for PROCESS-ATTESTED conditions. The four L0 junit XMLs (about 15.7 MB) are committed because
   they are the L0 reader's inputs. The stores (`.scratch/legs-r3/store*`) are not committed. The declaration does not require them,
   and the readers' outputs plus R-PIN/R-PROV bind them.

## 5. Items needing an owner ruling

1. **L5.** The deferral is recorded only in `chain_r3.sh` and a commit message, not in a frozen document or in INTERPRETATIONS. Rule
   whether it stands under r3-3's non-waiver as recorded, or needs recording (an INTERPRETATIONS line or a successor). Decide when L5
   runs: before the landing PR, after it, or retired. Until it runs, the default-off scaffolding's per-solve wall cost, which AMENDMENT
   section 2 assigns to L5, is unmeasured.
2. **Reading 19's classification.** Confirm that appending 24 alias-derived entries to the R-MODE digest table after L1's first row is
   a reading and not a change needing a successor. If it needs a successor, L1/L2 (and L3's R-MODE) would restart from their first rows
   under it.
3. **L7 stage 2.** `legs-r3/l7_check.py` must be committed and rehearsed (r3-8 case 34, r3-3), with its INSTRUMENTS line, before the
   landing PR's CI can be read. Today `preflight_leg.sh L7` returns rc 1 (STOP 14).
4. **Evidence size.** About 22 MB of junit XML and runner logs are committed under `gate-r3/`. Confirm, or direct them to
   `$HVB_DATA` with a pointer.
5. **Vacuity beyond reading 14.** L4's sign_refusal and data_half_refusal agreement is vacuous too (section 4.2). Decide whether this
   needs recording, or a non-vacuous L4 input before a later round leans on L4 for those fields.

## 6. Provenance stamp

- Toolchain: clang version 22.1.8 (Fedora 22.1.8-4.fc44), Release, no LTO, sequential MKL (arms, per BINARIES.txt); python 3.13.12 (readers); git 2.56.1; bash 5.3.9. Offline reference venv python 3.13.12, numpy 2.5.5, scipy 1.18.1.
- Hardware: host `fedora`, AMD Ryzen 7 5800X3D 8-Core Processor (8 physical cores, 16 logical), Linux 7.2.12-200.fc44.x86_64.
- Dates: legs 2026-12-02T14:05Z (L0) to 2026-12-03T20:03:25Z (`chain-r3.DONE`); this file 2026-12-03.
- Commits: evidence head qpcs-m8 63b840325bfdf25be16e3988e6e919a68e19d53b (L0 at e24ae4cc943684ff332c2bcfca3f81d506ba7906); arms B8 f02e11035, X8 3929c36f6, RD8/RD8ON 5466e5367; harness 903675bc42ed8122862d09c87977f7cb3cb085a3. This file is committed on qpcs-m8 directly after 63b840325.
- Measurement protocol: counter legs co-run, width 4 per lane, one process per pinned physical core, SMT siblings idle, MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 (store headers). No wall-clock number in this file is quoted as a measurement.

## 7. Governing and input documents (sha256)

| file | sha256 |
|---|---|
| DECLARATION-QPCS-legs-r3.md | 1ecd2798a71e50d9abec22509d305553718c64ce6588bfcab2be5d1b85c9cb5c |
| DECLARATION-QPCS-legs-r4.md | e78f4e2b46285c15fcc9e6a915168ac3649a308f735e2d1d5c5ea58e02d81433 |
| AMENDMENT-QPCS-M8.md | 00e30c1c564303b30eb111a0680549b01c761a6e4361bad1355c385040e6200d |
| AMENDMENT-QPCS-SNAP.md | c7abe0a607554228d460a9124cb658f03027e1986ce12c71c549d254721f858a |
| INTERPRETATIONS-r4.md | 7469e96fa9d8d47fdf147c0f8bdfdc0310c16b4a4d2ecac983a18949c75b8a1d |
| legs-r3/INSTRUMENTS.txt | 6bc04b428fa1294652a9cb2c0a655e92b2fa0e227ced15698824dca96c723599 |
| runner-r3/BINARIES.txt | 68f010785f8ab66e3c7ce3ad0ade9a8de8e6e8cc15608aba136689260cc8c001 |
| runner-r3/OPTIONS-DIGESTS.txt | 4b78d04d9ff21e3ea02cfb7413ad995832e100cef40aea00281529f49cf32827 |
| runner-r3/chain_r3.sh | 66b479e05fb6628856933952a23f23df7ba9234f75b19882c1bc96c7513b8421 |
| runner-r3/L5-RUNMODE.txt | 1528df5875b0f958cf884a8e86db5b88ff85f0e1e7fa58a2c6ad7028bd9f58e0 |
| legs-r3/rehearsal-L4.txt | d3bacdd2a735f45de9401e0ce8664b7b0bff326ac56860c6dd2207022ad87cf0 |
| legs-r3/rehearsal-L5.txt | 372719b5f593f0732c819fe9147f6f353e6a710be25c2d85aaaabd7458a4ce3e |
| legs-r3/rehearsal/l4/PROVENANCE.txt | caf50319febc127c6235f2b5804194165ce661798d039dc9bf47a8a2f7da5cdc |
| legs-r3/rehearsal/l4/offline-p7.tsv | 2af78c4b3c8a8881ccc5a043e0095ca27c6ea8220f4ce929ffd6c8561ba2df66 |
| legs-r3/rehearsal/l4/replay-p7.tsv | fddd06279c41a22a042c8c333126113572c65f11ed6eb8ae503f18d8ca887497 |

## 8. Evidence index: every file under gate-r3/ (sha256, path relative to gate-r3/)

```
b4abccfdc87e9f6115f1f0dc32146b6a02ef6015065c70a3c3add5fa99c30ca7  chain-r3.DONE
1fb0e054e8193ea5e7931f10b977d876f622bb39e93abd4bc7ea3815e41f5fc8  chain-r3.STOPPED.L4-sweep-20261203
5f0912f79226766311f8d415d5a84dbe7e6d1e8d91399e03653ae52a4f01246b  L0/ctest-bprime-dbg.junit.xml
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L0/ctest-bprime-dbg.rc
e743de04b81fdcf4e410c25cbe10a92e124c9db90a3b6860e95d4955add7364b  L0/ctest-bprime-rel.junit.xml
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L0/ctest-bprime-rel.rc
f963874a63f824ea414ea5d023cc23c6228c2cb8289807f73769e7fb9184585a  L0/ctest-rda-dbg.junit.xml
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L0/ctest-rda-dbg.rc
b775844649eab0e74bd045db8a4950e42c2904e54617fa8ae0ddad544446084a  L0/ctest-rda-rel.junit.xml
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L0/ctest-rda-rel.rc
a56aaf92d16d45f78454a3d6af30b2eaf329503b1c745ce34397b5fc389b0ffb  L0.done
51702efcb2c6f4bb1030b3dad3f6bffc8f1e5103d9c9bcf0b5cbec23c58596e8  L0/guard-3929c36f6.txt
4b1df694c581fd0a180a8f2ce2cdabc8c696ecbe20e92b70baf33ee3e5f5863d  L0/guard-5466e5367.txt
c7cd234f757fd45f744537d16b278ed38ed8bcf31b913a842775e88994d9c33c  L0/guard-cea63964f.txt
37e2606116d783dc1ac12aea51b871ac2e11851ef402698c5d871f239b7b5734  L0/guard-d75a4d7aa.txt
ef485dd4671aab8eca2eedde3c71fa34527bc69b3b4ee4daac2eb55b7506e47f  L0/guard-f16d89393.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L0/passset.rc
2929e540b75a9233efd70f805a1d037f574182dcdaf3b266bb31143455e47ce8  L0/passset.txt
463c692e607d9c6da92ddbf202fe0a6c10a1400414ece7ce685c7f0f89c7658a  L0/preflight-post.txt
33b9d610d4a046813e493ad0b71a60758aa288258eb28a9f45ea95ca7796a991  L0/preflight-pre.txt
4207fefa27f493d325fbcbe622d36bcabd230f2ac100c58d9719bccf49f49f0e  L0/provenance.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L1/corpora.rc
9830ce9d409097e8147e1ce53d55c9b0539a7344c241bd2caad75ca441f08355  L1/corpora-run1.rc
6e035c186d1eeeca21b2d8e1b8497df785ce37df8d7ec7ffa2efdee1794fa6c9  L1/corpora-run1.txt
2ab6cef4ea6a679e9e2f68aa3a90a2432cf575bf7e6aaa4c9fbe47ab7048ab9e  L1/corpora.txt
208ca24d492e7fd3522eba741015579f26ebc6e02a0084a68e590d8cfc2dab7b  L1.done
7b2e1a6a42dc7f9342769a174a3a2019accba386aa306a8b128b2f7d5d1aae4b  L1/preflight-post.txt
76520b83ed1c8b8c91752b8051913a4863177a2aa96ce2208d36db53fbd1b4af  L1/preflight-pre.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L1/sensq.rc
36db4d444bb8513ce228fdb1fc7aaab8e0ccaadda591425e49c735de90c00d74  L1/sensq.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L2/corpora.rc
ddc393e41aa8d6d5a7fb5aaf629ad85f4373db5bbd1efc20e53696544c2675fb  L2/corpora.txt
9594b67812e9ae9d1fcd15b8ee806b13bfc1eddc993673782fca1daad226064c  L2.done
819f0eba2dd3ca1c2168ec194aedfb19cef5e72de908ea583a20d27c8d3e4792  L2/preflight-post.txt
ecd3bc982e1e503bea0663c4cf1ff2d7e69a1dbd53c86407cc205c4a027d4231  L2/preflight-pre.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L2/sensq.rc
9fdc766f3f79ee3fdbbeb151068ea3ac1a2b9cc9d6fd0d8ab6f5b163d483a129  L2/sensq.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L2W/cells.rc
68facce5b482919ae7df3d2b53fcab4db74024f9d6304ce5407f282a7e9c88f3  L2W/cells.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L2W/cells-with-store.rc
b06ba2daa33dc373665201262b825537856d8709ea0d58c71932e447b6b12cfe  L2W/cells-with-store.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L2W/compare.rc
4982af0acb9762104baca94186d9ac2de3b235cf7908301d5730964c7a05c9ca  L2W/compare.txt
83b389cf2ac356e644e29798392afce83ad5f470ba5ea96272fd64d37eb988bf  L2W.done
5518a257d8f33617b852b5239bb7c3debfcb3ac2bec1b0c6c400999d5e3ffd08  L2W/L2W-cells.txt
61bb620a80d212b5fc9a03979eb2ac58ed5b741f9fcd86f3790cc5524cdb45b4  L2W/preflight-post.txt
b38addf15c30c8beaa764f51457811b748bb792ad94a7ac866253823fd2d5bc4  L2W/preflight-pre.txt
e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  L2W/run-terms.err
1d3cee78b996a7ef424d9864f38ded1e32ebddbb9f0b72a1c275e3e7d0546794  L2W/run-terms.txt
5518a257d8f33617b852b5239bb7c3debfcb3ac2bec1b0c6c400999d5e3ffd08  L2W/with-store/L2W-cells.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L3/corpora.rc
24fa691bf8576d21e81dc333859005265fb76c664fbd785221f109097c98df53  L3/corpora.txt
ba9a2215533adaf627854160a926394b6e15cef156e92a42b92d00e2367ed57d  L3.done
7c64bc27f435a8a9b2b3f3c1dd5d0e900983ba3d83767ecbad96f3e0564077fe  L3/L3-tiers-CAP-238-01.csv
887f5d6b8af370d42a1f3ac099e267837215d6f29bea27892a80dab5d5414011  L3/L3-tiers-CAP-238-1.csv
5458d00f837ec2f1d6d2e132a330ce3f9098e12e576f9b18286c9212f5118658  L3/L3-tiers-NLP-46.csv
64e6df8b5e1bd0d55b90bb5d48199751d7fb666fe45adaad41039c3562a7140e  L3/L3-tiers-TRAIN-238.csv
00bec45a904b63d4cf5331dfae2a18ae2ccb3b437d5573f6a1f4290922223a0c  L3/preflight-post.txt
16edc66a301bc3389b41af5a2d039bfefe929c8da7d12a10ed0b4c705fc12045  L3/preflight-pre.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L3/sensq.rc
eb1eff893dfbc3284f9c97159c81a41e6074100ec7aac0acf8caed43635d59df  L3/sensq.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L4/compare-offline-production.rc
132841118b3756cbad0455882ccd2b95e8f0f4fb54a03c767a0e7159ccd8805e  L4/compare-offline-production.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L4/compare-offline-strict.rc
1635dd051ab460c948da725f4369411b88c253eaa58403d6e10a9fdb19491a81  L4/compare-offline-strict.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L4/compare-strict-production.rc
6e7aecdc404158af0a66f04dd58c17dd584d11bea261d4eeff5708ccf9693ff7  L4/compare-strict-production.txt
c86d20985539e95fa454f4f0ed25da629bd88cc520316949495a1b0dba238d32  L4.done
d95c3e468e95c3db647825a3481247562fa1319fb631997ec478db71c6cdaaaf  L4/dumps.txt
e22a88e9ff52c829b8a9c0ee9e0aaae7f97b2add3f9cb468dd5b99c6f1958c13  L4/identity.txt
2af78c4b3c8a8881ccc5a043e0095ca27c6ea8220f4ce929ffd6c8561ba2df66  L4/offline.tsv
7273c6904466ed16577ac02957ce30122710952a16ad9e4ec0e9d2b219265278  L4/preflight-post.txt
e68f9f74e263d115c0e05d38351f353802fbb838056d443b49c9ce9db88bd70a  L4/preflight-pre.txt
fddd06279c41a22a042c8c333126113572c65f11ed6eb8ae503f18d8ca887497  L4/replay-production.tsv
c9e6289bf5b5dac7573eacf7cbcddc5e4be40c5586e8cd0ee9abbbfad8f8b1ef  L4/replay-strict.tsv
88cb81e88cfae2ed1910f526e89c006b2bf4308d46d98b5a3ea7dc104d6039f9  L6.done
762388659b69602f6fcca57726776eda3c677f1b38c036a65b6cd55c214877f5  L6/l4-mutations.rc
d27efa940eee704f10f0cf82443e211c10d1ddb4dec7adc5599cf836046cb1e3  L6/l4-mutations.txt
628ba7e60791f0bf67e09c922a4f4c9d3486d5a04dce2ace78599c6e245cef19  L6/preflight-post.txt
767d9ee0c433d81eb9abee46f029353e47b6854bdad86fd335c222caa4f52c06  L6/preflight-pre.txt
93ff7811a209e2a8479230bbb9b6bc19f7f311d3af383ec350c1db2a7e7d5494  L6/run_mutations.rc
f246a45d32aac3788a12a71a83b6d8fd997851c6e4cfa6a2d8924b6d985323d3  L6/run_mutations.txt
a56b5b1afe842b084481b012e82b679ee3262ec86436c05f4af1979977a59fb5  runner-logs/chain.log
ace20feafe55f9ee15d13757f179bc7b68c419a1727fd0ee27f2f6fa1105334f  runner-logs/L0-build-bprime-dbg.log
d98177815d924d75b0e3ead7b8e36ea71cf8a65a9bbcab74f6d5d0a607608c42  runner-logs/L0-build-bprime-rel.log
6a4c0450c691f4cbfa2db2d5655ad16d3032a66aa423daa202bb257a58c00bf3  runner-logs/L0-build-rda-dbg.log
2772102899adb912ae14a6c82f32311624e1f029ac12db694fa33b473d41d095  runner-logs/L0-build-rda-rel.log
5ab63da14fe14935b9a23e5cd0ef7dfe7d8a73ab4a49d7fa1fe7cdfb08766479  runner-logs/L0-ctest-bprime-dbg.log
de7d491d11cbfc06ff1e817a8073b6b524952eb1c0f8603faf8d0cb8c0da1913  runner-logs/L0-ctest-bprime-rel.log
2976969fbceb1ff69511d630d49626061e77dd96ea390ef18a3c73bab89df985  runner-logs/L0-ctest-rda-dbg.log
20f60c5fb49e8db275f19e9129856836715b415d3c5d06aedbe01078c7605100  runner-logs/L0-ctest-rda-rel.log
14364167c979d59c5f5b1fc34cc640d6d82ca0717a3339ae2093a4a16bba6a28  runner-logs/l2w-B8.log
3936d3f4fb08c8b2ac7e8c22a8cac6e4c379c6064af892ac63d3060ee9c30e32  runner-logs/l2w-RD8.log
b188d590abc1c3be2a7475f5bd9c2715da514d5e46b81b5c42b5f61c312d3d33  runner-logs/l2w-X8.log
a023921ac6e06c6c89f6c15e05bfaf6795b86b676c159b118cba798b82e12dfb  runner-logs/L4-build-prod.log
f4c2961ed31211da4aabc3a35252b5f56ece208507b00da2c40d11d3e4a1e1f6  runner-logs/L4-build-strict.log
b1b57dae50811804953a6d9e5c73cc46cbd82480c10e0394b54ebb65c6c02c76  runner-logs/L4-offline.log
36a1b3b9b8ab492c5ccfda832b5d62c03971bfd210b4116f6a913a15043dce63  runner-logs/L4-replay-production.log
36a1b3b9b8ab492c5ccfda832b5d62c03971bfd210b4116f6a913a15043dce63  runner-logs/L4-replay-strict.log
5fe7f21de7ab757c4c32a6499ae80e6ccf818652fc28b6944f013ddfe2ab7bff  runner-logs/L6-build.log
7f53a41229c2de20113b6569adb14d8bd4c06174efc4e3001fededcc0b555c40  runner-logs/run-B8.log
c5baf8123458f90d4da7dba65372ab08f611fd09cddda827ce22eaf7ba68421f  runner-logs/run-RD8.log
1561b15d18bb4f9e1fbf591d13aa264d609212934939fc54e3db3ab4a9d5c2c5  runner-logs/run-RD8ON.log
e6ca311e0a2641ce7e18dd7145a29acbe8461cbc11329dbae451680a5c9e05f5  runner-logs/run-X8.log
c4f21015de4b8c253fa8834d013d9fbd6f04e9a851a5ad929bc4448822a88235  runner-logs/sensq-B8.log
365b59a66ab64f83ac44764f3f9e94e7b086c8fc33282809d38b9a439b350618  runner-logs/sensq-RD8.log
7ceb5173ed98e1bdda124da8aa7a61c61b8f46d8d76fd43181984ce5422da88f  runner-logs/sensq-RD8ON.log
17d239e2b25f81ad4ef8eb79ae662db3cb3cf4e56cf02134f99a8b503b321d33  runner-logs/sensq-X8.log
```

## 9. Addendum, 2026-12-03: reading 20, L5, L7 stage 2

Added after sections 0-8 were written. Nothing above is changed: the sha256 values in sections 7 and 8 are those of the files when this
file was first committed. Since then, `INTERPRETATIONS-r4.md` (now 46300b67db5595b1494913d2179575846bc9c540030cf7d4cf39ff0e7c19f073)
gained reading 20, and `legs-r3/INSTRUMENTS.txt` (now d758f69c8777ae28fdd4d7c86cb1c212f9b8adc1a9927581e84fba1f83d8a2d6) gained the L7
line. Every number below is [offline].

### 9.1 Reading 20 (owner ruling: the L5 deferral recorded and lifted)

`INTERPRETATIONS-r4.md` reading 20 (commit 6792d4f35) records the deferral's reason (the `chain_r3.sh` header and commit 7e315db91). It
records the consequence: the landing's wall cost was unmeasured. It also records the owner ruling of 2026-12-03: L5 runs as declared,
before the landing PR, informational and with no bar, because runtime neutrality is proven, not presumed. Section 5 item 1 is answered
by it. Reading 20 also states the limit of what L5 can show. RD8 and RD8ON are one binary, and both run the scaffolding's folds, so the
ratio RD8ON/RD8 prices the **option-on reading only**. The default-off scaffolding's cost against m8 (RD8 against B8) is not declared by
L5, `qpcs_l5_report.py` refuses that pair, and it remains **unmeasured**. It is a ruling item.

### 9.2 L5 (r3-4 row L5, r3-4.9): ran

- **Preflight.** `preflight_leg.sh L5` returned rc 0 before the leg (`gate-r3/L5/preflight-pre.txt`) and after it
  (`preflight-post.txt`). The L5 instruments are unchanged (stage 2 at 77d8d29e3).
- **Cells.** `l5_cells_r3.py` on the L3 store gave rc 0 and **n = 28** (`gate-r3/L5/cells.txt`, `L5-cells.txt`). The list is non-empty,
  so STOP 12's L5 clause was exercised and did not fire.
- **How it ran (PROCESS-ATTESTED, r3-10).** The new runner `runner-r3/l5_r3.{sh,py}` (commit 74f11fb1b, rehearsal
  `runner-r3/rehearsal-l5_r3.txt`) runs the harness's own planner and legs (`i19_run.py`, exclusive phase), cut to the 28 listed cells.
  Each base-label leg and each SENS-Q arm took its own `box-lane --exclusive`, so the box was released between every step. One slice
  per arm:
  - Slice 1, RD8, 15:21:55-15:57:43 EST. NLP-46 legs acquired 15:21:55 and 15:36:15; SENS-Q acquired 15:53:44 after waiting for
    other work.
  - Slice 2, RD8ON, 15:57:50-16:29:02. Legs acquired 16:02:54 and 16:12:18; SENS-Q acquired 16:25:02.

  Both slices were inside the 60-90 min bound. The logs are `gate-r3/L5/slice1-RD8.log` and `slice2-RD8ON.log`. Every row is
  `run.mode: serial`, the stage-2 value, which the report checked (RUNMODE).
- **SENS-Q.** 134 rows per arm, 0 CELL_FAIL. `sensq_r3.sh` was changed only to admit the `store-l5` root. The report reads no SENS-Q
  wall (r3-4.9; reading 8), so **no SENS-Q wall figure exists or is quoted**.
- **Outcomes (not a bar; counter identity is L3's).** On both arms the same 10 cells did not end optimal, with equal statuses and
  iteration counts: 6 `error` (YORKNET default and sqp-qn, numerical_error; ACOPR118, STEENBRC and STEENBRG sqp-qn, stalled; STEENBRB
  sqp-qn, numerical_error) and 4 `dnf_budget` (ACOPR57, NET3, STEENBRD and STEENBRE sqp-qn, max_iter). No cell walled. No void row and
  no solver exception occurred, so the report's R-ERR passed.
- **Report.** `qpcs_l5_report.py` returned rc 0 (`gate-r3/L5/report.txt`, blob d64bf196). The store it read is committed under
  `gate-r3/L5/store-l5/` (a byte-identical copy; `gate-r3/L5/SHA256SUMS`).

**L5 informational table** (the report's own rows; serial `box-lane --exclusive`, MKL_NUM_THREADS=1, one solve per arm per cell, no
repeat; wall_s in seconds; informational only, no bar, never compared with a co-run timing):

| cell (NLP-46, hven-sqp) | RD8 wall_s | RD8ON wall_s | ratio RD8ON/RD8 |
|---|---|---|---|
| ACOPP118 default | 42.3314 | 42.483 | 1.0036 |
| ACOPP118 sqp-qn | 6.01614 | 6.20157 | 1.0308 |
| ACOPP57 default | 0.079608 | 0.0819161 | 1.0290 |
| ACOPP57 sqp-qn | 0.165462 | 0.164377 | 0.9934 |
| ACOPR118 default | 49.3115 | 49.4477 | 1.0028 |
| ACOPR118 sqp-qn | 179.175 | 179.162 | 0.9999 |
| ACOPR57 default | 2.01281 | 2.03766 | 1.0123 |
| ACOPR57 sqp-qn | 9.75394 | 9.99436 | 1.0246 |
| BRITGAS default | 180.604 | 181.048 | 1.0025 |
| DALLASM sqp-qn | 8.90392 | 8.97401 | 1.0079 |
| NET3 default | 79.0622 | 80.2993 | 1.0156 |
| NET3 sqp-qn | 78.0654 | 83.7954 | 1.0734 |
| SAWPATH sqp-qn | 165.825 | 168.161 | 1.0141 |
| SMBANK default | 0.11158 | 0.114945 | 1.0302 |
| SMBANK sqp-qn | 4.05684 | 4.14086 | 1.0207 |
| STEENBRB default | 25.2416 | 25.2744 | 1.0013 |
| STEENBRB sqp-qn | 19.2292 | 19.2147 | 0.9993 |
| STEENBRC default | 43.5326 | 43.4902 | 0.9990 |
| STEENBRC sqp-qn | 48.5007 | 48.5026 | 1.0000 |
| STEENBRD default | 26.9419 | 26.9692 | 1.0010 |
| STEENBRD sqp-qn | 30.8564 | 31.4679 | 1.0198 |
| STEENBRE default | 32.0204 | 32.0224 | 1.0001 |
| STEENBRE sqp-qn | 44.0988 | 44.6098 | 1.0116 |
| STEENBRG default | 39.785 | 40.4242 | 1.0161 |
| STEENBRG sqp-qn | 44.2731 | 44.3516 | 1.0018 |
| YORKNET default | 39.2311 | 39.413 | 1.0046 |
| YORKNET sqp-qn | 113.154 | 113.294 | 1.0012 |
| ZAMB2-8 default | 0.266486 | 0.274525 | 1.0302 |

Read as what it is: 28 single-sample ratios, from 0.9934 to 1.0734, which price the option-on reading against the option-off run of
the same binary. One sample per cell gives no noise estimate, so no cell's ratio is called a cost or a gain, and no aggregate is
claimed. **The default-off landing's per-solve cost against m8 is not measured by this table** (section 9.1).

### 9.3 L7 stage 2: complete

- `legs-r3/l7_check.py` (blob d25f56da9346d415ac1d74f88429b4dff7afc1b0) was committed at f06f80c63, before its rehearsal.
- Its inputs (04b664021, driver update b676832ea) are two real run JSONs and 16 variants derived from them. The variants are generated
  deterministically, and each one's planted change is checked against the passing base.
- The evidence `legs-r3/rehearsal-L7.txt` (9ef442784) has **30 cases PASS, 0 FAIL**. They cover r3-8 case 34 (JOB-FAIL, JOB-MISSING,
  JOB-CANCELLED, JOB-UNDECLARED, SHA), case 35 (R-SELF on an altered blob, a missing line, a duplicated line, an unresolvable commit, a
  malformed line, a missing file and the wrong leg; and `preflight_leg.sh` INSTR-MISSING), and every other rc class of r3-4.11
  (JOB-DUPLICATE; JOB-NOT-SUCCESS for skipped, timed_out, null and still running; PARSE in seven forms; rc 2 outranking rc 1).
- Two positive controls pass: the real dispatch run, and an undeclared `cancelled` job, which is not a finding.
- The `INSTRUMENTS.txt` L7 line was added at a2892ab7d. `preflight_leg.sh L7` now returns rc 0, and every other leg's preflight still
  returns rc 0. Section 5 item 3 is answered.
- **Found while building the rehearsal.** `ci.yml` runs `linux-clang-coverage` only when `github.event_name != 'pull_request'`. A real
  pull_request run at 191b6d310 (46347873200) shows that job `skipped`, and `l7_check.py` reads it as rc 1, JOB-NOT-SUCCESS (rehearsal
  case x0). So a PR-event run cannot meet the L7 bar, whatever the code does. A `workflow_dispatch` run at the same SHA (46341112851)
  runs all four jobs and reads rc 0.

### 9.4 L7 verdict (added 2026-12-03, after the landing PR's CI)

The landing PR is https://github.com/GrantHecht/hven/pull/21: head `qpcs-land` at 5e8e96634620c59250ff63f13092eb605662949c (this
file with sections 9.1-9.3), base `m8`. The landing branch keeps the PR head on the SHA that L7 read, so this verdict is committed on
qpcs-m8 only. `preflight_leg.sh L7` returned rc 0 before the reads and after them (`gate-r3/L7/preflight-pre.txt`,
`preflight-post.txt`). Both runs of the head SHA were read with `l7_check.py` (blob d25f56da) on the committed
`gh run view <id> --json headSha,jobs` output (`gate-r3/L7/`):

| run id | event | headSha | linux-clang-release | macos-clang-release | linux-clang-coverage | windows-clang-release | other jobs | l7_check |
|---|---|---|---|---|---|---|---|---|
| 47207423667 | workflow_dispatch on qpcs-land | 5e8e96634 (= PR head) | success | success | success | success | none | **rc 0, PASS** |
| 47207412146 | pull_request (PR #21) | 5e8e96634 (= PR head) | success | success | **skipped** | success | none | **rc 1**, JOB-NOT-SUCCESS linux-clang-coverage |

- **Verdict: L7 = PASS on the dispatch run; it needs an owner ruling.** r3-4 names "CI on the landing PR", but it does not say which
  run of the PR head is L7. `ci.yml` never runs `linux-clang-coverage` on a `pull_request` event (section 9.3), so the PR-event run
  cannot meet the bar, whatever the code does. Read literally, STOP 13 fires on that run. The `workflow_dispatch` run at the same head
  SHA meets every term of the bar: each of the four declared jobs exactly once with `success`, headSha equal to the PR head, and no
  other job failed. This is the QPC landing's precedent (`qpc-land`, run 46341112851). Until the owner rules which run is L7, the
  round decision of section 1 stands: nothing ships.
- **Mac.** The `macos-clang-release` job concluded `success` on a GitHub-hosted macOS runner. L7 reads job conclusions only and records
  no Accelerate or other hardware value, so nothing here stands for a value observed on Mac hardware. No value is filled in.
- **Changes to the PR head.** Moving `qpcs-land` (for example, to carry this section) gives a new head SHA and new CI runs. L7 would
  then be re-read on that head.

- **Settler rulings of 2026-12-03 (ledger C755), recorded here after the paragraphs above were committed.**
  - *Which run is L7 (ruling 1).* L7 is read on the `workflow_dispatch` run **47207423667** at the PR head SHA 5e8e96634: `l7_check.py`
    rc 0, all four declared jobs `success` exactly once, no other job failed. **L7 = PASS.** The `pull_request` run 47207412146 of the same
    SHA returned rc 1 (JOB-NOT-SUCCESS on `linux-clang-coverage`) only because `ci.yml` skips that job on `pull_request` events (section
    9.3). Its rc 1 is recorded and disclosed here. It is **not** a STOP 13, because that run cannot run the coverage job whatever the code
    does.
  - *SENS-Q in L5 (ruling 3).* L5's SENS-Q rows stand as run: 134 rows per arm, 0 CELL_FAIL. **No SENS-Q wall figure exists or is
    quoted** (reading 8: the SENS-Q CSV has no wall column, and the L5 report reads none).
  - *The landing branch (ruling 4).* `qpcs-land` stays pinned at 5e8e96634, the SHA that L7 read. Every later piece of evidence (reading
    21 and L5b, the reading 19 demonstration, this section) is committed on `qpcs-m8` only, so the PR head and its CI reading do not move.

### 9.5 L5b: the default-off code's wall cost against m8 (settler ruling C755 item 2; INTERPRETATIONS-r4 reading 21)

L5b is an added informational leg, not a leg of r3/r4. It has **no bar**, and no aggregate is claimed from it. Its one hard condition can
only stop the round. Every number is [offline].

- **Arms and protocol.**
  - B8 is the round's pinned m8 build (f02e11035). Its lane binary re-hashed to the BINARIES pin (6c4163c4..) before each slice, and its
    source tree is clean at f02e11035. No new arm was built. RD8 is 5466e5367 with the option off (lane baebd1f3..).
  - The cells are the 28 L5 NLP-46 cells: `gate-r3/L5/L5-cells.txt`, sha256 f0e1beef.. (pointer in `gate-r3/L5b/CELLS.txt`).
  - Each arm was one slice, run as `~/.local/bin/box-lane --exclusive -- setsid -w bash runner-r3/l5b_r3.sh <arm>`, with nothing nested
    inside the hold. The harness legs ran in the exclusive tier, one solve at a time, `run.mode: serial`, MKL_NUM_THREADS=1.
  - Slice 1, B8: waited for the box from 17:59:36 EST, acquired 18:55:22, done 19:17:12. Slice 2, RD8: acquired 19:23:50, done 19:45:37.
    Both slices were well inside the 90 min bound.
  - Evidence is in `gate-r3/L5b/`: `DRIVE.txt`, `drive.log`, slice logs and rc files, `preflight-pre.txt` and `preflight-post.txt`
    (R-SELF ok both times), `report.txt`, `report-rerun.txt`, `flags.txt`, and byte-identical copies of `store-l5b/` and
    `store-l5b-rerun/`. Every file is listed in `SHA256SUMS`, checked with `sha256sum -c`.
- **Slice rc 1 (expected).** Both full slices returned rc 1. That code comes from `postcheck_r3.py`, which `l5b_r3.sh` returns when "some
  rows are error". Both arms had 28 rows, 6 of them `error`. The `l5_r3.sh` slices of L5 took the same exit path, with the same 6 error
  rows per arm. The runner header, committed before any row, documents rc 1 this way, and the driver treats rc 0 or 1 as a completed slice.
  - The decoded rows show the same 10 non-optimal cells on both arms with equal statuses: 6 `error` (ACOPR118, STEENBRC and STEENBRG
    sqp-qn stalled; STEENBRB sqp-qn, YORKNET default and YORKNET sqp-qn numerical_error) and 4 `dnf_budget` (ACOPR57, NET3, STEENBRD and
    STEENBRE sqp-qn, max_iter).
  - On all 28 cells, B8 and RD8 both equal L5's RD8 rows on status, outcome, iterations, factorizations, eval_f and objective.
  - No `solver_exceptions.csv` and no superseded row exist in either store. The reader's R-ERR (void rows, exceptions, 100% error) passed.
    These rows are solver results, not harness errors.
- **Hard condition: held.** `qpcs_l5b_report.py` (blob 0d473880) returned rc 0 with **`IDENTITY NLP-46 B8 vs RD8: cells=28
  byte-identical=28 gate-only=0 differences=0`**. Every compared column was byte-identical: statuses, every results column except wall_s
  and the R-MODE-checked label and digest, and every non-witness counters column. The near-ulp gate was never needed. Every `witness.*` on
  RD8 is 0. The re-run store gives the same: cells=2, byte-identical=2, differences=0, rc 0.
- **Flag rule and re-runs.** Two cells fell outside [0.95, 1.05], both **below** 0.95, meaning B8 was slower:
  - ACOPP57 default: 0.7137 (B8 0.1076 s, RD8 0.0768 s).
  - SMBANK default: 0.8968 (B8 0.1113 s, RD8 0.0998 s).

  Each was re-run once, alone, on both arms. Slice 3 (B8) and slice 4 (RD8) each took their own exclusive hold at 19:45:43 and 19:45:50.
  The logs show `run_serial` solving both cells (ACOPP57 optimal in 5 iterations, SMBANK optimal in 29) into a fresh store with new
  `generated.utc`, so these were real solves. Each slice lasted about 7 s, mostly process start-up around two solves of about 0.1 s each.
  Re-run ratios: **ACOPP57 default 1.0013** (B8 0.0765 s, RD8 0.0766 s) and **SMBANK default 0.9941** (B8 0.0999 s, RD8 0.0993 s). Both
  are inside the window. The first-run outliers were B8 samples about 30% and 10% above their re-run values on 0.1 s solves.
  **No cell reproduced a ratio > 1.05, so no cell is listed for the settler.**
- **Range.** Over all 28 first-run cells the ratio ran from 0.7137 to 1.0030. Without the two flagged cells it ran from 0.9898 (ACOPP57
  sqp-qn) to 1.0030 (STEENBRB default).

**L5b table** (`report.txt` / `report-rerun.txt` rows; serial, exclusive, MKL_NUM_THREADS=1; one solve per arm per cell, plus one re-run of
the flagged cells; wall_s in seconds; informational only, no bar):

| cell (NLP-46, hven-sqp) | B8 wall_s | RD8 wall_s | ratio RD8/B8 | re-run |
|---|---|---|---|---|
| ACOPP118 default | 42.4552 | 42.2248 | 0.9946 |  |
| ACOPP118 sqp-qn | 6.05764 | 6.00306 | 0.9910 |  |
| ACOPP57 default | 0.107634 | 0.0768162 | 0.7137 (flagged) | re-run: B8 0.0764975, RD8 0.0765975, ratio 1.0013 |
| ACOPP57 sqp-qn | 0.155266 | 0.153681 | 0.9898 |  |
| ACOPR118 default | 49.3914 | 49.2635 | 0.9974 |  |
| ACOPR118 sqp-qn | 178.656 | 178.211 | 0.9975 |  |
| ACOPR57 default | 2.0037 | 1.99774 | 0.9970 |  |
| ACOPR57 sqp-qn | 9.72655 | 9.66794 | 0.9940 |  |
| BRITGAS default | 180.054 | 179.986 | 0.9996 |  |
| DALLASM sqp-qn | 8.92384 | 8.87843 | 0.9949 |  |
| NET3 default | 78.346 | 78.3661 | 1.0003 |  |
| NET3 sqp-qn | 77.6069 | 77.7932 | 1.0024 |  |
| SAWPATH sqp-qn | 165.897 | 165.262 | 0.9962 |  |
| SMBANK default | 0.111331 | 0.0998396 | 0.8968 (flagged) | re-run: B8 0.0998992, RD8 0.0993094, ratio 0.9941 |
| SMBANK sqp-qn | 4.08029 | 4.09224 | 1.0029 |  |
| STEENBRB default | 25.0733 | 25.1482 | 1.0030 |  |
| STEENBRB sqp-qn | 19.1742 | 19.145 | 0.9985 |  |
| STEENBRC default | 43.2206 | 43.2909 | 1.0016 |  |
| STEENBRC sqp-qn | 48.1581 | 48.147 | 0.9998 |  |
| STEENBRD default | 26.837 | 26.857 | 1.0007 |  |
| STEENBRD sqp-qn | 30.8029 | 30.8057 | 1.0001 |  |
| STEENBRE default | 31.9052 | 31.8741 | 0.9990 |  |
| STEENBRE sqp-qn | 44.0418 | 43.959 | 0.9981 |  |
| STEENBRG default | 39.5796 | 39.5797 | 1.0000 |  |
| STEENBRG sqp-qn | 44.0183 | 43.9437 | 0.9983 |  |
| YORKNET default | 38.9344 | 38.9559 | 1.0006 |  |
| YORKNET sqp-qn | 112.832 | 112.678 | 0.9986 |  |
| ZAMB2-8 default | 0.263122 | 0.262727 | 0.9985 |  |

**What this shows.** On these 28 cells, in single serial samples, the default-off landing (RD8) ran within a few percent of m8 (B8):
26 cells between 0.9898 and 1.0030 at first reading, and the 2 out-of-window cells back inside the window on re-run. In the same
processes the two binaries produced byte-identical statuses, counters and residuals. **What it does not show.**
- It gives no measured per-solve cost and no error bar: one sample per arm per cell gives no noise estimate, so no ratio is called a cost or
  a gain, and no aggregate is formed.
- It says nothing about cells outside these 28. They were chosen by option-on witness activity, not by how often the default-off fold
  runs.
- It covers no SENS-Q wall, no other hardware, and no thread count other than 1.
- The exclusive hold keeps other `box-lane` work off the box. It cannot exclude processes started outside `box-lane`, and none was
  checked for.

### 9.6 Reading 19 demonstration (settler ruling C755 item 6; no solver rows)

Reading 19 appended 24 alias-derived entries to the R-MODE digest table `runner-r3/OPTIONS-DIGESTS.txt` (commit 63b840325) after
L1's first row. Section 4.3 and section 5 item 2 asked whether that was a reading. The ruling asked for two demonstrations. Both use
`legs-r3/reading19_check.py` (blob fa15ace7), committed with its outputs under `gate-r3/R19/` (`SHA256SUMS`).

- **(a) The 24 entries are derived mechanically, with no choice** (`gate-r3/R19/derive.txt`, rc 0). The script reads only the frozen
  inputs: the table as frozen at 423274bc0 (56 entries, read with `git show`), the declared alias `set_pin_alias` = {"h1-bootstrap":
  "hs-27"} in the harness's `tu/tu2_spec.json`, and the alias line `out["h1-bootstrap"] = out["hs-27 v2"]` in `tu/i19_run.py` (harness
  903675bc4, the round's pin, clean tree). The alias target's set_version is fixed twice over: `i19_run.py` names `hs-27 v2`, and that is
  the only `hs-27` set_version in the frozen table. The frozen table holds no `h1-bootstrap` entry. So the rule is "every frozen entry
  under `hs-27 v2` gives one entry (arm, label, `h1-bootstrap`, the same digest)", and it leaves nothing to choose. It yields 24 entries.
  The 24 derived entries are **equal** to the 24 lines that 63b840325 added (none only derived, none only added, no line removed). The
  HEAD table is **equal** to the frozen table plus the derived set (80 = 56 + 24).
- **(b) Re-reading every R-MODE row under the extended table reproduces the recorded verdicts exactly.**
  - *Independent re-read* (`gate-r3/R19/rmode.txt`, rc 0). All 3040 corpora `results.csv` rows of the L1/L2/L3 store (4 arms x 760) were
    read. Under the extended table: 0 rows lack an entry and 0 digests disagree. Under the frozen table, exactly 24 rows lack an entry:
    the HS071 `h1-bootstrap` rows, 6 per arm. The 12 of those on B8 and X8 equal, line for line, the 12 R-MODE refusals recorded in
    `gate-r3/L1/corpora-run1.txt` (REPRODUCED). The recorded L1 relaunch, L2 and L3 outputs carry 0 R-MODE lines, and the extended table
    predicts 0 for each (REPRODUCED).
  - *Instrument re-read* (`gate-r3/R19/reread.txt`). The round's own readers were re-run at their INSTRUMENTS blobs on the unchanged
    store: `qpcs_compare_r3.py` for L1 (X8 vs B8) and L2 (RD8 vs B8), and `qpcs_l3_reader.py` for L3 (B8, RD8ON). Each returned rc 0, and
    its output equals the recorded `gate-r3/L1|L2|L3/corpora.txt` byte for byte except the STAMP line (0 diff lines). Run with the frozen
    table (a `--runner-dir` copy whose `OPTIONS-DIGESTS.txt` is the 423274bc0 version), the L1 reader returned rc 2, and its output equals
    the recorded `corpora-run1.txt` except the STAMP line.
- **What this shows.** The extension adds exactly the entries the declared alias implies. Every row is still bound to exactly one
  expected digest. Applied to the rows already produced, the extension changes no verdict except the refusal it was made to resolve.
  **No difference was found in (a) or (b).**
- **What it does not show.** It does not settle whether, under r3-3's non-waiver, writing an R-MODE input after a leg's first row is a
  reading or needs a successor. That classification stays the settler's (section 5 item 2). This section supplies the facts for it.

### 9.7 INSTRUMENTS working copies (settler ruling C755 item 5)

`legs-r3/INSTRUMENTS.code.txt` and `legs-r3/INSTRUMENTS.corpus.txt` were the two stage-2 working copies that were merged into
`legs-r3/INSTRUMENTS.txt`. Neither is read by any tool: `preflight_leg.sh` and the readers' R-SELF read `INSTRUMENTS.txt` only. Neither is
current. `INSTRUMENTS.code.txt`'s eight lines still equal their `INSTRUMENTS.txt` lines (checked line by line), but it lacks every line
added after the merge. None of `INSTRUMENTS.corpus.txt`'s 24 lines appears in `INSTRUMENTS.txt`: its r3core.py and preflight_leg.sh blobs
and its stage-2 commit predate the merged lines. Both files are therefore marked **SUPERSEDED** by `INSTRUMENTS.txt` in a header line.
Their existing lines are unchanged and kept as history. The `INSTRUMENTS.txt` header now says it is the only authority (a comment line;
`read_instruments` skips comments). After the edit, `preflight_leg.sh` returns rc 0 on L0, L1, L2, L2W, L3, L4, L5, L6 and L7. The same
file gained the leg `L5b` lines (section 9.5).

### 9.8 Provenance (this addendum)

clang version 22.1.8 (Fedora 22.1.8-4.fc44); python 3.13.12; git 2.56.1. Host `fedora`, AMD Ryzen 7 5800X3D (8 physical cores),
Linux 7.2.12-200.fc44.x86_64. L5 2026-12-03T20:21:55Z to 21:29:07Z (report). Arms as in section 6 (RD8/RD8ON 5466e5367, harness
903675bc4). qpcs-m8 a2892ab7d when the report ran. L5b 2026-12-03T23:55:22Z (slice 1 acquired) to 2026-12-04T00:45:51Z (re-run report), qpcs-m8 2eaccd015 at launch;
B8 f02e11035, RD8 5466e5367; the reading 19 demonstration at qpcs-m8 2eaccd015.

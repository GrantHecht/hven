# DECLARATION-QPD: the measured round for the degeneracy-robust QP walk (primary R1a-d) with amendments A0-A2 and the zero-motion cap correction

> **Status: DRAFT (2026-11-30). Not frozen. No arm is pinned, and no row governed by this file exists.** Freezing is a
> settler act: one commit sets this status line, and the one in `PREFREEZE-GATES-r4.md`, to FROZEN (stage 1, D-3).
> Nothing in it may change after an arm row is read. A correction is a successor `DECLARATION-QPD-r2.md`, committed
> before any row it governs.
>
> **Supersedes** the uncommitted draft `qpd-impl-ver/.scratch/declaration/DECLARATION-QPD.md` (sha256 823638bf93e43276…,
> never frozen, never governed a row). Carried from it: arms, corpora, ship rule and endpoint, with the settler rulings
> C620 (R-1..E-3), C622, C632, C637, C638, C642, C643, C651-C653, C674-C677 and C687 applied. Where this file and the old
> draft differ, this file governs.
>
> **Premise tags (on every premise, D-5):**
> - **[prod]**: a property of the production code or build at the QPD head or at QB, established by code reading or by
>   the build flags.
> - **[off]**: measured offline (spike, generator, scratch instrumentation, development rows). Informational; never a bar.
> - **[derived]**: inferred from code reading, and confirmed or refuted at the first build or by the stage-2 health
>   cells.
> - **[process]**: true because a runner or an agent did it. Attested by committed logs, not by a reader.
>
> **Every number in this file is [off] unless it is tagged otherwise.**

## D-1 What is measured

| item | content | where (qpd-amend-m8, on m8 f02e11035) | class |
|---|---|---|---|
| R1a-R1d | v3.1 primary: R1d repair key; R1b drop band; R1a two-pass ratio band, closing flag, lifetime budget kBandBudget = 2(n + mi); R1c exchange band. Option-gated, every default `false` | `QpOptions::degeneracy_{repair_key, drop_band, ratio_band, exchange_band}` (qp_types.h:183-205) | components (D-9) |
| QPD-P | perturbation | `degeneracy_perturbation` (qp_types.h:215) | NOT MEASURED this round (settler ruling, 2026-11-30): a dormant default-off option inside the shipped commit; its evidence is its existing fixtures and mutants; a candidate for a later dedicated round |
| A0 | the refine site's dead `&& !seen.band.active` becomes `assert(!seen.band.active)` | walk_engine.cpp, the stagnation refine site | declared neutral edit. Behaviour-identical, object NOT identical (C642) |
| A1 | closing floor: a re-pick is closing iff ρ > φ + E (rows: E_j = γ_{nnz+2}(X_j + αP_j)(1 + γ_{2nnz+10}) + 2(1+α)(2nnz + 4‖a_j‖₁ + 3)·DBL_MIN; bounds: γ₂(\|bound\| + slack)(1 + γ₈) + 4(4+α)·DBL_MIN); R1c unchanged | degeneracy_band.h helpers, band_repick, PassOverScan | acts only with R1a or R1c on |
| A2 | option (a): R's `pt_clear` restored on moving flagged steps; the exchange lock reads `moves` | walk_engine.cpp | acts only with R1a on |
| **N4** | **the zero-motion cap `pt_events > 2(n + mi)` becomes `pt_events > 2(n + mi + Q)`, where Q = the dead-end rank repair's re-releases at the point (`WalkSeen::pt_repair_rereleases`, reset by pt_clear)** | walk_engine.cpp, THE ZERO-MOTION CAP (c2850b6d5 before the rebase) | **DECLARED PRODUCTION CHANGE, mover class (C653(2))**: acts on every solve with `independent_working_set` on (default `true`, qp_types.h:167 [prod]), whatever the QPD options |
| fold | the 14 QPD counters nested as `SqpCounters::qpd`, summed over every QP solve (primary, retry, SOC, elastic rungs, restoration) | solver_counters.h `HVEN_QPD_COUNTERS_FIELDS` | declared field-count break (C620 A-2, C632) |
| seam | `QpZeroMotionCapSeam` (HVEN_TESTING only). **A rider is in flight (C688)**: the seam becomes a header macro (`HVEN_QPD_ZERO_MOTION_CAP_SIZE`), with production byte-identity re-proven | walk_engine.cpp / header | test-only |

**Verification state [prod] at c1f8522f3 (C687). Evidence only for that commit; NOT for the arms.**
- F1 Debug: qp 516/516, seam 343 + 6 skipped, full ctest 4330/0.
- F3 Release: qp 516/516, seam 349/349, full ctest 4330/0.
- F2: 61/61 mutants KILLED, each by a named killer.
- Seam: libhven.a byte-identical in Release and Debug; no seam symbol.
- Lean: green, 0 sorry, axioms propext / Classical.choice / Quot.sound.

**All of it is re-derived at the pinned head, by leg L-BUILD.**

## D-2 Arms, pins, harness, stores

### D-2.1 The base QB, and how its pin is fixed

**QB := origin/m8 at the arm-pin event.** f02e11035 (QPC-C1 + the polish fix) is expected. It must equal the merge-base of
the pinned QPD head with origin/m8 [process; checked by `build_arm.sh`, I-1].
- **If origin/m8 has moved past f02e11035 before the pin event:** QPD rebases onto the new head first. It re-runs F1, F2,
  F3, the seam identity and the Lean build there. It re-checks every [prod] premise of D-5 that cites a walk_engine line.
  QB is then that head. A premise that no longer holds is a STOP and needs a successor.
- **QB's SHA goes into `BINARIES.txt` before any row.** From the first row of any leg on, QB is fixed. A later m8 move
  never moves QB. Landing over such a move is the post-decision LAND check (D-9.3), not a re-measurement.
- **QB's rows are run fresh, for every leg.** No census, QPC or earlier QPD row is reused. Reasons:
  - (i) QB differs from the census pin 99712ec32 by QPC-C1 and the polish fix.
  - (ii) The polish fix's reach was measured on TRAIN-238 member 0 only (0 stale-face entries, C660) [off]. Its reach on
    CAP-238-*, NLP-46 and the perturbed members is unmeasured.
  - (iii) R-PROV (D-6.1) refuses rows older than the leg's stage-2 commit.

### D-2.2 The QPD arms

**They are pinned only AFTER the cap-seam rider lands** (C688). No arm SHA is named here; `BINARIES.txt` names them at the
pin event.
- The QPD head H := the qpd-amend-m8 head after the rider, rebased per D-2.1 if needed.
- Every arm is (build, member). There are no runtime levers.
- Arm builds follow ruling C620 A-1: H plus one generated commit that sets the arm's option defaults to `true`. That
  commit is made by `legs/make_arm_defaults.py` (I-1), and its diff touches `include/hven/qp/qp_types.h` defaults only.
  That diff check is LEXICAL: necessary, not sufficient. The guarantees are R-MODE (D-6.1) and N0/N1 (D-7).
- The primary's defaults commit IS the shipping commit (C620 A-1).

| arm (store name) | build | options on (`rk` = repair_key, `db` = drop_band, `rb` = ratio_band, `eb` = exchange_band, `pt` = perturbation) | role |
|---|---|---|---|
| **QB** | QB (D-2.1) | (none: no QPD code) | base. Its null-seed rows (`QB@x201..`) are the null arm QB' |
| **Q0** | H as-is (all defaults false) | none | the N4 mover class in isolation (A0 is behaviour-identical) |
| **QP** | H + defaults commit | rk, db, rb, eb | PRIMARY (C) |
| **QmA** | H + defaults commit | rk, db, eb | C − R1a |
| **QmB** | H + defaults commit | rk, rb, eb | C − R1b |
| **QmC** | H + defaults commit | rk, db, rb | C − R1c |
| **QmD** | H + defaults commit | db, rb, eb | C − R1d |

**Every reader refuses (rc 2)** the names `R`, `R'`, `H0`, `QPD`, `PRIMARY`, `OFF`, `-R1a`..`-R1d`, `QPD-P`, `QX`, `B8`,
`QPC`, `QPC-C1` and `QPC-C2`, and any name not in the table. So no row from an earlier round can be read under a QPD
name.

### D-2.3 Harness, build recipe, stores

- **Corpus harness:** hven-bench `qpc-harness-glue` at e80654847013a53f5d5676b03a495811e2cc2907 = ens 27c0268 + the inert
  `scripts/qpc_pilots.py` (QPC r2-1 proof). This is the lanes tree 4319ab1512e2de6dbc385eb964be182f0af4eb70, in a fresh
  checkout made at stage 2 and recorded in BINARIES.txt. It is used for TRAIN-238, CAP-238-1, CAP-238-01, NLP-46,
  PILOT-62 and the certificate leg.
- **pdiv-cell harness:** i19 56fa03f (`hven-bench-qpdr-i19`), as pdiv ran them, for G1-B, N-R and the endpoint.
- **Decoded instances:** copied byte for byte from `hven-bench-ens/.scratch/h3/decoded` (sha256 manifest committed as
  `cells/decoded-copy.sha256`; QPC r2-2 form).
- **Build recipe:** hven-bench `scripts/census_build.sh` (Release, no tests or bench, no LTO, sequential MKL, clang, the
  default `HVEN_FP_MODE=SAFER_FAST`), the same for every arm.
- **One BINARIES.txt `declare` line per arm**, written by `legs/build_arm.sh` (I-1) before the arm's first row:
  - arm name, hven SHA, base = QB's SHA, install prefix, lane binary path and sha256, lane source tree;
  - the `census_build.sh` blob sha, CMAKE_BUILD_TYPE, the compiler `--version` first line;
  - every `-D` cache entry `census_build.sh` passes, read back from `CMakeCache.txt`.
  - The `-D` set and the recipe blob must be identical across arms, except the install prefix.
  - Grid tag lines (`QPD grid <arm> <sha> <grid sha256>`) for SENS-Q.
- **Store root:** `<harness checkout>/.scratch/qpd-store` (fresh). The arm runner refuses (rc 2) to write into an
  existing non-empty arm directory. runcells2 runs go to `.scratch/qpd-runs/<leg>/<arm>/` with a `RUN.prov` file written
  by the wrapper `legs/runcells_qpd.sh`.

## D-3 The two-stage freeze (standing rule; neither stage can be waived)

**Stage 1: the declaration freeze.** One settler commit sets both status lines to FROZEN. It freezes:
- the arm definitions and the pin rules (D-2);
- corpora, members, seeds, counts and populations (D-4);
- every bar and condition (D-7, D-9);
- the decision rule (D-9.3);
- the STOP rules (D-12);
- the SPEC of every instrument (D-6): inputs, outputs, rc semantics, fail-closed cases;
- the rehearsal case list and the applicability matrix (D-13).

The same commit imports the qpd-branch gate files (PREFREEZE-GATES-r4, header).

**Stage 2: per leg, before its first row:**
1. Every instrument the leg names (D-7) is committed under `legs/` in this directory (the mutation runner and the seam
   tests live under `tests/` at H).
2. Its applicable rehearsal cases (D-13) run against that committed blob and all PASS. The evidence
   `legs/rehearsal/<leg>.txt` is committed, headed by the instrument path, its blob sha, the commit SHA and a provenance
   stamp.
3. `legs/INSTRUMENTS.txt` gains one line per instrument: leg, path, blob sha, evidence path, commit SHA.
4. The leg's first act is `legs/preflight_leg.sh <leg>` (I-2). rc ≠ 0 STOPS the leg, and it produces no row.

**After a leg's first row, its instruments do not change.** Every instrument checks its own blob against INSTRUMENTS.txt
on every run (R-SELF). Every store file must postdate the leg's stage-2 commit (R-PROV). An instrument changed after its
leg's first row voids the leg (STOP 14).

**No stage-2 act may amend a spec.** If an instrument cannot be built to its spec, or a spec turns out wrong, that leg
is STOPPED. The only way past is a successor declaration, frozen the same way, and every leg it touches restarts from
its first row.

## D-4 Corpora, members, seeds, populations

| set | content | members | count per arm |
|---|---|---|---|
| **E-A TRAIN/CAP** | TRAIN-238, CAP-238-1, CAP-238-01 (harness spec `tu/i19_spec.json` at the harness sha) | 0, x1..x5 (x0 kind, rel 2⁻⁴⁸, paired by seed) | 714 × 6 = 4,284 |
| **E-A NLP-46** | 23 TRAIN problems × {default, sqp-qn} = 46 cells, census tiering (10 declared solo problems `--exclusive`, the rest co-run) | 0, x1, x2 (own ensemble) | 46 × 3 = 138 |
| E-A @t | TRAIN-238 trust_region_initial ±k ulp | t1..t5 | 238 × 5 = 1,190 (REPORTED) |
| PILOT-62 | RF-1 pilot cells (C620 E-1) | 6 | 372 (V2 only) |
| **STAB-E** | `readings/stabe-cells.txt` STAB-E lines: 186 cells (181 TRAIN/CAP + 5 NLP-46 pdiv), 50 names | evaluation x101..x100+K | 186 × K |
| **complement** | the 533 COMPLEMENT lines | x101..x100+K | 533 × K |
| null | STAB-E on QB | x201..x200+K | 186 × K |
| confirmation | STAB-E + complement, only under D-9.3 rule 2 or 3 | x301..x300+K | 719 × K per arm run |
| G6 input | QB: 714 TRAIN/CAP + 5 NLP-46 pdiv cells | x101..x141 | 29,274 + 205 = 29,479 (PREFREEZE-GATES-r4) |
| pdiv-26 | `tools/tasks_pdiv26.tsv` | H0, P, X1, X2 | 104 |
| SENS-Q | the 67 `tests/qp/fixtures/e2-d4` dumps × {refactorize, border} | 1 | 134 |
| GEN | the S-1 generator, seeds 0..200,000 | 1 | 200,001 per variant (D-7 leg GEN) |

E-A per QPD arm: 4,284 + 138 = **4,422** cell-runs, plus 1,190 @t and 372 PILOT-62. The old draft's "714 × 6 + 92 × 3 = 4,560" counted 92 NLP-46 cells, which contradicts its own and QPC's 46-cell definition (23 problems × 2 options; RESULTS-QPC's NLP families of 23). This file freezes 46. The stage-2 health cells check it against the harness spec (`tu/i19_spec.json`); a different count is a STOP for a successor, never a silent fix.

- **K** comes from G6 (PREFREEZE-GATES-r4 r4-3.5), recorded in `gate-QPD/G6.md`. QB's evaluation rows are its G6 rows
  x101..x100+K (the first K of 41, design 7.1). Every other arm runs x101..x100+K.
- **Spike-touched cells, excluded from EVERY bar (C638):**
  - TRAIN-238 CRESC100 default;
  - TRAIN-238 CRESC50 sqp-qn;
  - CAP-238-01 DEMBO7 sqp-qn (caller_step_limit 0.1);
  - NLP-46 BRITGAS default;
  - NLP-46 STEENBRE default.

  These were the in-sample cells of E-3 and of the A0-A2 spike (QPD-AMEND-DESIGN 5.1). They are run, and reported on a
  `SPIKE` line in every reader's output. They are absent from every population a bar reads: S1, S2, R1, G-STAB-*, J1,
  J2 and the endpoint. A name loses only those cells.
- **Calibration names:** the 20 pdiv names. **Held-out names:** the other STAB-E names. The amendments were designed on
  calibration cells (C622). So they are judged on held-out seeds everywhere: x101+ were never read by any QPD design
  step. They are also judged on held-out names, by G-STAB-H (D-9.2).
- **HOLDOUT** is never run or read; the runner refuses it.
- **The STAB-E selection is frozen from census rows at 99712ec32** (G6.2). QB differs from that pin by QPC-C1 and the
  polish fix. The list is not re-derived. Disclosed: a cell's class at QB may differ from its census class.

## D-5 Premises

| # | premise | tag | used by | if false |
|---|---|---|---|---|
| P1 | Q0 behaves like QB except where the old cap would have fired. Reasons: A0 is behaviour-identical (proof, QPD-AMEND-DESIGN 3). A1/A2 and R1a-d act only with an option on. The fold is additive columns | [prod] code-read; [derived] confirmed by N-CAP | N-CAP, N0, rule 4 | STOP (N-CAP) |
| P2 | The new cap is ≥ the old cap on every trajectory (Q ≥ 0). So a Q0 row differs from QB only if the old cap fired in some QP solve of that cell | [prod] code-read | N-CAP attribution | STOP |
| P3 | A cell whose arm row has all 14 `qpd.*` counters 0 follows Q0's trajectory exactly (`ratio_band_ties` > 0 with zero re-picks is neutral, I-1a.1) | [prod] code-read | N0 | STOP |
| P4 | The lane at the harness sha prints the nested `qpd.*` fields through the SqpCounters X-macro with no lane change | [derived] (C620 A-2 text; never observed on this harness) | R-SCHEMA | RESOLVED by observation on the stage-2 health cells before ANY leg's stage-2 commit: the Q0 health row carries exactly the 14 `qpd.<f>` columns. If not, or unresolved: STOP before any leg (a harness change needs a successor) |
| P5 | The zero-motion cap's hits reach a row only as `harness_qpsum_zero_motion_cap_hits`, a ledger sum over the primary QpEngine only: a LOWER BOUND | [prod] (lane hven_bench_cell.cpp:1330-1396; solver_counters.h:483) | reported columns only; no bar reads it | none (that is why N-CAP attributes by the diagnostic tally, not by this column) |
| P6 | The cap exit is `status = kNumericalError` (walk_engine.cpp ~1019) | [prod] | D-9.4 prediction | prediction re-stated |
| P7 | No stored A coefficient is subnormal (A1's DAZ count, design P5) | [prod] input premise, NOT enforced | A1 soundness claim | the floor is unsound for that QP; disclosed, not a bar |
| P8 | `Aix` is fresh at every ratio test (design P1) | [prod] code-read; [off] 4,587/4,587 bit-equal | A1 | disclosed |
| P9 | Constants κ_H 3.16e-4, η 1.78e-6, δ_m 3.16e-4·otol, η_d 1.78e-6, τ_d 1e-20 stand at QB | [off] bracket readings (C620 R-2); polish fix not bracketed | every band arm | G1-B decides; STOP if any does not stand |
| P10 | The polish-fix stale-face reach on QPD paths: 22 stale entries in 1,200,006 S-1 solves (6 variants, seeds 0..200,000), every one refused at stage 1, then stage 2 ran; 0 throws, 0 Debug asserts; seed 457563 stale only with bands on, kOptimal (C687) | **[off]** scratch counter, never committed, Debug | nothing; context for D-9.6 | none |
| P11 | Seed 172210 ends kNumericalError in all six variants, on m8 and on QPD alike (C687) | **[off]** | GEN (D-9.6) | listed as observed |
| P12 | The band-off risk figures of D-9.5 were measured at the search tree a91b1f74f, which is before R4, R7 and N4 | [off] | D-9.5 | stated, not re-derived |
| P13 | The options dump of each corpus row (`options/<problem>-hven-sqp.txt`) prints the five `qp.degeneracy_*` values | [derived], unverified | R-MODE (second half) | RESOLVED by observation (D-5.1) before the leg's stage-2 commit. Branch (a) the dump carries the five values: R-MODE checks digest and values. Branch (b) it does not: R-MODE checks `options_digest` alone. Unresolved: STOP for the leg |
| P14 | The ens-lane store files carry `mkl.num_threads` / `run.corun.*` headers | [derived], unverified (QPC-S's harness has them; ens 27c0268 not checked) | D-11 | RESOLVED by observation (D-5.1). Branch (a) headers present: R-PROTO checks them (INSTRUMENT-CHECKED). Branch (b) absent: PROCESS-ATTESTED. Unresolved: STOP for the leg |
| P15 | The S-1 generator source builds against the arm builds as a test-only target with no src change | [derived] | GEN | GEN STOPPED (reported leg; no decision depends on it) |
| P16 | `make_arm_defaults.py`, the pdiv tools (`cmp.py`, `qpflip.py`, `harm.py`) and the S-1 generator (`scratch_s1.cpp`) exist only in git-ignored `.scratch/` trees. They are NOT durable | [process] | I-1, I-13, I-16 | committed verbatim at stage 2 with sha256 against the scratch copies |
| P18 | A solo re-run of a walled row (I-21) produces a row the store readers can read: same schema, pin and provenance, and identifiable as the re-run of exactly one (arm, cell, member) | [derived], unverified (the harness's own re-run mechanism was not inspected) | D-8, PREFREEZE-GATES-r4 r4-3.3 | RESOLVED by observation (D-5.1). Unresolved: STOP for every corpus leg and G6 |
| P17 | The killer-less site list of D-7 N-R is derived from the old draft's §7/§11 table, as changed by C638 (engine killers for the refused-blocker restore and budget exhaustion; terminal-refine site proven unreachable, so now A0's assert) and by A2 (the moves_lock row is N/A by construction). It was not re-audited against all 61 mutants of `qpd_mutations.py` | [derived] | REACH | the list is frozen as written; a listed site later found to have an engine killer stays listed (stricter, never looser) |

### D-5.1 Resolving the conditional premises (P4, P13, P14, P18)

Each is RESOLVED by observation on the stage-2 health cells, before the stage-2 commit of the first leg that depends on
it. The observation and the branch that applies are recorded in `legs/PREMISES-RESOLVED.txt` (premise, branch,
evidence path, health-cell names) and committed with that stage-2 commit. From then on the leg's instrument runs ONLY
that branch: the other branch's code path refuses to run (rc 2, token `PREMISE-BRANCH`). An unresolved premise at stage
2 is a STOP for the leg. The branch can change only by a successor.

| premise | observation |
|---|---|
| P4 | The Q0 health cell's `counters-hven-sqp.csv` header, read against QB's. Resolved iff the difference is exactly the 14 `qpd.<f>` names. If not: STOP before any leg |
| P13 | The options dump of one health cell per arm. Branch (a) iff every QPD arm's dump has exactly one line per `qp.degeneracy_*` field, with the arm's D-2.2 values; branch (b) iff no dump has any such line. Anything else (some arms, some fields, wrong values): unresolved, STOP |
| P14 | The headers of every health store file. Branch (a) iff every file carries `mkl.num_threads` and `run.corun.*`; branch (b) iff none does. Mixed: unresolved, STOP |
| P18 | One health cell per corpus harness (corpus lane; i19 lane) run co-run with a deliberately short wall (`budget_wall_s` 1 s on a cell known to need more), so it walls. Then `wall_rerun.sh` re-runs it alone under `box-lane --exclusive` with that same short wall, and again with the cell's normal wall. `wall_rerun.sh` writes each re-run to its own store `.scratch/qpd-store-rerun/<leg>/` plus a mapping line (arm, cell, member, co-run file, re-run file). Resolved iff I-3 reads both re-run rows with R-SCHEMA, R-PIN and R-PROV passing, maps each to exactly one co-run (arm, cell, member), classifies the short-wall re-run as a reproduced wall and the normal-wall re-run as a replacing row, and the co-run store is byte-unchanged. Otherwise: STOP |

## D-6 Instruments (spec frozen at stage 1; spec status per instrument in the table)

Spec status words:
- **SPEC** = specified here, not yet written.
- **EXISTS** = a committed blob exists and is adopted as is; its fail-closed rehearsal is still owed.
- **EXISTS-SCRATCH** = it exists only in `.scratch/`, so it must be committed verbatim, then rehearsed.

| id | path (this directory unless stated) | legs | status |
|---|---|---|---|
| I-1 | `legs/build_arm.sh`, `legs/make_arm_defaults.py` | L-BUILD | build_arm SPEC; make_arm_defaults EXISTS-SCRATCH (`qpd-impl-ver/.scratch/arms/`, sha256 bc28400b798f58bc…) |
| I-2 | `legs/preflight_leg.sh <leg>` | every leg | SPEC |
| I-3 | `legs/qpd_store_check.py` + shared core `legs/qpdcore.py` | every store leg | SPEC |
| I-4 | `legs/n_cap.py` | N-CAP | SPEC |
| I-5 | `legs/n01_qpd.py` | N0, N1 | SPEC (built on QPC `legs/n2_qpc_r3.py`, blob 59043e238b0f…) |
| I-6 | `legs/ctest_passset_qpd.py` | L-BUILD (F1, F3), N2, N3 | SPEC (QPC-S `ctest_passset.py` form) |
| I-7 | `tests/qp/qpd_mutations.py` at H + `legs/mut_verdict.py` | L-MUT | runner EXISTS (blob 33fe426130d2… at c1f8522f3, 61 mutants; re-pinned at H); verdict wrapper SPEC |
| I-8 | `legs/reach_read.py` + the reach diagnostic patch `legs/reach/qpd-reach-diag-r2.patch` | N-R | SPEC (the old diagnostic bd3603a23 is the model) |
| I-9 | hven-bench `tu/ens.py` (freeze, read), `tu/i19_run.py` at the harness sha | E-R, E-A, V2 | EXISTS (harness); never relied on for fail-closed behaviour (I-3 runs first on the same root) |
| I-10 | `legs/qpd_sigma.py` | S1 | SPEC (QPC `qpc_sigma_r4.py` form, blob 0e14c65821a6…) |
| I-11 | `legs/qpd_ens_extra.py` (subcommands `s2r1`, `qm`, `prband`) | S2, R1, QM / PR-BAND (reported) | SPEC (QPC `qpc_ens_extra.py` form, blob 94231a47ec3a…) |
| I-12 | `legs/gstab.py` | G-STAB-*, J1 | SPEC |
| I-13 | `legs/endpoint.py` + the pdiv `cmp.py`, `qpflip.py`, `harm.py` | endpoint (J2) | wrapper SPEC; pdiv tools EXISTS-SCRATCH (`pdiv/.scratch/tools/`) |
| I-14 | `legs/vqp_qpd.py` around QPC `legs/cmp_sensq.py` (blob 78ce08a6e61a…) + grid `legs/grid/qp_dump_grid.cpp` | Q (V-QP) | wrapper SPEC; comparer EXISTS; grid EXISTS (QPC), compile-fix edits allowed only as a committed patch that deletes references to fields absent at QB |
| I-15 | `legs/cert_leg.sh` (QPC r4 `gate-QPC/chain/cert_leg.sh`, blob 25d2e830b07a…) | V2 | EXISTS |
| I-16 | `legs/gen_s1.py` + `legs/gen/s1_generator.cpp` | GEN (reported) | wrapper SPEC; generator EXISTS-SCRATCH (`qpd-amend/.scratch/n/scratch_s1.cpp`) |
| I-17 | `legs/ci_check.py` | CI | SPEC (QPC-S `l7_check.py` form) |
| I-18 | `tools/power.py` (24f19fa29, blob 335aa1d63add…) + `legs/g6_run.sh` + `legs/g6_input_check.py` + `legs/stabe_r4.py` | G6 | power.py EXISTS (frozen before any row, selftest only); the other three SPEC |
| I-19 | `legs/g1b_read.py` around `tools/band.py`, `tools/calib_extra.py`, `tools/g1_control.py` (qpd 846377366) | G1-B | wrapper SPEC; tools EXISTS |
| I-20 | `legs/land_check.py` | LAND | SPEC |
| I-21 | `legs/wall_rerun.sh` | every corpus leg | SPEC |
| I-22 | `legs/decide.py` | the decision | SPEC |
| I-23 | `legs/lean_check.sh` | L-LEAN | SPEC |
| I-24 | `legs/seam_identity.sh` | L-SEAM | SPEC (the C658/C687 recipe) |
| I-25 | `legs/runcells_qpd.sh` (calls `tools/runcells2.py`, blob 64f99796bdab…) | G1-B, N-R, endpoint, G6 NLP5 | wrapper SPEC; runcells2 EXISTS |

### D-6.1 Rules every store and row reader applies (I-3 core; I-4, I-5, I-8, I-10..I-13, I-18 g6_input_check, I-19, I-20)

**rc semantics (all readers):**
- **0**: PASS.
- **1**: a bar failure or a declared DIFF (a difference, a one-arm wall, an identity or attribution failure, a void row,
  an exception cell).
- **2**: input refused (fail-closed): pin, provenance, name, root, schema, mode, count, duplicate, malformed, self-check,
  all-error store.
- **3**: non-vacuity failure (a set that must be non-empty came out empty, or a positive control read 0).

Every rc ≠ 0 is a STOP (D-12), except the one-arm-wall DIFF, which goes to D-8 first. Every refusal line starts with its
rule token.

- **R-SELF.** The reader's blob sha equals its INSTRUMENTS.txt line for the leg, else rc 2. It prints its blob sha and a
  provenance stamp (toolchain, host, UTC date, commit) first.
- **R-NAMES / R-ROOT.** Arm names as in D-2.2. Each file's real path lies under the given root, else rc 2.
- **R-PIN.** Per store file: `hven.pin.sha` = the arm's BINARIES SHA, and the lane binary sha256 = the arm's. Per
  runcells2 run: `RUN.prov` names the arm's SHA and lane binary sha256, and each `.row`'s `hven_pin_sha` = the arm's SHA.
  BINARIES line: present; CMAKE_BUILD_TYPE `Release`; compiler line as recorded for QB; recipe blob and `-D` set equal to
  QB's except the prefix; base = QB's SHA; QB's SHA an ancestor of the arm SHA. Any miss: rc 2. **A stale pin** (a row
  stamped with any SHA other than the arm's declared one, e.g. a pre-rider QPD head) is rc 2.
- **R-PROV.** Every store file and `RUN.prov` carries non-empty compiler, host name, host cpu, UTC date and pin. The date
  is later than the leg's stage-2 commit time. The host is the reading host. Else rc 2.
- **R-SCHEMA (exact; no column intersection anywhere).** Per file kind (`results.csv`, `counters-hven-sqp.csv`, the grid
  CSV, runcells2 `.row` key set):
  - no duplicate column;
  - QB's column set equals `COLUMNS-QB-<kind>.txt` exactly;
  - every QPD arm's set equals QB's set ∪ {`qpd.<f>` for the 14 `HVEN_QPD_COUNTERS_FIELDS` names} exactly;
  - QB carries no `qpd.` column.

  A missing, extra or misnamed column is rc 2. The COLUMNS files are written at stage 2 from the health cells (D-13
  pre-flight) and committed with the instrument.
- **R-EXCLUDE (exact).** Cross-arm equality covers every column except exactly:
  - `results.csv`: `wall_s`, `options_label`, `options_digest`;
  - `counters-hven-sqp.csv`: the 14 `qpd.*` columns, when one side is QB;
  - runcells2 `.row`: `hven_pin_sha`, and the three r3 detector keys, in diagnostic-vs-non-diagnostic controls only.

  Each excluded column is checked by its own rule (R-MODE, R-PIN, N1). Counters and statuses compare exactly. Measure
  columns compare by the schema's near-ulp gate, with the CLAUDE.md §7 residual exemption.
- **R-MODE.** Each row's `options_digest` equals the arm's entry in `OPTIONS-DIGESTS.txt` (stage 2, from the health
  cells). Under P13's resolved branch (a) (D-5.1), the options dump's five `qp.degeneracy_*` values must also equal
  the arm's D-2.2 set. Else rc 2.
- **R-COUNT.** Unique cell keys per arm. The per-corpus count equals D-4's. Key sets equal across the arms compared. A
  malformed row (field count, non-integer counter, empty status) is rc 2.
- **R-ERR (C617; a harness exit 0 is never read alone).**
  - A void row (0 iterations and 0 f-evaluations) is rc 1.
  - A non-empty `solver_exceptions.csv` is rc 1.
  - An `outcome` outside {optimal, infeasible, dnf_budget, dnf_wall, error} is rc 2.
  - An `error` row with an empty or `null` status is rc 2.
  - **An arm whose rows in a corpus are 100% `error`, of any kind, with or without a solve: rc 2.**
  - runcells2: a `.row` without `CELL_END`, with `threw=1` or with status `error` is rc 1; 100% such rows is rc 2.
  - The per-arm, per-corpus error count is printed.
- **R-WALL (D-8).** Each (cell, member) is classified per comparison:
  - both sides `dnf_wall` with no counters row: **NOT-REACHED**. Listed by name. Excluded from both sides of every
    population. Never zero-filled, never counted.
  - exactly one side `dnf_wall`: **DIFF**, rc 1, unless a solo re-run record (I-21) exists for it. With one: the re-run
    row replaces the co-run row, or the wall is a reproduced **DEVIATION** (D-8).

### D-6.2 Per-instrument specs

- **I-1 build_arm.sh / make_arm_defaults.py.**
  - Inputs: arm name, H's SHA, QB's SHA.
  - Output: a defaults commit (none for QB and Q0); the install; the lane; the grid; one BINARIES line.
  - rc 0 = built. rc 1 = the defaults diff touches anything except the five default initializers in qp_types.h
    (LEXICAL screen). rc 2 = unknown arm name, QB not the merge-base of H with origin/m8, or a `-D` or recipe mismatch
    across arms.
- **I-2 preflight_leg.sh.**
  - rc 0 iff all of these hold:
    - every instrument the leg names has an INSTRUMENTS line and a matching working-tree blob, with rehearsal evidence
      that is all PASS;
    - BINARIES lines exist for the leg's arms, and each lane binary on disk hashes to its line;
    - the harness checkout is at its declared SHA;
    - decoded `libpb.so` exists for every CUTEst problem of the leg's corpora;
    - `schema/holdout_guard.py` returns rc 0 over the leg's names.
  - rc 1 otherwise. rc 2 on an unknown leg or a missing INSTRUMENTS.txt.
- **I-3 qpd_store_check.py.**
  - Inputs: store root, arms, corpora with counts.
  - Applies D-6.1. Writes `manifest-<leg>.json` (files, sha256, classification of every (cell, member)).
  - rc as D-6.1. Every reader of the leg re-runs it in-process (qpdcore). It also runs standalone before I-9 and
    before power.py.
- **I-4 n_cap.py (N-CAP).**
  - Inputs: Q0 and QB member-0 stores (four corpora); the Q0 reach-diagnostic rows (I-8 patch, env on).
  - Bars:
    - (a) every (cell) whose Q0 and QB rows differ (outside R-EXCLUDE) carries `old_cap_would_fire` > 0 in its Q0-diag
      row: CAP-MOVER, listed with its counters;
    - (b) every cell with tally 0 is identical;
    - (c) Q0 carries all 14 `qpd.*` = 0 on every row;
    - (d) non-vacuity: compared cells per corpus > 0.
  - rc 1 on (a)-(c), rc 3 on (d). The mover set may be empty: a zero mover count is a result, not a vacuity failure.
  - The diagnostic tally's own positive control is I-8's.
- **I-5 n01_qpd.py (N0, N1).**
  - Inputs: each band arm and Q0, member 0, four corpora.
  - N0: every cell whose arm row has all 14 `qpd.*` = 0 is identical to Q0 (outside R-EXCLUDE), else rc 1 `N0-DIFF`.
    Comparison is against Q0, not QB, so the cap mover class never enters N0.
  - N1: every cell that differs from Q0 has a non-zero counter of a component the arm enables, else rc 1 `ATTRIB`; and
    no counter of a component the arm disables is non-zero anywhere, else rc 1 `ATTRIB`. Component → counters: R1d
    `repair_order_snaps`; R1b `drop_band_repicks`; R1a `ratio_band_*`, `band_*`; R1c `exchange_*`; QPD-P `perturb_*`.
  - Non-vacuity: per corpus, zero-counter compared cells > 0 and, for an arm with an option on, cells with a non-zero
    enabled counter > 0. Else rc 3.
- **I-6 ctest_passset_qpd.py.**
  - Inputs: `ctest --output-junit` XML files and an embedded required-name list (the N2 property tests:
    `RatioBand.UnchangedPickIdentical`, `ExchangeBand.NondegenerateNeutral`, `RepairOrder.NoNoiseIsNeutral`,
    `DropBand.EqualNormsAreNeutral`, `QpdWalkSeam.FlagOffWhenOptionOff`, plus every `ClosingFloor.*`,
    `QpdWalkSeam.ZeroMotionCap*`, `QpdWalkSeam.R1RepairLoopCharacterization`,
    `QpdWalkSeam.KnownGapFreeBoundRepick77529`, `QpPolishFace.*` name present at H, fixed at stage 2 by expansion
    against H's XML and then embedded).
  - rc 0 iff FAILED is empty, every required name passed, and no required name was skipped. rc 1 otherwise. rc 2 on a
    missing or unparseable XML, a duplicate name, or an unknown status.
- **I-7 mut_verdict.py.**
  - Reads `qpd_mutations.py`'s output.
  - rc 0 iff the baseline is clean, every mutant is KILLED by one of its named killers, and the restored tree is clean.
    rc 1 on a survivor. rc 2 on a BASELINE ABORT, an INVALID anchor (zero matches), or a mutant count other than the
    file's.
  - The A0 re-add is listed as an equivalent mutant (unkillable by construction), never a survivor.
- **I-8 reach_read.py + diagnostic.**
  - The diagnostic patch (local commit, never pushed) is H + env-gated, observation-only relaxed-atomic tallies:
    - the old draft's per-site tallies (§11 sites), re-pointed after A0/A2;
    - process-wide sums of the 14 counters over every QpEngine solve;
    - the new `old_cap_would_fire` tally (`pt_events > 2(n+mi)` at a point where the derived cap did not fire).
  - Reproduction control: diag rows with env on equal the same arm's non-diagnostic member-0 rows, exactly (outside
    `hven_pin_sha`). Else rc 2 VOID.
  - Positive control: `qpd_exhaustion_scenario` seed 4718 (the old cap fired, the derived one does not) yields
    `old_cap_would_fire` > 0, else rc 3.
  - Output: per frozen site (D-7 N-R), REACHED (tally > 0, cells listed) or UNTESTED. rc 0 iff every killer-less site
    is REACHED; rc 1 if any is UNTESTED.
- **I-9 ens.py / i19_run.py.** Used as the harness provides them, after I-3 passes on the same root. Relied on for:
  freeze classes, per-seed currencies, the certificate leg's V2 field, and the A/A reference of I-10/I-11. Its own
  zero-fill of absent records (the QPC audit, C665 F2) is NOT relied on: no bar reads an ens.py population directly.
- **I-10 qpd_sigma.py (S1).**
  - S1 per family, on both readings (strict-optimal; optimal+acceptable), computed with ens.py's own functions
    (imported), with:
    - NOT-REACHED (cell, member) pairs excluded from both sides;
    - reproduced one-arm walls counted as not-solved for the walling arm (D-8);
    - spike cells excluded.
  - Robust losses: none allowed, on both readings.
  - A/A: with every exclusion off, it reproduces ens.py read's strict per-family sums and `robust_losses` exactly, else
    rc 2.
  - rc 0 computed (verdicts in JSON); rc 2 / 3 per D-6.1.
- **I-11 qpd_ens_extra.py.**
  - `s2r1`: S2 and R1 with ens.py's functions, same-solution condition, spike exclusion, NOT-REACHED excluded. A/A
    against ens.py read JSON with the exclusions off.
  - `qm`: QM and refine-step deltas, reported.
  - `prband`: the PR-BAND corpus readout (D-9.5), reported.
  - Non-vacuity: an empty S2 pool in a corpus is rc 3.
- **I-12 gstab.py.**
  - Inputs: the STAB-E, complement, null and E-A rows of the arms named.
  - Statistic, frozen from G6.3:
    - class O (`optimal`), A (`acceptable`), F (else; a reproduced wall is F, a NOT-REACHED member is excluded from both
      arms);
    - D_c = the fraction of member pairs whose classes differ, over the reached evaluation members (member 0 excluded);
    - D_n = the mean of D_c over a problem name's cells in the set;
    - d_n = D_n(QB) − D_n(A).
  - Tests: exact one-sided signed-rank, by DP over doubled midranks, zeros dropped (G6.4), using power.py's routine
    (imported from its pinned blob).
  - Output JSON per arm: G-STAB-I p, G-STAB-H p and median, G-STAB-C p and net sum, G-STAB-1 per corpus, J1 per
    component, NULL p.
  - rc 1 `NULL-REJECTS` if QB vs QB' rejects at 0.05 (VOID). rc 3 if the STAB-E or held-out name set is empty after
    exclusions. Else D-6.1.
- **I-13 endpoint.py.**
  - The 26 pdiv cells × {H0, P, X1, X2} for QB, QP, QmA..QmD, each built with the six pdiv diagnostic commits.
  - Reproduction control: diag non-diagnostic fields equal the arm's own non-diagnostic i19 rows (r3 exclusion), else
    rc 2 VOID.
  - Self-reproduction (C620 D-3): each endpoint run is done twice, and both runs must be identical in every endpoint
    count, else rc 2 VOID.
  - Output: per component, the count of pairs whose first walk split is in its class (R1a: ratio-test tie; R1c:
    exchange tie; R1d: repair-order noise; R1b: drop-rule split), under C and under C − X, over the 21 non-spike cells.
    Also the survival curve, the no-split fraction and the first-row-difference fraction, reported.
- **I-14 vqp_qpd.py.** Checks each grid CSV's `.prov` (pin, grid sha256, compiler, host, date, MKL threads) and its 134
  unique (file, algebra) rows, then calls `cmp_sensq.py vqp` and `honest`. rc 1 on any false QP certificate under a
  QPD arm. Under QB a false certificate is reported, rc 0. rc 2 per D-6.1.
- **I-15 cert_leg.sh.** QPC r4 terms: one box-lane acquisition per arm leg, PATH shim, any timeout, crash or missing
  point is `CERT-NOT-READ` (rc 1, a STOP), never a false certificate. V2 is read from I-9's JSON.
- **I-16 gen_s1.py (GEN, reported).**
  - Builds the committed generator against QB and H, test-only target, no src change.
  - Runs seeds 0..200,000 × variants {QB defaults, Q0, QP options} × {schur, refactorize}: 1,200,006 solves.
  - Prints per variant: kOptimal, kNumericalError, kIterationLimit (minor cap) and zero-motion cap counts, read
    in-process from QpCounters (whole solve, not a ledger). Also the gross flows QB→Q0 and Q0→QP per algebra, and
    the PRE-EXISTING line (D-9.6).
  - rc 1 on any thrown exception. rc 2 on a generator blob mismatch, a short seed count or an R-PROV miss.
- **I-17 ci_check.py.** rc 0 iff the run's headSha equals the PR head, and each of linux-clang-release,
  macos-clang-release, linux-clang-coverage and windows-clang-release appears once with `success`, and no other job
  failed. rc 1 on a missing, duplicate or non-success declared job, or another failed job. rc 2 on a SHA mismatch or
  unparseable input.
- **I-18 G6.** As PREFREEZE-GATES-r4 r4-3.
- **I-19 g1b_read.py.** As PREFREEZE-GATES-r4 r4-2. rc 1 if a constant does not stand. rc 2 if a control is VOID.
- **I-20 land_check.py (LAND).** The landing head's member-0 rows on the four corpora equal the shipping arm's member-0
  rows exactly (outside `hven_pin_sha`, `options_digest`, `options_label`, `wall_s`), else rc 1. rc 2 per D-6.1.
- **I-21 wall_rerun.sh.**
  - Re-runs each DIFF (arm, cell, member) alone under `box-lane --exclusive` with the leg's own wall, and records the
    run, the hold lines and the row, in the re-run store and mapping file of D-5.1 (P18). The co-run store is never
    edited; I-3 applies the replacement through the mapping.
  - rc 2 if the box-lane log shows no exclusive hold, or if the leg's DIFF count exceeds its budget (D-8).
- **I-22 decide.py.** Reads the verdict JSONs of I-4..I-8, I-10..I-14, I-15/I-9 V2, I-18, I-19 and the LAND result.
  Applies D-9.3 verbatim. Prints exactly one outcome token: `SHIP-QP`, `SHIP-QmA`..`SHIP-QmD`, `CONFIRM <arm>`,
  `RUN COMP <arm>` (a rule needs a candidate's complement rows that are not yet produced; the leg runs and decide.py
  is re-run), `SHIP-CAP`, `NOTHING`, `SETTLER <reason>` or `STOP <reason>`.
  - rc 0 = an outcome.
  - rc 2 = a missing verdict JSON, a JSON whose producer blob is not in INSTRUMENTS.txt, or a JSON for a different arm
    pin.
- **I-23 lean_check.sh.** At H: `lake build` rc 0. No `sorry` token in `proofs/lean/QpdProofs/*.lean`. `lake env lean
  Axioms.lean` output equals the committed `axioms.txt`: 15 theorems, each `[propext, Classical.choice, Quot.sound]`.
  rc 1 otherwise. rc 2 on a missing toolchain.
- **I-24 seam_identity.sh.** Production libhven.a and walk_engine.o at H against H with the seam's src/include delta
  reverted, built in Release and in Debug with `-ffile-prefix-map`: byte-identical, and `nm` shows no seam symbol.
  rc 1 DIFFERS. rc 2 on an unresolvable SHA.
- **I-25 runcells_qpd.sh.** Runs `runcells2.py` under box-lane with one process per pinned physical core and
  MKL_NUM_THREADS=1, and writes `RUN.prov`. rc 2 if the BINARIES line is missing.

## D-7 Legs and bars

| leg | what | bar | instrument |
|---|---|---|---|
| **L-BUILD** | arms built (D-2); F1 Debug full ctest and F3 Release full ctest at H; Release ctest at each band arm's defaults commit | builds rc 0; F1 and F3 100% with the N2/N3 names passing (N2 = the property tests; N3 = the Debug run with Eigen asserts, the A0 assert and the h_first_entry assert active). Arm-commit ctest is REPORTED: tests that pin a default may fail there; the ship commit's ctest is the CI leg's | I-1, I-6 |
| **L-MUT** | `qpd_mutations.py` at H, all mutants | every must-kill mutant killed by a named killer | I-7 |
| **L-LEAN** | proofs at H | as I-23 | I-23 |
| **L-SEAM** | the rider's production identity at H | as I-24 | I-24 |
| **G1-B** | calibration at QB (PREFREEZE-GATES-r4 r4-2) | every constant stands | I-19, I-25 |
| **G6** | QB's 41 evaluation members (r4-3) | K chosen, or EXPLORATORY | I-18, I-21 |
| **E-R** | QB E-A (members 0, x1..x5; NLP-46 0, x1, x2; @t; PILOT-62), then the baseline certificate leg, then `ens.py freeze` ×2 (TRAIN/CAP, NLP-46) | full counts; freeze files committed before any QPD-arm row; **a false certificate on any QB row is a STOP** (a baseline defect; it blocks QPD until dispositioned) | I-3, I-9, I-15, I-21 |
| **N-CAP** | Q0 vs QB, member 0, four corpora; Q0 reach diagnostic | I-4 (a)-(d) | I-4, I-8 |
| **N0 / N1** | each band arm vs Q0, member 0, four corpora | I-5 | I-5 |
| **N-R** | the reach diagnostic at QP: member 0 of the four corpora + the 26 pdiv cells | every killer-less site REACHED (S-1 ruling C620). **Frozen killer-less sites (P17):** (1) R1a ride ratio test, with the ride band_commit and the declined-ride full_step argument; (2) R1a set-aside restore carrying a re-pick note, and a closing commit after it; (3) R1a PassOverScan band and its budget guard (unit killers only); (4) R1c select_exchange band at the refused-blocker site (unit killers only). QPD-P's restore sites are not read: QPD-P is not measured this round | I-8 |
| **E-A** | each QPD arm's E-A (as E-R), then its certificate leg | inputs to D-9.2 | I-3, I-9, I-15, I-21 |
| **Q** | SENS-Q grids, QB and every QPD arm, both algebras | V-QP (D-9.2) | I-14 |
| **STAB** | STAB-E at K: QB' (null seeds), QP, QmA..QmD | inputs to G-STAB-I, G-STAB-H, J1, NULL | I-3, I-12, I-21 |
| **COMP** | complement at K: QP first; a leave-one-out arm only once D-9.3 makes it a candidate | G-STAB-C | I-3, I-12, I-21 |
| **CONF** | x301..x300+K, only under D-9.3 rule 2 or 3 | as named there | I-3, I-12, I-21 |
| **EP** | endpoint (I-13) | J2 inputs | I-13, I-25 |
| **GEN** | the S-1 generator (I-16) | REPORTED; no bar. Mechanical: 0 throws | I-16 |
| **LAND** | after an outcome `SHIP-*`: the landing head (H's arm commit, or the cap alone, on current m8) vs the shipping arm's member-0 rows | identical (I-20); else nothing ships and STOP | I-20 |
| **CI** | landing PR | I-17 | I-17 |

## D-8 dnf_wall rule and walls budget

- **A wall-capped row (`dnf_wall`) has no counters row.**
- Wall on every arm of a comparison: **NOT-REACHED**. Listed by name. Never counted. Excluded from both sides of every
  population, including S1 family sums, G-STAB D_c and the endpoint.
- **Wall on one arm only: a DIFF.** It is re-run ALONE under `~/.local/bin/box-lane --exclusive`, with the same wall
  (I-21), before it is called a deviation:
  - the re-run reaches a status: the solo row replaces the co-run row, and both are recorded;
  - the re-run walls again: a **reproduced DEVIATION**, listed by name with the other arm's outcome. It counts as
    not-solved (class F) for the walling arm in status conditions (S1, G-STAB-*). It is absent from cost and tail
    conditions (S2, R1), because it has no counters.
- **Walls budget, per leg:** at most 60 solo re-runs. More is a STOP for a settler ruling. A runner owns its budget;
  there is no unbounded cell.
- **G6:** PREFREEZE-GATES-r4 r4-3.3 (one arm; every wall re-run alone; a reproduced wall is QB's class F).

## D-9 Ship rule

### D-9.1 Currencies (QPC 5.1 form)

- **LA** = `factorizations`; **EV** = eval_f + eval_jac. These are ens.py's currencies.
- **QM** = `qp_minor_iters`. Reported.
- Refine-step work is reported.
- **Guards** (reported): majors, restoration entries, `qp_numerical_exits`, `eqp_residual_refusals`.
- Cell rule: WIN iff `10*lower <= 9*higher`; LOSS symmetrically; else TIE.
- Same-solution condition: \|f_A − f_B\| ≤ 1e-6·max(1, \|f_B\|).
- Wall-clock is never read.

### D-9.2 Conditions (each names its instrument; the reader output fields are named in the instrument's spec)

| condition | definition | instrument |
|---|---|---|
| **S1** | No robust loss (p_B ≥ 5/6 and p_A ≤ 3/6; NLP-46: 3/3 and ≤ 1/3), in any family, on either reading. Per-family sum p(A) ≥ sum p(QB) − 0.5 on both readings. Spike cells and NOT-REACHED pairs excluded; reproduced walls not-solved | I-10 |
| **S2** | On cells strict-optimal in both arms and same-solution: the pooled geomean of (A+1)/(QB+1) (one term per name), median over seeds, ≤ 1.05 on LA and on EV, for TRAIN/CAP and NLP-46 separately. No family is "−", and the pool is not "−" | I-11 `s2r1` |
| **R1** | Tail guard on cells QB solves strict-optimal in ≥ 5 of 6 members: A's median < max(QB max + 20, 3·QB max) on majors, EV, rejected_steps and reject_funnel_ceiling | I-11 `s2r1` |
| **V-QP** | Zero false QP certificates on SENS-Q under the arm (independent re-check). V-HONEST exceptions are reported | I-14 |
| **V2** | Zero false NLP certificates on every row of the arm (E-A, PILOT-62) | I-15 + I-9 |
| **G-STAB-I(a)** | One-sided exact signed-rank, A < QB in D, over STAB-E names (spike cells excluded), p ≤ a | I-12 |
| **NULL** | QB vs QB' does not reject at 0.05. Otherwise every G-STAB reading is VOID, which is a STOP | I-12 |
| **G-STAB-H** | On held-out STAB-E names: worsening (A > QB) not rejected at 0.10, AND the held-out median d_n ≥ 0 | I-12 |
| **G-STAB-C** | On complement names: worsening not rejected at 0.10, AND the net sum over all TRAIN/CAP names of [D_n(A) − D_n(QB)] ≤ 0 | I-12 |
| **G-STAB-1** | For each corpus (TRAIN-238, CAP-238-1, CAP-238-01, NLP-46) at its E-A members: worsening not rejected at 0.10 | I-12 |
| **REACH(A)** | Every frozen killer-less site of every component A enables is REACHED in N-R | I-8 |
| **J1(X)** | C vs C − X: one-sided exact signed-rank on STAB-E names, alternative D(C) > D(C − X), not rejected at 0.10 | I-12 |
| **J2(X)** | X's endpoint class count under C is strictly below its count under C − X (C620 D-3), with exact self-reproduction | I-13 |

**GATES(A, a)** := S1 ∧ S2 ∧ R1 ∧ V-QP ∧ V2 ∧ G-STAB-I(a) ∧ G-STAB-H ∧ G-STAB-C ∧ G-STAB-1 ∧ REACH(A).

**JUST(X)** := J1(X) ∧ J2(X). JUST is read in the full primary's context (C against C − X). Rule 3 uses those same
readings for the components of a leave-one-out arm. No two-out arm is built, so an interaction between two components
is not measured. Disclosed, not corrected.

C = QP. C − X = QmA, QmB, QmC or QmD for X = R1a, R1b, R1c or R1d.

### D-9.3 The decision rule (applied by `legs/decide.py`, I-22; order fixed; no arm is ranked against another)

> **Preconditions. If any fails, the outcome is STOP and nothing is decided.**
> - Every leg of D-7 that a rule below reads has completed, with its instrument at rc 0. A one-arm-wall DIFF is first
>   resolved by D-8.
> - L-BUILD, L-MUT, L-LEAN, L-SEAM, G1-B, E-R, N-CAP, N0/N1 and N-R have passed.
> - NULL holds.
> - The endpoint is not VOID.
> - No false NLP certificate on any QB row.
> - If G6 read EXPLORATORY, rules 1-3 are skipped and only rule 4 is applied.
>
> **Rule 1.** If GATES(QP, 0.05) holds and JUST(X) holds for every X ∈ {R1a, R1b, R1c, R1d}: **QP ships.**
>
> **Rule 2.** Otherwise, if JUST fails for exactly one component X:
> - if GATES(C − X, 0.0125) holds (α/k with k = 4, ruling C620 D-1): **C − X ships**;
> - if GATES(C − X, 0.05) holds but not at 0.0125: the outcome is `CONFIRM C − X`. Leg CONF runs C − X and QB on
>   x301..x300+K (STAB-E and complement). C − X ships iff G-STAB-I(0.05), G-STAB-H and G-STAB-C hold on the
>   confirmation rows. Otherwise no band arm ships.
>
> **Rule 3.** Otherwise (QP fails GATES(QP, 0.05), or JUST fails for two or more components):
> - a leave-one-out arm C − X qualifies iff JUST(Y) holds for every Y ≠ X, and GATES(C − X, 0.0125) holds, or it
>   passes at 0.05 and then passes the rule-2 confirmation;
> - exactly one qualifies: **it ships**;
> - more than one: `SETTLER interaction`. Nothing ships by this file; the reads go to the settler;
> - none: no band arm ships.
>
> **Rule 4.** Rationale: the N4 cap is a termination guard and the declared production change, correcting a defect
> that m8 carries whatever the QPD options, so it can ship on its own no-harm evidence. If no band arm ships by rules
> 1-3: **the cap ships alone** iff Q0 satisfies S1 ∧ S2 ∧ R1 ∧ V-QP ∧ V2 ∧
> G-STAB-1 against QB (N-CAP having passed as a precondition). It ships as a cap-only landing, which must pass LAND
> against Q0's member-0 rows. Otherwise **nothing ships.**
>
> **What ships.**
> - QP or C − X ships as its generated defaults commit on H. That commit carries A0, A1, A2, the N4 cap, the counter
>   fold and the dormant QPD-P option.
> - The cap alone ships as the N4 commit (and the seam macro) on m8.
> - Every `SHIP-*` outcome passes LAND and then CI before merge. A LAND or CI failure means nothing ships: STOP.
> - Test-only adjustments needed by flipped defaults are one declared test-only commit: no src/include change, checked
>   lexically (necessary, not sufficient). LAND is the real check.
> - QPD-P is not an arm. It ships only as the dormant, default-off option inside a shipped defaults commit.
>
> **What is a STOP.** Every D-12 rule. In particular: any neutrality-leg failure (N-CAP, N0, N1); NULL rejecting; an
> endpoint VOID; a G1-B constant not standing; a false NLP certificate on QB; a false QP certificate under a QPD arm;
> an instrument rc ≠ 0 other than a DIFF awaiting D-8; the walls budget exceeded; LAND or CI failing after a `SHIP-*`
> outcome.
>
> **What is not a STOP but a failure to ship.** Every D-9.2 condition. This includes the realized band-off risk
> (D-9.5) and a JUST failure.

### D-9.4 The mover class N4, pre-registered

**Mechanism [prod, code-read].**
- At a point where the dead-end rank repair re-released members (Q > 0), the old cap ended the QP with kNumericalError
  once events exceeded 2(n + mi).
- The new cap lets the walk continue to a natural exit, the new cap, or the minor cap.
- The new cap is ≥ the old cap (P2). So no solve that the old cap let through is ended earlier.

**Expected direction [off, generator, rider N4].**
- All 33 previously capped generator solves now reach the dead end after ≤ 8 repairs. They end kNumericalError with one
  dependent-blocker termination: the **same QP status class**, at a later minor iteration.
- So on corpus mover cells the prediction is:
  - QP status unchanged;
  - QM and repair work ≥ QB;
  - LA ≥ QB;
  - SQP status unchanged.
- The derived cap is reached on the generator by two QP families only (452769, 696874), through the unbudgeted
  re-check removals, which are what the cap is for.

**What is asserted.**
- N-CAP attribution: every Q0-vs-QB difference carries `old_cap_would_fire` > 0. Any unattributed difference is a STOP.
- The movers are listed by name with their counter deltas.
- A mover whose SQP status changes is listed on its own line, as a finding against the prediction.
- The movers' no-harm is judged by the same conditions as everything else: inside every band arm's GATES, and in
  Q0's rule-4 conditions.
- Nothing about the mover class is tuned after rows.

### D-9.5 The band-off risk, pre-registered (ruling C651; rider N9)

**What was measured [off; P12].** S-1 generator, seeds 0..120,000 × 4 band variants, restricted to the 7,775 solves that
made at least one free re-pick of a member released at that point. Head (band) against band-off R:

| | head (band) | band off |
|---|---|---|
| kOptimal | 5,759 | 5,888 (net about −130) |
| zero-motion caps (old cap) | 25 | 8 |

**Gross flows:**
- 564 solves go band-off kOptimal → head kNumericalError;
- 435 go head kOptimal → band-off not kOptimal (433 kNumericalError, 2 at the minor cap).

The band changes WHICH QPs fail far more than how many. The 25 vs 8 caps were at the old cap; their cause is the cap
sizing (section 2.5 of the design), now corrected (N4).

**Prediction on the corpus (stated now, not a bar).**
- Arms carrying R1a (QP, QmB, QmC, QmD) churn statuses in both directions against QmA and Q0: gross transitions larger
  than the net.
- The net QP-level direction is non-positive: summed `qp_numerical_exits` (a guard column) on arms with R1a ≥ on QmA,
  on the same cell-members.

**How the risk enters the decision (no bar is relaxed or added for it).** If realized, it shows up as one or more of:
- (i) an S1 robust loss or family deficit on an arm with R1a: that arm fails GATES;
- (ii) G-STAB-C or G-STAB-H worsening: that arm fails GATES;
- (iii) J1(R1a) or J2(R1a) failing: R1a is unjustified, so rule 1 cannot fire and QmA is judged under rule 2 or 3.

If every band arm fails, rule 4 still decides the cap.

**Readout instrument:** `qpd_ens_extra.py prband` (I-11). Output per arm pair (QP vs QmA, QP vs Q0, QmA vs Q0), on E-A
member pairs:
- the gross strict-optimal transitions, both directions, and the net;
- Σ `qp_numerical_exits`.

Any change to R1a after rows is a successor round. Seed 77529 (`KnownGapFreeBoundRepick77529`, band on kNumericalError,
band off kOptimal) is the in-repo regression fixture for this risk. It is a labelled known gap, not a bar.

### D-9.6 Seed 172210

**Decision: it appears in GEN only.** It is an S-1 generator seed, not a corpus cell, so no corpus leg can contain it. In
GEN:
- it is solved and counted like every other seed, in every variant's status tally;
- it contributes to a gross flow only if its class differs between the two variants compared;
- it is listed by name on a `PRE-EXISTING` line, with its status per variant.

It is never excluded (excluding it after observing it would be post hoc), never a STOP, and never a bar: GEN has no bar.
Its kNumericalError at m8 and at QPD (P11) is registered as an investigation item outside this round (C687).

The stale-face reach of C687 (22 stale entries, all refused, P10) is **[off]** evidence. It supports, and does not
prove, that QPD's paths do not re-enter the polish defect. The production guarantee is the polish fix's face check and
its fixtures (`QpPolishFace.*`, required by I-6).

### D-9.7 Predictions stated before rows

1. **R1b's justification is predicted to fail.**
   - Reason: no walk-level first split was attributed to the drop rule on the pdiv sample (R1a 19, R1c 2, R1d 2, R1b 0
     of 46) [off], and C620 D-2 keeps the literal rule. R1b's class is predicted empty at C and at C − R1b, so strict
     decrease (J2) is impossible.
   - So rule 1 is predicted not to fire. The expected path is rule 2 with C − R1b = QmB, at α/4 = 0.0125.
2. **QPD-P is not measured** (dropped by settler ruling; a candidate for a later dedicated round).
3. **QPC-C1 was exercised on 0 stable-solved ensemble cells** (RESULTS-QPC). QB's classes may differ from the census
   classes that selected STAB-E (D-4).

## D-10 Lean: what the proofs carry, and what this declaration may claim

Project `proofs/lean/` at H (Lean 4 v4.36.0, Mathlib fc4f59e5). 15 theorems, each depending only on propext,
Classical.choice and Quot.sound (L-LEAN re-checks this).

**FloatAccum:**
- `accum`: γ_k accumulation in any order, FMA or not.
- `floor_compose`: (A) + (B) + (D) ≤ γ_{k+2}(X + αP).

**Termination:**
- `step_decreases`, `step_wf`: the lexicographic measure (B, S, Φ, R, O, Ecap + 1 − E, N, mayRide).
- `B_monotone`.
- `billed_count`, `billed_le_budget`.
- `inv_step`, `inv_run`.
- `zero_motion_decreases`, `zero_motion_stretch`.
- `zm_P_decreases`, `restart_P_decreases`, `zero_motion_stretch_restarts`.
- `l1_premise_fails`.

**Model-to-code hypotheses and their backing**, as STATE.md and QPD-AMEND-DESIGN 2.3 list them:

| hypothesis | link | backing |
|---|---|---|
| h_billed | a closing commit, or a flagged pass after the first, spends one unit | fixtures RatioBand.EngineBudgetExhaustion, QpdWalkSeam.BudgetExhaustsOnTheLedger; mutants M1a-11, M1a-19, M1a-20 |
| h_descent (clear) | a moving pass clears the point memory (A2) | QpdWalkSeam.ClosingFlagLifetime, .NoStaleExhaustion; mutant M-A2-1 |
| **h_descent (descent)** | an unflagged moving pass strictly decreases R's potential | **UNBACKED** (R's exact-arithmetic idealization) |
| h_restart | memory-clearing passes are bounded per solve (S = 24) | code reading; only the post-probe budget has a fixture (QpEngineIndefinite.PostProbeRestartIsOneShotPerSolve) |
| h_repair_budget | a repair spends one of Rr = 8 per solve; no per-point once-only premise | QpdWalkSeam.R1RepairLoopCharacterization (snapshot characterization); mutants M-R1-1, M-R1-2 |
| h_drop_once | drop_worst and the exchange leaver never release a member twice at a point | half code reading; NoStaleExhaustion backs the exemption's per-point scope (M-A2-1); no test asserts the skip directly |
| h_other_release | the zero-multiplier probe drop and the dependency re-check removal release without reading the exemption | code reading (bounded only by the cap) |
| h_reentry_billed | a re-entry of a released member counts one point event | R1RepairLoopCharacterization |
| h_first_entry | every exit from W at a point is a release | Debug assert in QpEngine::pt_admit, exercised by the Debug suites (N3) |
| **h_one_shot** | the zero-motion no-event passes are bounded per solve (O = 8) | **UNBACKED by a QPD test** (code reading; R's own suites) |
| h_ride_refused | refused footprint rides never come two in a row | code reading |
| cap | events above the cap end the solve; any finite cap | QpdWalkSeam.ZeroMotionCapEndsTheSolve (M-N4-4), .ZeroMotionCapCountsRepairReReleases (M-N4-1, M-N4-2) |
| coverage | every non-final pass is covered by the constructors | code reading (the design's section 2.3) |
| FloatAccum standard model | every operation is (exact)(1 + δ), \|δ\| ≤ u; underflow out of scope | P4 [prod build flags]; underflow by the prose count R7 + P7 (not enforced) |
| floor ↔ code | the helpers compute E_j as stated | ClosingFloor.HelperValues, .HelperMagnitudeFactors, .TermCountIsExact and the rest; mutants M-A1-1..22 |

**Claim boundary. This declaration claims no more than the following.**
- (a) Under every hypothesis above, including the two UNBACKED ones and the code-reading ones, a walk solve under A0-A2
  ends after finitely many passes. The run-level bounds `billed_le_budget` and `zero_motion_stretch(_restarts)` hold in
  the model.
- (b) A1's floor bounds the evaluation error under the standard model and P7.
- (c) Where h_descent fails in floating point, nothing bounds the moving passes, and the minor cap (kIterationLimit at
  500) is an observed exit [off: seed 31317, four head and four band-off solves].
- **No bar of D-9 rests on Lean.** No result row is read as confirming a Lean premise. Leg L-LEAN checks only that the
  proofs build and that the axiom set is unchanged.

## D-11 Protocol (CLAUDE.md §7; C622 item 4), and how each condition is checked

| condition | status | checker or attestation |
|---|---|---|
| Counter legs (E-R, E-A, STAB, COMP, CONF, N-R, EP, G1-B, G6): one process per pinned PHYSICAL core of one 4-core box lane, SMT siblings idle, `MKL_NUM_THREADS=1 OMP_NUM_THREADS=1`; counters, statuses, objectives asserted; wall-clock informational, never quoted | MKL threads: per P14's resolved branch (D-5.1): (a) INSTRUMENT-CHECKED by R-PROTO in I-3; (b) PROCESS-ATTESTED. Pinning: PROCESS-ATTESTED | runner logs, box-lane hold lines |
| NLP-46's 10 declared solo problems, and every DIFF re-run, under `box-lane --exclusive`, sliced in 60-90 min resumable holds | PROCESS-ATTESTED; I-21 refuses a re-run with no exclusive hold in its log | I-21 |
| No wall-asserting leg exists in this round; no timing claim is made | by construction | — |
| Build recipe and flags identical across arms | INSTRUMENT-CHECKED against BINARIES (R-PIN); the record itself PROCESS-ATTESTED | I-1, I-3 |
| Fresh store; no row older than its instrument | INSTRUMENT-CHECKED | arm runner refusal; R-PROV |
| Provenance stamp (toolchain, hardware, date, commit) | INSTRUMENT-CHECKED for store files and instrument outputs; RESULTS at review | R-PROV, R-SELF |
| The co-run protocol is declared in each evidence artifact | PROCESS-ATTESTED | each leg log's header |
| Apple and Windows values are CI only; a value not observed on Mac hardware is UNOBSERVED | PROCESS-ATTESTED | CI leg |

## D-12 STOP rules (a STOP halts the round for diagnosis; nothing is patched to pass)

1. Any instrument rc ≠ 0, except a one-arm-wall DIFF awaiting D-8.
2. N-CAP: an unattributed Q0-vs-QB difference, or a non-zero `qpd.*` on Q0.
3. N0 difference, or N1 attribution failure.
4. G1-B: a constant that does not stand; R1b's share below 0.5%; a VOID control.
5. NULL rejecting (G-STAB VOID).
6. Endpoint VOID (reproduction control or self-reproduction).
7. A false NLP certificate on a QB row; a false QP certificate on SENS-Q under a QPD arm; `CERT-NOT-READ`.
8. L-BUILD, L-MUT, L-LEAN or L-SEAM failing.
9. The walls budget exceeded (D-8).
10. P4 refuted or unresolved (STOP before any leg); P13, P14 or P18 unresolved at a leg's stage 2 (STOP for that leg);
    or any other premise of D-5 whose "if false" column says STOP.
11. A leg whose instruments are not committed and rehearsed (`preflight_leg.sh` rc ≠ 0).
12. LAND or CI failing after a `SHIP-*` outcome.
13. origin/m8 moving between the pin event and the first row without D-2.1's re-pin. After the first row, an m8 move
    is not a STOP: it is handled by LAND.
14. An instrument changed after its leg's first row: the leg's rows are void.
15. A harness exit 0 read as success without R-ERR and R-COUNT.

## D-13 Rehearsal (stage 2; rows health-only and discarded)

**Pre-flight, at the start of stage 2.** Its rows are health rows, discarded, never read by a leg.
- Decoded instances present, with the manifest equal.
- Every arm built and its BINARIES line written.
- One health cell per arm and corpus.
- One SENS-Q row per arm.
- One runcells2 row per arm (i19).
- One GEN seed per variant.
- From these: `COLUMNS-QB-<kind>.txt`, `OPTIONS-DIGESTS.txt`, the runcells2 key set, and the resolution of P4, P13,
  P14 and P18 (D-5.1, `legs/PREMISES-RESOLVED.txt`). If P4 fails, that is STOP 10 before any leg.

**Durable inputs.** Every rehearsal input is committed under `legs/rehearsal/` before the leg it covers:
- synthetic stores and `.row` sets, as the files themselves, or as `legs/rehearsal/gen_synth.py` plus seed plus the
  committed health-store file it reads;
- every git-based case (lean, seam, mutation, defaults diff, land) as a `.patch` against a named base SHA (H or QB),
  applied in a throwaway worktree. The record is base SHA + patch blob → rc;
- every unresolvable-argument case as a committed argv file;
- every CI case as committed JSON.

Scratch worktrees are not inputs.

**Cases.** Expected rc and token for each applicable instrument are given in the matrix.
1. **Stale pin**: a store file or `.row` stamped with a superseded SHA (the pre-rider head c1f8522f3 under QP; 99712ec32
   under QB).
2. Lane binary sha256 different from BINARIES.
3. An old or unknown arm name (`R`, `H0`, `QPD`, `OFF`, `B8`).
4. **A missing column**:
   - (a) a counter column deleted from one arm's file;
   - (b) one `qpd.*` column deleted from a QPD-arm file;
   - (c) a `qpd.*` column present in a QB file;
   - (d) a required key deleted from a `.row`.
5. An extra unknown column or key.
6. A row whose `options_digest` is another arm's (a QP row with Q0's digest).
7. **An exit-0 store with 100% error rows of any kind**:
   - (a) every row a void error, no solve;
   - (b) every row `outcome = error` with iterations > 0;
   - (c) every `.row` without `CELL_END`, or with `threw=1`.
8. A non-empty `solver_exceptions.csv`; one `.row` with `threw=1`.
9. **A one-arm dnf_wall** (wall on one arm, reached on the other, same cell and member), with no solo record.
10. A NOT-REACHED pair planted where zero-filling would change the result. Expected: listed, excluded from both sides;
    the output equals that of the same store with the pair removed (the QPC audit lesson, C665 F2).
11. A short count; a duplicated cell key.
12. A store file or `RUN.prov` dated before the leg's stage-2 commit.
13. A store file outside the given root (symlinked in).
14. The instrument's INSTRUMENTS.txt blob sha altered (R-SELF); one instrument missing from INSTRUMENTS.txt.
15. A planted difference (a copy of a real row, one counter +1):
    - on a tally-0 cell (N-CAP);
    - on a zero-`qpd` cell (N0);
    - in a diag-vs-non-diag control (reach, endpoint, G1-B: VOID);
    - in a landing row (LAND);
    - a planted false QP certificate (V-QP).
16. Positive controls:
    - two identical copies of a real health store (comparers);
    - a Q0 copy with one mover carrying an enabled counter (N0/N1);
    - the seed-4718 tally control (reach);
    - power.py `--selftest`;
    - a clean head (mutation, lean, seam, ctest);
    - an all-success CI JSON;
    - a synthetic rule-1 verdict set (decide).
17. **Non-vacuity**:
    - zero compared cells in a corpus;
    - an options-on arm with zero mover cells;
    - an empty S2 pool;
    - an empty STAB-E or held-out name set after exclusions;
    - the reach positive control reading 0.
18. **Attribution**: a QmB row with `drop_band_repicks` = 1; a Q0 row with any `qpd.*` > 0.
19. **A/A**: exclusions off, I-10 and I-11 reproduce ens.py read's strict sums, `robust_losses`, S2 and R1 fields on a
    synthetic store with a known answer.
20. **G-STAB exactness**, on committed synthetic d-vectors:
    - n = 10, all positive: p = 2⁻¹⁰, REJECT at 0.05;
    - n = 4, all positive: p = 1/16 = 0.0625, NO-REJECT at 0.05;
    - a null pair rejecting: `NULL-REJECTS`.
21. **Spike exclusion**: the five spike cells carrying a planted robust loss, a planted d and a planted endpoint split.
    Expected: verdicts unchanged against the same input without them; the cells appear on the `SPIKE` line.
    Also `stabe-cells-r4.txt` with a sixth line removed: `stabe_r4.py` and `g6_input_check.py` give rc 2.
22. **GEN**:
    - generator blob mismatch;
    - a thrown exception in one variant;
    - a short seed range;
    - seed 172210 present: it appears on the `PRE-EXISTING` line and is counted in every tally.
23. **G6**:
    - a `dnf_wall` row with no solo record;
    - an NLP5 `.row` missing for one seed;
    - stabe-cells.txt not equal to blob ec8bc88.
24. **CI**: a declared job `failure`; a declared job missing; a declared job `cancelled`; an undeclared job `failure`; a
    headSha mismatch.
25. **Mutation**:
    - a rehearsal-only mutant whose anchor matches nothing (INVALID);
    - a rehearsal-only mutant that no named killer kills (SURVIVOR);
    - a named killer failing on the clean tree (BASELINE).
26. **ctest**: a planted FAILED; a required N2 name absent; a required name skipped; the Debug XML missing.
27. **Lean**: a patch inserting `sorry`; a patch adding an `axiom` (the axioms output differs); a type-error patch (lake
    build fails); a missing toolchain.
28. **Seam**: a patch hoisting the cap expression out of the `independent_working_set` short circuit (C654's defect
    form); an unresolvable SHA.
29. **BINARIES**:
    - the arm's line deleted;
    - CMAKE_BUILD_TYPE `Debug`;
    - base SHA not the merge-base (a stale base);
    - `make_arm_defaults.py` with an unknown arm;
    - a defaults patch also touching `walk_engine.cpp` (lexical: rc 1).
30. **decide**:
    - a verdict JSON missing;
    - a JSON whose producer blob is not in INSTRUMENTS.txt;
    - synthetic verdict sets for rule 1, rule 2 at p ∈ (0.0125, 0.05] (`CONFIRM`), rule 3 with two qualifiers
      (`SETTLER`), a rule-3 candidate without complement rows (`RUN COMP`), rule 4, NOTHING, and EXPLORATORY;
    - **R1b unjustified with everything else passing at p ≤ 0.0125 for QmB (expected `SHIP-QmB`)**.
31. **wall_rerun**: one DIFF more than the budget; a re-run whose box-lane log shows no exclusive hold.
32. **cert leg**: a forced timeout (CERT-NOT-READ); a planted NOT STATIONARY point under a QPD arm (rc 0; I-9's V2 =
    false); a missing point file (CERT-NOT-READ).

### Applicability matrix (instrument by case)

**Instruments:**
- **A** I-3; **B** I-4; **C** I-5; **D** I-10; **E** I-11; **F** I-12; **G** I-18 (g6_input_check; power.py runs only
  after G); **H** I-8; **I** I-13; **J** I-9 (ens.py/i19_run);
- **K** I-14; **L** I-16; **M** I-19; **N** I-7; **O** I-6; **P** I-23; **Q** I-24; **R** I-17; **S** I-22; **T** I-2;
- **U** I-21; **V** I-1; **W** I-20; **X** `stabe_r4.py`; **Y** I-15.

**Cell codes:**
- `rc` = the expected rc;
- `si` = n/a, the instrument reads no store or row (it is a build, test, CI or decision tool);
- `ni` = n/a, it does not read the artifact the case mutates;
- `→A` = n/a for J: J runs only after A has passed on the same root, and no bar reads J's own handling of the case
  (the declared reliance in I-9).

| case | A | B | C | D | E | F | G | H | I | J | K | L | M | N | O | P | Q | R | S | T | U | V | W | X | Y |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | 2 | ni | 2 | si | →A |
| 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | ni | ni | →A | ni | ni | ni | si | si | si | si | si | ni | 1 | ni | ni | 2 | si | ni |
| 3 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | ni | 2 | 2 | 2 | si | →A |
| 4 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni |
| 5 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni |
| 6 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | ni | ni | →A | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni |
| 7 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | →A |
| 8 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | →A | ni | 1 | 1 | si | si | si | si | si | ni | ni | ni | ni | 1 | si | ni |
| 9 | 1 | 1 | 1 | 1 | 1 | 1 | 2 | 1 | 1 | →A | ni | ni | 1 | si | si | si | si | si | ni | ni | 0 | ni | 1 | si | ni |
| 10 | 0 | 0 | 0 | 0 | 0 | 0 | ni | 0 | 0 | →A | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | 0 | si | ni |
| 11 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | 2 | ni |
| 12 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni |
| 13 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni |
| 14 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | ni | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2,1 | 2 | 2 | 2 | 2 | 2 |
| 15 | ni | 1 | 1 | ni | ni | ni | ni | 2 | 2 | ni | 1 | ni | 2 | si | si | si | si | si | ni | ni | ni | ni | 1 | si | ni |
| 16 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| 17 | ni | 3 | 3 | ni | 3 | 3 | ni | 3 | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni |
| 18 | ni | ni | 1 | ni | ni | ni | ni | ni | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni |
| 19 | ni | ni | ni | 0 | 0 | ni | ni | ni | ni | 0 | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni |
| 20 | ni | ni | ni | ni | ni | 0,0,1 | ni | ni | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni |
| 21 | ni | ni | ni | 0 | 0 | 0 | 2 | ni | 0 | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | 2 | ni |
| 22 | ni | ni | ni | ni | ni | ni | ni | ni | ni | ni | ni | 2,1,2,0 | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni |
| 23 | ni | ni | ni | ni | ni | ni | 2,2,2 | ni | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | 2 | ni |
| 24 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,1,1,1,2 | ni | si | si | si | si | si | si |
| 25 | si | si | si | si | si | si | si | si | si | si | si | si | si | 2,1,2 | si | si | si | si | ni | si | si | si | si | si | si |
| 26 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,1,1,2 | si | si | si | ni | si | si | si | si | si | si |
| 27 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,1,1,2 | si | si | ni | si | si | si | si | si | si |
| 28 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,2 | si | ni | si | si | si | si | si | si |
| 29 | 2,2,2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | 2 | 2 | 2,2,1 | 2 | si | 2 |
| 30 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 2,2,0… | si | si | si | si | si | si |
| 31 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 2,2 | si | si | si | si |
| 32 | ni | ni | ni | ni | ni | ni | ni | ni | ni | V2=false | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | 1,0,1 |

**Notes on the matrix:**
- **Case 9, G = 2** (`WALL-NORERUN`). G6 has one arm, so a wall without a solo record is refused, never a DIFF.
- **Case 9, U = 0.** wall_rerun accepts a DIFF list and runs it. Rehearsed with a box-lane shim, and its log shows the
  exclusive hold.
- **Case 10, J.** Rehearsed and its behaviour recorded (whether ens.py zero-fills). No bar reads it (I-9).
- **Case 2, T = 1**: preflight re-hashes the lane binaries on disk.
- **Case 20, F** = REJECT, NO-REJECT, NULL-REJECTS.
- **Case 30, S**: 2, 2, then rc 0 with the expected token per synthetic set.
- **Case 29**: A's three cells are the deleted line, the Debug build type and the stale base. V's three cells are the
  stale base, the unknown arm and the defaults patch touching `walk_engine.cpp` (lexical: rc 1). Every other
  applicable instrument is rehearsed on the deleted line.

**Coverage, by construction:**
- Every case row has at least one applicable cell.
- Every instrument column except J has at least one fail-closed (rc 2) cell: A-I, K, M, W by cases 1-13; L by 22;
  N by 25; O by 26; P by 27; Q by 28; R by 24; S by 30; T by 14; U by 31; V by 29; X by 21 and 23; Y by 29.
- J's fail-closed behaviour is delegated to A and T, by declaration (I-9), and is not claimed.

## D-14 Order, budget, results, disclosures

**Order.**
1. Stage-1 freeze (this file + PREFREEZE-GATES-r4, with the imports).
2. The rider lands.
3. The D-2.1 m8 check.
4. Arms built and pinned (L-BUILD builds; BINARIES).
5. Pre-flight and stage 2, per leg.
6. L-BUILD tests, L-MUT, L-LEAN, L-SEAM.
7. G1-B.
8. G6 (`gate-QPD/G6.md` committed).
9. E-R (QB).
10. E-A for Q0, then QP, QmA..QmD, each with its certificate leg.
11. N-CAP, N0/N1.
12. N-R.
13. Q.
14. STAB (QB', then the arms).
15. COMP (QP).
16. EP.
17. GEN (any time after step 4).
18. Readers.
19. `decide.py`; COMP or CONF for a candidate, if a rule calls for it.
20. LAND.
21. CI.

**Budget (informational; co-run lane-hours, central estimates from the old draft and from QPC's E-A).**

| leg | cell-runs | lane-hours |
|---|---|---|
| G6 | 29,479 | 3-12 |
| E-A, 7 arms (QB, Q0, QP, QmA..QmD) | about 6,000 each (about 42,000 in all) (4,422 + 1,190 @t + 372 PILOT) | about 15 lane-min per TRAIN/CAP member, plus the NLP-46 exclusive tier |
| STAB, 6 binaries (QB' null seeds, QP, QmA..QmD) | 1,116·K | — |
| COMP | 533·K | — |
| EP | 6 arms × 104 × 2 | — |

GEN is in-process QP solves, about 1.2M per run.

The round is several lane-days. A 2-member pilot of QB (x101, x102) calibrates this before G6 is queued. QPD is ahead of
QPC-S in the landing queue (C688). The box is shared under the two-lane protocol.

**RESULTS.** `RESULTS-QPD.md`, containing:
- the provenance;
- every verdict JSON with the INSTRUMENTS blob shas that produced it;
- the NOT-REACHED, DEVIATION, SPIKE and PRE-EXISTING lists by name;
- the N-CAP mover list (D-9.4);
- the PR-BAND readout (D-9.5);
- the G-STAB tables;
- the endpoint counts;
- the decide.py token;
- LAND and CI.

Every number is tagged [off] or [prod]. RESULTS never restates a verdict that a reader did not print.

**Disclosures.**
1. A0-A2 and N4 were designed on in-sample calibration cells: E-3 and the spike (C622, C638). Those five cells are
   excluded from every bar. The rest of the calibration names are judged with the held-out seeds, and the held-out
   names are judged by G-STAB-H.
2. The band-off risk and the N4 mover direction are pre-registered (D-9.4, D-9.5). Both rest on the S-1 generator,
   which is not a corpus.
3. Lean bounds the claims (D-10). Two hypotheses are UNBACKED (h_descent's descent half; h_one_shot), and several rest
   on code reading.
4. The R1 no-remedy ruling rests on a decision-level proxy [off] (C651/C652). Seed 77529 is a labelled known gap.
5. The QPC audit lesson (C665: a declared condition without a reader; a reader counting NOT-REACHED cells) is answered
   two ways. D-9.2 names the instrument of every condition. Case 10 rehearses the NOT-REACHED exclusion in every reader
   that applies it.
6. The STAB-E list was selected at 99712ec32, and QB differs from it (D-4).
7. The ledger-only columns (`harness_qpsum_*`, including the zero-motion cap and exhaustion sums) are lower bounds
   (P5). No bar reads them.

**Settler rulings on the open items (2026-11-30), applied in this draft.**
1. Rule 4 CONFIRMED (D-9.3, with its rationale).
2. QPD-P DROPPED as an arm, from legs, counts and the matrix. It remains a dormant default-off option in the shipped
   commit, evidenced by its existing fixtures and mutants, and is a candidate for a later dedicated round.
3. The walls budget of 60 solo re-runs per leg ACCEPTED; exceeding it is a STOP (D-8).
4. G1-B re-read at QB KEPT (PREFREEZE-GATES-r4 r4-2).
5. The conditional specs ACCEPTED with resolution by observation before the leg's stage-2 commit; extended to P4 and to
   the wall-row replacement P18 (D-5.1).
6. Importing the gate files byte for byte from `qpd` 846377366 by blob sha ACCEPTED.

# DECLARATION-QPD: the measured round for the degeneracy-robust QP walk (primary R1a-d) with amendments A0-A2 and the zero-motion cap correction

> **Status: FROZEN 2026-11-30 at stage 1 (bars and instrument specs); stage-2 instruments per D-3. Review chain: Codex REWORK, FREEZE-WITH-RIDERS, settler verification. No arm is pinned, and no row governed by this file exists.** r3 applied
> the settler's rulings on the eleven findings of the Codex review of r2 (verdict REWORK); r4 applies the settler's
> rulings on the five riders of the Codex review of r3 (verdict FREEZE-WITH-RIDERS); both lists are at the end of
> D-14. The `reach-r2` site tally names are settled by ruling as stage-2 data under binding conditions (OPEN-1, D-2.4.1). Freezing is a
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
> - **[assumption]**: a property of the inputs or of the data-generating process that nothing in this round enforces or
>   measures (a caller-input property, or a statistical model assumption). Stated so that every claim resting on it
>   is visibly conditional. Never a bar, and never read as confirmed by a row.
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
  never moves QB.
- **QPD lands on frozen QB (D-2.5).** If origin/m8 still equals QB at landing, the shipping commit lands as measured.
  If origin/m8 has moved past QB by landing time, a narrow replay (LAND, I-20) is acceptable ONLY together with the
  object-level proof of D-2.5 (I-27): the normalized install tree (public headers, package and config files) and every
  decision-relevant executable's own objects and link line are byte-identical between the QB-based and the m8-based
  build of that arm. Otherwise the round's evidence does not cover the landing base: a
  successor declaration, and a re-run of every decision-relevant leg on the new base, before anything lands.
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
  by the wrapper `legs/runcells_qpd.sh` (I-25).

### D-2.4 Diagnostic binaries (I-8, G1-B, the endpoint)

Three legs read rows from binaries that carry observation-only diagnostic code on top of an arm: N-CAP and N-R (the
reach diagnostic, I-8, on Q0 and on QP), G1-B (the six pdiv diagnostic commits on QB) and EP (the six pdiv diagnostic
commits on QB, QP, QmA..QmD). **A diagnostic binary is never a production arm and is never stamped as one.** Its rows
are pinned to its own record, and they count as evidence only through a reproduction control against the canonical
arm.

**The record: one `diag` line per diagnostic binary in BINARIES.txt, written by `build_arm.sh --diag` (I-1) before the
binary's first row.** Fields, all required, in this order:
1. `diag_id`: `<arm>+reach-r2` or `<arm>+pdiv6`. The only accepted ids are `Q0+reach-r2`, `QP+reach-r2`,
   `QB+pdiv6`, `QP+pdiv6`, `QmA+pdiv6`, `QmB+pdiv6`, `QmC+pdiv6`, `QmD+pdiv6`.
2. `base_arm` and `base_sha`: the arm name, and the SHA of that arm's `declare` line (equal, else refused).
3. `patches`: the ordered list of patch files, each as `<path under legs/>:<git blob sha>:<sha256>`. For `reach-r2`,
   the one file `legs/reach/qpd-reach-diag-r2.patch`. For `pdiv6`, the six files
   `legs/diag/pdiv-<n>-<commit>.patch`, made by `git format-patch -1` of a70c79e34, 1b3b5e06d, c3b4b8f1d, 964ea80ec,
   10f0b4699 and fd8fb73f7, in that order, committed at stage 2.
4. `derived_commit` and `derived_tree`: the commit and tree SHAs that `git am --keep-cr` of the patches in order onto
   `base_sha` produced. The tree SHA is the reproducible identity (it does not depend on commit dates).
5. `binary`: install prefix, lane binary path and its sha256.
6. `flags`: the `census_build.sh` blob sha, CMAKE_BUILD_TYPE, the compiler line, and every `-D` cache entry. All must
   equal the base arm's `declare` line except the prefix. Also `env_profiles`: the ids, from the closed table of
   D-2.4.1, that this diagnostic id may run under (the table gives the id's complete list; nothing else is accepted).
7. `diag_columns`: the row columns or `.row` keys the diagnostic binary may change in a row relative to the base arm's
   rows, or add to it. **It is not free text.** It is the closed list of D-2.4.1, copied verbatim: empty for `reach-r2`,
   the three detector keys for `pdiv6`. Any other content, and above all any production status, outcome, counter or
   measure column, is rc 2 token `DIAG-SCHEMA`, at `build_arm.sh --diag` (I-1) and at every reader.

**R-PIN for diagnostic rows (D-6.1):** a row is a diagnostic row iff its pin SHA is a `derived_commit` of some `diag`
line. Then:
- the row's pin equals that line's `derived_commit`, and its lane binary sha256 equals the line's;
- the line's `base_sha` equals the `declare` SHA of `base_arm`;
- the reader re-derives the tree by applying the committed patch blobs, in the recorded order, to `base_sha` in a
  throwaway worktree, and that tree equals `derived_tree`;
- the flags equal the base arm's;
- the row's column or key set equals the base arm's set ∪ `diag_columns` exactly (R-SCHEMA).

Any miss is rc 2. A row stamped with a production arm's SHA but produced by a diagnostic binary (its lane binary hash is
a `diag` line's) is rc 2, token `DIAG-STAMP`. A production reader (every reader of E-R, E-A, STAB, COMP, N0/N1, LAND)
refuses a diagnostic row: rc 2, token `DIAG-IN-PROD`.

**Reproduction control (required, else the leg is VOID, rc 2):**
- Corpus rows (`reach-r2`): the diagnostic rows with the diagnostic environment on equal the canonical arm's
  non-diagnostic rows of the same (cell, member), exactly, on every column outside `diag_columns`, the pin, the lane
  binary hash and R-EXCLUDE. **The two sides are in different forms** (the diagnostic rows are runcells2 `.row` files,
  run through I-25; the canonical rows are `results.csv` and `counters-hven-sqp.csv` rows), so the comparison is
  defined here (ruling, 2026-11-30), and it is the one I-4 (N-CAP) applies:
  - **Join key:** k = (problem_set, problem, options_label) of D-6.1 R-MODE, at member 0. A `.row` file is keyed by its
    task's (problem, label) and the corpus; the canonical row by the same three fields.
  - **Column map:** `legs/ROW-MAP.txt`, written at stage 2 from one health cell run both ways and committed with I-4. It
    maps every `.row` key to a canonical column of `results.csv` or `counters-hven-sqp.csv`, or to `none` (pin, lane
    path, `CELL_END`). A `.row` key not in the map, or a canonical column neither mapped nor in the R-EXCLUDE list, is
    rc 2 `ROW-MAP`.
  - **Compared:** the status (`outcome` and the solver status) and every counter of the canonical schema, exactly;
    measure columns by R-MEASURE; the closed `diag_columns` of D-2.4.1 excluded (none for `reach-r2`).
  - **Missing or extra:** a k present on one side only, a duplicate k, or a member other than 0 on either side is rc 2
    `COUNT`.
  - **Walls:** R-WALL first. A `.row` without `CELL_END` plus a timeout record is `dnf_wall` (R-ERR); a canonical
    `dnf_wall` row is a wall; the pair is classified BOTH-REACHED, NOT-REACHED or ONE-WALL (DIFF, re-run alone by I-21)
    before any column is compared. A wall row has no counters row and is never compared on counters.
  - Rehearsed by case 48.
- pdiv rows (`pdiv6`): the G1.2 form with the r3 exclusion. H0 and P diagnostic rows against the canonical arm's
  non-diagnostic i19 rows (52 rows). X1 and X2 diagnostic rows against the same diagnostic binary run with only the
  seed variable set (52 rows), because the X members exist only through the diagnostic seed. Compared outside
  `diag_columns`, the pin and the lane binary hash.

### D-2.4.1 The closed diagnostic schema and the allowed environment profiles (frozen at stage 1)

**What a diagnostic binary may add to a row: nothing.** Neither diagnostic family writes any row column. Both observe
through side files. The closed lists below are therefore the whole schema, and `legs/reach/DIAG-COLUMNS.txt` and
`legs/diag/DIAG-COLUMNS.txt` are committed at stage 2 as byte copies of the `diag_columns` cells of this table, not as
documents derived from the patches.

| diag ids | row columns or `.row` keys ADDED | row keys whose VALUE may differ from the canonical arm's row (`diag_columns`) | side outputs (never read as a row; never an input to a bar except where I-8 reads the `.reach` file) |
|---|---|---|---|
| `Q0+reach-r2`, `QP+reach-r2` | none | none | `<task>.reach`: one line `<name> <integer>` per tally |
| the six `<arm>+pdiv6` ids | none | exactly `side.backend_solves_detector`, `side.backend_solve_rhs_detector`, `side.backend_solve_refine_detector` | `<task>.diag` (`HVEN_PDIV_LOG`), `<task>.vec` (`HVEN_PDIV_VEC`) |

- **`pdiv6`: source of the closure [prod, code-read of a70c79e34, 1b3b5e06d, c3b4b8f1d, 964ea80ec, 10f0b4699,
  fd8fb73f7].** The six commits touch `include/hven/detail/pdiv_diag.h` (new), `include/hven/detail/qp/walk/ws_independence.h`
  (one declaration), `src/qp/walk/walk_engine.cpp`, `src/qp/walk/ws_independence.cpp`, `src/sqp/globalization/funnel.cpp`,
  `src/sqp/sqp_solver.cpp` and `src/sqp/sqp_solver_handle.cpp`. None touches a counter struct, a lane file or a row
  writer, so no row key is added. The three detector keys are the only fields the observation moves (PREFREEZE-GATES-r3:
  the env-gated `pdiv_dep_probe` inflates the detector solve tallies). They are excluded from the equality of the
  reproduction control and nothing else is. The seeded start perturbation (`HVEN_PDIV_X0_SEED`, a70c79e34) changes
  the run's input, not a column: it is why the X members exist only on a diagnostic binary (D-2.4).
- **`reach-r2`: what is frozen now.** The `.reach` side file carries exactly these names, spelled as here: `qp_solves`,
  `old_cap_would_fire`, and the 14 process-wide sums `ctr.repair_order_snaps`, `ctr.drop_band_repicks`,
  `ctr.ratio_band_ties`, `ctr.ratio_band_repicks`, `ctr.band_closing_repicks`, `ctr.band_pin_shift_admits`,
  `ctr.band_flag_extra_passes`, `ctr.band_closing_passes`, `ctr.band_budget_exhausted`, `ctr.exchange_band_repicks`,
  `ctr.exchange_leaver_residual_drops`, `ctr.perturb_activations`, `ctr.perturb_resets`, `ctr.perturb_resumes`
  (the `HVEN_QPD_COUNTERS_FIELDS` of solver_counters.h at H, with the prefix `ctr.`; the model, bd3603a23, spells them
  so). **A patch that forces an option is refused**: `build_arm.sh --diag` (I-1) refuses (rc 2, `DIAG-SCHEMA`) any
  `reach-r2` patch whose text contains `HVEN_QPD_FORCE` (the model patch has it; r2 must not, because the arms carry
  their options by build and a forcing variable would make a Q0 diagnostic row a different configuration).
- **OPEN-1 (settled by ruling, 2026-11-30): the per-site tally names of the `reach-r2` side file** (the part of the model
  patch's `kNames` that precedes the `ctr.` entries) cannot be known before the r2 patch exists: A0 and A2 move the
  sites the model names. They never reach a row, so the row schema above is closed without them. They are named at
  stage 2 from the patch in `legs/reach/SITES.txt`, under these binding conditions:
  1. SITES.txt is committed before the stage-2 commit of the first reach-dependent leg (N-CAP, N-R), with I-8.
  2. It maps exactly the four frozen killer-less sites of P17 (D-7 N-R) to tally names: every one of the four has at
     least one tally name, and no other site is mapped.
  3. I-8 refuses (rc 2, token `SITES`) any tally name in a `.reach` file that is not in SITES.txt or in the closed list
     above (`qp_solves`, `old_cap_would_fire`, the 14 `ctr.<f>`), and any frozen site that has no mapping.
  4. SITES.txt never changes after the first row of its leg (STOP 14); a change is a successor.
  5. Site tally names never enter a row schema, a `diag_columns` list or a COLUMNS file. Rehearsed by case 47.
- **Two requirements on the `reach-r2` patch (ruling, 2026-11-30).** (1) It carries the seed hunk of a70c79e34's
  `sqp_solver_handle.cpp` (`HVEN_PDIV_X0_SEED`) byte for byte, because N-R reads 26 pdiv cells × {H0, P, X1, X2} on
  `QP+reach-r2` and the X members exist only through that reader. (2) Its text contains no `HVEN_QPD_FORCE`. I-1
  `--diag` verifies both (rc 2 `DIAG-SCHEMA`); case 44 (f).

**Allowed environment profiles (closed; nothing else is accepted).** A profile is the complete set of `HVEN_*`
variables in the child process's environment, plus `MKL_NUM_THREADS=1` and `OMP_NUM_THREADS=1` always (D-6.1 R-PROTO).
`<run>` is the run directory, `<task>` the task name of the task file. An empty value is spelled `NAME=` and is, for the
two logging variables, inert: `pdiv::log()` and `pdiv_vec_file()` return null on an empty or unset variable (the same
spelling the earlier reach runs used through `runcells2.py`'s `NAME=value` extra arguments).

| profile id | run type | `HVEN_*` set, exactly | allowed on |
|---|---|---|---|
| `PROD-S` | every production row of a store leg (run_serial) | none | production arms |
| `PROD-R` | every production row of a runcells2 run (G6's NLP5 cells; the canonical rows of a pdiv reproduction control) | `HVEN_PDIV_LOG=`, `HVEN_PDIV_VEC=` | production arms (the arms contain no pdiv code, so these are inert) |
| `PDIV-DIAG` | `pdiv6` diagnostic run, members H0 and P | `HVEN_PDIV_LOG=<run>/<task>.diag`, `HVEN_PDIV_VEC=<run>/<task>.vec` | the six `pdiv6` ids |
| `PDIV-DIAG-SEED-1`, `PDIV-DIAG-SEED-2` | `pdiv6` diagnostic run, member X1 (seed 1), member X2 (seed 2) | `PDIV-DIAG` plus `HVEN_PDIV_X0_SEED=1` or `=2` | the six `pdiv6` ids |
| `PDIV-SEEDONLY-1`, `PDIV-SEEDONLY-2` | the seed-only control of X1, X2 (D-2.4) | `HVEN_PDIV_LOG=`, `HVEN_PDIV_VEC=`, `HVEN_PDIV_X0_SEED=1` or `=2` | the six `pdiv6` ids |
| `REACH-ON` | `reach-r2` diagnostic run, corpus cells and pdiv members H0, P | `HVEN_PDIV_LOG=`, `HVEN_PDIV_VEC=`, `HVEN_QPD_REACH=<run>/<task>.reach` | `Q0+reach-r2`, `QP+reach-r2` |
| `REACH-ON-SEED-1`, `REACH-ON-SEED-2` | `reach-r2` diagnostic run, pdiv members X1, X2 | `REACH-ON` plus `HVEN_PDIV_X0_SEED=1` or `=2` | `QP+reach-r2` |
| `REACH-SEEDONLY-1`, `REACH-SEEDONLY-2` | the seed-only control of X1, X2 on `reach-r2` | `HVEN_PDIV_LOG=`, `HVEN_PDIV_VEC=`, `HVEN_PDIV_X0_SEED=1` or `=2` | `QP+reach-r2` |

- **The seed is a function of the member, not a choice.** X1 runs under seed 1 and X2 under seed 2 (the `x0seed` column of
  `tools/tasks_pdiv26.tsv`); H0 and P run with no seed variable. Any other seed value, any seed on an H0 or P member,
  and no seed on an X member, is refused.
- **Refused in every profile:** every `HVEN_*` variable not named in the profile's row, in particular
  `HVEN_QPD_FORCE`, `HVEN_PDIV_QPDUMP`, `HVEN_PDIV_WSQ`, `HVEN_PDIV_WSMINOR`, `HVEN_PDIV_DUMPQ`, `HVEN_PDIV_DUMPSITE`
  and `HVEN_PDIV_DUMPMAX` (the extra output and dump knobs of the pdiv patches). The task file's optional sixth column
  (per-task `ENV=VAL`) must be empty, except the one entry `HVEN_QPD_REACH={OUT}/<task>.reach` of a `REACH-*ON*` task.
- **Selection and record.** The profile is a function of (leg, binary, member): D-7 and this table fix it. I-25 chooses
  it and builds the child environment from it, so a caller's environment contributes nothing (as for the thread
  variables). It writes into `RUN.prov` `env_profile=<id>` and `env_hven=<the sorted NAME=value list actually
  exported, after {OUT} substitution>`. A reader refuses (rc 2 `ENV-PROFILE`) a `RUN.prov` that lacks either field, whose
  id is not allowed for the row's (leg, binary, member), or whose `env_hven` is not the exact expansion of its id.
  Store files carry no environment field; their profile is `PROD-S`, recorded in the leg log's header line
  `env.profile: PROD-S` (PROCESS-ATTESTED, D-11).
- **Reproduction controls compare like with like.** A diagnostic row of profile P is compared, outside `diag_columns`,
  only with the row of its control profile: `PDIV-DIAG` and `REACH-ON` rows with the canonical arm's `PROD-R` or
  `PROD-S` rows; `*-SEED-n` rows with the `*-SEEDONLY-n` rows of the same binary.

### D-2.5 The landing base

QB is frozen at the first row (D-2.1). **Landing.**
1. If origin/m8 equals QB when a `SHIP-*` outcome is to land: the landing head is the shipping commit (with the
   declared test-only commit of D-9.3, if any). LAND (I-20) and I-27 (the test-only commit against the shipping
   commit) run; then CI.
2. If origin/m8 has moved to M′ ≠ QB: I-27 runs for EVERY arm of D-2.2 (QB against M′; each QPD arm against its own
   commits rebased onto M′), over its whole target list. rc 0 for all seven, and then LAND (I-20) on the rebased shipping commit: the narrow
   replay is accepted and the landing proceeds to CI. Any rc ≠ 0 (an object differs, or a rebase conflicts): nothing
   lands from this round. A successor declaration names M′ as its base and re-runs every decision-relevant leg.

**The identity instrument (I-27, `legs/base_move_identity.sh`).** D-2.1 promises that everything decision-relevant is
identical between the measured arm and the m8-based landing build. Identity of `libhven.a` alone does not deliver that: a
public header that no library TU includes, or an inline function only an executable instantiates, changes what a consumer
or an executable runs without changing one archive member. So I-27 compares three things, and all three must be
identical. It uses the established `-ffile-prefix-map` method of the seam identity (I-24; the C658/C687 recipe):
- Inputs: the arm name, the measured arm SHA (on QB), and M′.
- It makes the m8-based arm tree: QB itself is replaced by M′; a QPD arm's commits above QB (the QPD commits and, for a
  band arm, the defaults commit) are rebased onto M′ with `git rebase --onto`. A conflict is rc 1, token
  `NOT-NARROW`.
- It builds both trees with the `census_build.sh` recipe of D-2.3, each in its own empty directory, with the same
  added flag `-ffile-prefix-map=<source root>=/hven-src` (and the same for each executable's own source root), so that no
  absolute path enters an object. It installs both (`cmake --install`), and builds every executable of the target list
  below against each install.
- **(1) The library.** The `ar t` member list of `libhven.a` (names and order) and every archive member, byte for byte.
- **(2) The normalized install tree.** The sorted list of relative paths under each install prefix, and every file
  under it byte for byte: the flattened public headers (hven's own and the vendored Eigen and fmt), `hvenConfig.cmake`,
  `hvenConfigVersion.cmake`, `hvenTargets*.cmake` and every other installed file. Before comparison each file has its
  install prefix and each build's source root replaced by the fixed tokens `/hven-install` and `/hven-src`, and nothing
  else is normalized. A path present on one side only, or a byte differing, is `INSTALL-DIFFERS`. This catches a header-only
  change that leaves `libhven.a` identical.
- **(3) Every decision-relevant executable.** For each executable of the target list: every object file of that
  executable's own target, byte for byte, and its link line after the prefix mapping (each external library named by
  path and sha256 on both sides). A difference is `OBJECT-DIFFERS`, naming the executable and the member.
- **The target list is closed and read from the record, not chosen by the caller.** It is every executable that has a
  line in BINARIES.txt, plus the SENS-Q grid and the GEN generator, which have no lane line:
  | executable | built from | used by |
  |---|---|---|
  | the corpus lane (`hven_bench_cell` at the corpus harness sha, D-2.3), one per arm of D-2.2 | the arm's `declare` line | E-R, E-A, STAB, COMP, G6, V2 (cert leg), LAND |
  | the i19 lane (pdiv-cell harness, D-2.3), one per arm that has canonical pdiv rows | the arm's `declare` line | the canonical rows of the pdiv reproduction controls (G1-B, N-R, EP) |
  | the SENS-Q grid (`legs/grid/qp_dump_grid.cpp`, I-14), one per arm | the arm's grid tag line (D-2.3) | Q (V-QP) |
  | the S-1 generator (`legs/gen/s1_generator.cpp`, I-16), for QB, Q0 and QP | the generator source | GEN (reported; listed so that the proof is complete, and a difference here is rc 1 like any other) |
  | the eight diagnostic binaries of D-2.4 | the `diag` line: the patches applied, in order, to the rebased arm | N-CAP, N-R, G1-B, EP |
  The test executables (`hven_tests` and the rest of ctest) are not in the list: no row of the round reads them, and
  they are re-run on the landing head by the CI leg. Every other executable a leg uses is Python or shell and carries
  its own blob check (R-SELF). I-27 enumerates the list from BINARIES.txt and refuses (rc 2, token `TARGET-UNLISTED`)
  a BINARIES line or a built executable that this table does not name.
- rc 0 iff (1), (2) and (3) are identical for every target. rc 1 `OBJECT-DIFFERS` or `INSTALL-DIFFERS` on any
  difference, with the differing members or paths listed; rc 1 `NOT-NARROW` on a rebase conflict. rc 2 on an
  unresolvable SHA, a recipe or `-D` mismatch between the two builds, a missing prefix-map flag in either build's compile
  commands, or `TARGET-UNLISTED`. **Any difference, in any target, forces the successor / full-rerun branch above.** No
  difference is classified as harmless by the instrument or by the caller.
- These identity builds are proofs, not measured binaries: no row is ever produced from them.

## D-3 The two-stage freeze (standing rule; neither stage can be waived)

**Stage 1: the declaration freeze.** One settler commit sets both status lines to FROZEN. It freezes:
- the arm definitions and the pin rules (D-2);
- corpora, members, seeds, counts and populations (D-4);
- every bar and condition (D-7, D-9);
- the decision rule, its truth table and its familywise proof (D-9.3, D-9.8);
- the diagnostic-binary record, its closed schema and allowed environment profiles, and the landing-base rule with its
  install-tree and executable identity (D-2.4, D-2.4.1, D-2.5);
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
- **HOLDOUT** is never run or read. Every name a leg runs or reads is checked against the harness's split pins by I-26
  (D-6) before the leg's first row, by `preflight_leg.sh` (I-2), by `runcells_qpd.sh` (I-25) before each launch, and by
  R-NAMES in every reader. A HOLDOUT or unknown name is rc 2.
- **No confirmation seeds.** r2's confirmation members x301.. are removed with the gray-zone rescue (D-9.3, D-9.8).
  No row on any seed x301 or above is produced or read for any arm; a reader given one refuses it (rc 2, R-COUNT).
- **The STAB-E selection is frozen from census rows at 99712ec32** (G6.2). QB differs from that pin by QPC-C1 and the
  polish fix. The list is not re-derived. Disclosed: a cell's class at QB may differ from its census class.

## D-5 Premises

| # | premise | tag | used by | if false |
|---|---|---|---|---|
| P1 | Q0 behaves like QB except where the old cap would have fired. Reasons: A0 is behaviour-identical (proof, QPD-AMEND-DESIGN 3). A1/A2 and R1a-d act only with an option on. The fold is additive columns | [prod] code-read; [derived] confirmed by N-CAP on member 0 only (D-9.4) | N-CAP, N0. NOT rule 4: rule 4's conditions read outcomes and do not depend on attribution (D-9.4) | STOP (N-CAP) |
| P2 | The new cap is ≥ the old cap on every trajectory (Q ≥ 0). So a Q0 row differs from QB only if the old cap fired in some QP solve of that cell | [prod] code-read | N-CAP attribution | STOP |
| P3 | A cell whose arm row has all 14 `qpd.*` counters 0 follows Q0's trajectory exactly (`ratio_band_ties` > 0 with zero re-picks is neutral, I-1a.1) | [prod] code-read | N0 | STOP |
| P4 | The lane at the harness sha prints the nested `qpd.*` fields through the SqpCounters X-macro with no lane change | [derived] (C620 A-2 text; never observed on this harness) | R-SCHEMA | RESOLVED by observation on the stage-2 health cells before ANY leg's stage-2 commit: the Q0 health row carries exactly the 14 `qpd.<f>` columns. If not, or unresolved: STOP before any leg (a harness change needs a successor) |
| P5 | The zero-motion cap's hits reach a row only as `harness_qpsum_zero_motion_cap_hits`, a ledger sum over the primary QpEngine only: a LOWER BOUND | [prod] (lane hven_bench_cell.cpp:1330-1396; solver_counters.h:483) | reported columns only; no bar reads it | none (that is why N-CAP attributes by the diagnostic tally, not by this column) |
| P6 | The cap exit is `status = kNumericalError` (walk_engine.cpp ~1019) | [prod] | D-9.4 prediction | prediction re-stated |
| P7 | No stored A coefficient is subnormal (A1's DAZ count, design P5) | [assumption] (a caller-input property; not enforced, not measured) | A1 soundness claim (D-10 (b)) | the floor is unsound for that QP; disclosed, not a bar |
| P8 | `Aix` is fresh at every ratio test (design P1) | [prod] code-read; [off] 4,587/4,587 bit-equal | A1 | disclosed |
| P9 | Constants κ_H 3.16e-4, η 1.78e-6, δ_m 3.16e-4·otol, η_d 1.78e-6, τ_d 1e-20 stand at QB | [off] bracket readings (C620 R-2); polish fix not bracketed | every band arm | G1-B decides; STOP if any does not stand |
| P10 | The polish-fix stale-face reach on QPD paths: 22 stale entries in 1,200,006 S-1 solves (6 variants, seeds 0..200,000), every one refused at stage 1, then stage 2 ran; 0 throws, 0 Debug asserts; seed 457563 stale only with bands on, kOptimal (C687) | **[off]** scratch counter, never committed, Debug | nothing; context for D-9.6 | none |
| P11 | Seed 172210 ends kNumericalError in all six variants, on m8 and on QPD alike (C687) | **[off]** | GEN (D-9.6) | listed as observed |
| P12 | The band-off risk figures of D-9.5 were measured at the search tree a91b1f74f, which is before R4, R7 and N4 | [off] | D-9.5 | stated, not re-derived |
| P13 | The options dump of each corpus row (`options/<problem>-hven-sqp.txt`, whose sha256 is the row's `options_digest`, harness `runners/run_serial.py` `sha256_file(dump_path)`) prints the five `qp.degeneracy_*` values, one line each, in the `dump_options` format, and differs between options configurations k (D-6.1 R-MODE) exactly as their labels do | [derived] (code-read: the five fields are in `HVEN_QP_OPTIONS_FIELDS`, include/hven/detail/qp/qp_options_fields.h at H, which `dump_options(const SqpOptions &)` renders; never observed on this harness) | R-MODE (D-6.1) | RESOLVED by observation (D-5.1) before the first corpus leg's stage-2 commit. Branch (a) the dump carries the five lines: R-MODE checks every row, per options configuration k, against digests computed INDEPENDENTLY from QB's dump of that k and the declared option values (D-6.1 R-MODE). Branch (b) it does not: the expected digest cannot be computed independently of the arm's own rows, so branch (b) is a **STOP** for every corpus leg (a successor must supply another independent mode check). Unresolved: STOP |
| P14 | The ens-lane store files carry `mkl.num_threads` / `run.corun.*` headers | [derived] (code-read: harness `runners/run_serial.py` at e80654847 writes `mkl.num_threads`, `run.mode` and, under `--corun-width`, the `run.corun.*` lines (lines 737-750, 812); never observed on an ens store) | D-11, R-PROTO | RESOLVED by observation (D-5.1). Branch (a) headers present: R-PROTO checks them (INSTRUMENT-CHECKED). Branch (b) absent: R-PROTO checks the runner log and box-lane hold lines instead (D-6.1); the thread count is then PROCESS-ATTESTED. Unresolved: STOP for the leg |
| P15 | The S-1 generator source builds against the arm builds as a test-only target with no src change | [derived] | GEN | GEN STOPPED (reported leg; no decision depends on it) |
| P16 | `make_arm_defaults.py`, the pdiv tools (`cmp.py`, `qpflip.py`, `harm.py`) and the S-1 generator (`scratch_s1.cpp`) exist only in git-ignored `.scratch/` trees. They are NOT durable | [process] | I-1, I-13, I-16 | committed verbatim at stage 2 with sha256 against the scratch copies |
| P18 | A solo re-run of a walled row (I-21) produces a row the store readers can read: same schema, pin and provenance, and identifiable as the re-run of exactly one (arm, cell, member) | [derived], unverified (the harness's own re-run mechanism was not inspected) | D-8, PREFREEZE-GATES-r4 r4-3.3 | RESOLVED by observation (D-5.1). Unresolved: STOP for every corpus leg and G6 |
| P19 | For each arm A tested by G-STAB-I, under the null H_A the name-level differences d_n = D_n(QB) − D_n(A) over the STAB-E names are mutually independent across names and each is symmetrically distributed about 0 given \|d_n\|. This is the null of the exact signed-rank test, under which its p-value satisfies P(p ≤ a) ≤ a for every a (exact sign-flip distribution; discreteness only makes it conservative). Names share the evaluation seed subset, so independence across names is assumed, not shown. The composite one-sided null (A no better, d_n not centred above 0) is covered only through the usual monotonicity of the signed-rank test under location shift, which is not proved here | [assumption] | the familywise bound (D-9.8) | the per-test validity, and so the bound, is not established. NULL (QB vs QB′) is an empirical check of the symmetric null on the base arm, not a proof |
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
| P13 | The options dump of one health cell per arm and per configuration class (default, `sqp-qn`, CAP at 1, CAP at 0.1, `@t`, an ensemble member, an evaluation member; D-6.1 R-MODE). Branch (a) iff every QPD arm's dump of every class has exactly one line per `qp.degeneracy_*` field, with the arm's D-2.2 values, and QB's dump of every class has none; branch (b) iff no dump has any such line. Branch (b) is a STOP (D-5). Anything else (some arms, some fields, wrong values): unresolved, STOP |
| P14 | The headers of every health store file. Branch (a) iff every file carries `mkl.num_threads` and, for every co-run file, all the `run.corun.*` fields R-PROTO names (D-6.1); branch (b) iff none does. Mixed: unresolved, STOP |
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
| I-21 | `legs/wall_rerun.sh` | every row-producing leg: G1-B, G6, E-R, E-A, N-CAP (diagnostic rows), N-R, STAB, COMP, EP, LAND | SPEC |
| I-22 | `legs/decide.py` | the decision | SPEC |
| I-23 | `legs/lean_check.sh` | L-LEAN | SPEC |
| I-24 | `legs/seam_identity.sh` | L-SEAM | SPEC (the C658/C687 recipe) |
| I-25 | `legs/runcells_qpd.sh` (calls `tools/runcells2.py`, blob 64f99796bdab…) | G1-B, N-CAP (diagnostic rows), N-R, EP, G6 (NLP5 cells) | wrapper SPEC; runcells2 EXISTS |
| I-26 | `legs/holdout_check.py` + the harness's `schema/holdout_guard.py` (blob d15c06df947d…, at the harness sha) | every leg that runs or reads a named problem (via I-2, I-25 and R-NAMES) | wrapper SPEC; holdout_guard EXISTS |
| I-27 | `legs/base_move_identity.sh` | LAND (D-2.5) | SPEC (the I-24 `-ffile-prefix-map` method; library, normalized install tree and every decision-relevant executable's objects and link line) |

### D-6.1 Rules every store and row reader applies (I-3 core; I-4, I-5, I-8, I-10..I-13, I-18 g6_input_check, I-19, I-20)

**Processing order (every reader; fixed).** A reader applies the steps below in this order and stops at the first
step that fails, with that step's rc. Every step prints its line first.
1. File level: R-SELF, R-ROOT, R-NAMES, R-PIN (production or diagnostic, D-2.4), R-PROV, R-PROTO.
2. R-SCHEMA.
3. Parse: a malformed row (field count, non-integer counter, empty status) is rc 2.
4. REL-RES (the results relation is complete; R-COUNT).
5. R-ERR.
6. REL-CNT (the counters relation equals the reached subset).
7. R-MODE.
8. R-WALL: every (cell, member) of a comparison is classified, with the I-21 re-run mapping applied.
9. Cross-arm equality, only over keys classified BOTH-REACHED, with R-EXCLUDE and the measure gate (R-MEASURE).
10. The leg's bars.

**The relational schema.** Per (leg, arm, corpus):
- RES = the rows of `results.csv`, keyed by (cell_id, member). CNT = the rows of `counters-hven-sqp.csv`, same key.
- **REL-RES:** keys(RES) equals exactly the D-4 roster of the corpus × the leg's members: every key once, none
  missing, none extra, no duplicate. A walled cell is IN RES (the harness writes a `dnf_wall` row with null
  measures, `runners/run_serial.py` lines 579-612). Any miss: rc 2, token `COUNT`.
- **REL-CNT:** keys(CNT) = { k ∈ keys(RES) : outcome(k) ≠ `dnf_wall` } exactly. A counters row for a `dnf_wall` key
  is rc 2 (`REL-CNT-EXTRA`). A non-wall key without a counters row is rc 2 (`REL-CNT-MISSING`); a void row has
  already stopped the reader at R-ERR (rc 1).
- **Key sets equal across arms** are required of RES only (step 4 gives each arm the same roster). CNT key sets are
  NOT compared across arms: they differ exactly by the walled keys, and those are classified at step 8. So a one-arm
  wall reaches step 8 and yields the rc 1 DIFF of R-WALL, never an rc 2 count refusal.
- runcells2 `.row` sets: the same, with RES = the `.row` files of the run (every task of the run's task file once)
  and the counters keys inside each `.row`; a `.row` without `CELL_END` is the wall analogue (R-ERR, R-WALL).

**R-MEASURE (the measure gate; frozen).**
- Measure columns, and only these, compare by the gate. Every other column compares exactly.
  - `results.csv`: `objective`, `kkt_stationarity`, `kkt_primal_eq`, `kkt_primal_ineq`, `kkt_complementarity` (klass
    `measure` in the harness's `schema/columns.py` at the harness sha).
  - `counters-hven-sqp.csv`: the members of the harness's `schema/side_columns.py` `MEASURE_COLUMNS` (at the harness
    sha) that are present in `COLUMNS-QB-counters-hven-sqp.txt`; the list is written at stage 2 into
    `legs/MEASURE-COLUMNS.txt` and committed with I-3. A name in `MEASURE_COLUMNS` absent from the file is simply
    absent.
  - runcells2 `.row`: the keys whose names are in the two lists above.
  - The 14 `qpd.*` columns are counters, compared exactly.
- **Metric.** Two spellings agree iff they are byte-equal, or both parse as finite IEEE doubles a, b with
  \|a − b\| ≤ max(1e-5 · max(\|a\|, \|b\|), 1e-13).
- **NaN, Inf, null.** Byte equality is tried first, so two identical spellings (`inf`/`inf`, `nan`/`nan`, empty or
  `null`/same) agree: the outputs are identical. Otherwise a non-finite or non-numeric spelling never passes the
  numeric path: `inf` against any other spelling, `nan` against any other spelling, `null` against a number, all
  DIFFER. A non-finite or null objective is never same-solution (D-9.1).
- **Source and calibration.** This is CLAUDE.md §7's calibrated near-ulp gate as the repository implements it. It is a
  relative gate with an absolute floor, not a count of ulps. hven `scripts/census_compare.py` `residual_columns_agree`
  (`RESIDUAL_ABS_FLOOR = 1e-13`, the non-finite rule) and `tests/bench/test_corpus_cells.cpp` (the
  "GATE DERIVATION: 1e-5 relative" comment, and the test `CorpusResidualGate.AcceptsEveryRecordedSpreadAndRefusesARealMove`);
  ported verbatim as the harness's `schema/compare.py` `measures_agree` (`MEASURE_REL = 1e-5`,
  `MEASURE_ABS_FLOOR = 1e-13`). I-3 imports `measures_agree` from the harness at its pinned sha; it does not
  re-implement it.
- Applies only to cross-process equality (identity legs, reproduction controls, LAND). Counters and statuses are
  always exact.

**R-PROTO (the co-run protocol; CLAUDE.md §7).** It checks the branch fixed by P14 (D-5.1), and refuses (rc 2,
`PREMISE-BRANCH`) to run the other.
- **Store files, branch (a).** The provenance block must carry exactly:
  - `# mkl.num_threads: 1`;
  - `# run.mode: co-run` for a co-run file, or `# run.mode: serial` for an exclusive-tier file;
  - for a co-run file: `# run.corun.width: 4`; `# run.corun.threads: MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 in every
    child`; `# run.corun.pinning:` with the harness's text at its sha; `# run.corun.tiering:` equal to
    `runners/corun.py` `TIERING_RULE` at the harness sha; `# run.corun.core_map:` with exactly 4 entries;
  - `# wall.quotable: false` for a co-run file.
- **Core map.** The 4 CPUs are distinct, each lies in the CPU set of the box-lane hold that ran the file, and no two
  share a (package, core_id) in `legs/TOPOLOGY.txt` (sysfs topology, written and committed at stage 2). So the run
  used one process per physical core, SMT siblings idle.
- **Box-lane hold.** Every store file and every runcells2 run maps to a box-lane hold line in the leg's committed log
  (lane, CPU set, start, end), and the file's `generated.utc` lies inside the hold. An exclusive-tier file's hold
  carries `--exclusive`.
- **runcells2 runs.** `RUN.prov` (written by I-25) must carry `mkl_num_threads=1`, `omp_num_threads=1`,
  `width=<4 co-run | 1 exclusive>`, `core_map=<cpu list>` (same core-map rule), `box_lane_log=<path>` and
  `exclusive=<0|1>` consistent with the width, `env_profile=<id>` and `env_hven=<list>` (D-2.4.1: the closed profile
  table; the id must be allowed for the row's leg, binary and member, and the list must be the exact expansion of the id).
- **Store files, branch (b).** The leg's runner log must carry, for every store file, the harness's
  `run_serial: CO-RUN width 4 (…) core map …` line (co-run) and the hold line; the core-map rule applies to it. The
  thread count is then PROCESS-ATTESTED (D-11).
- Any field missing, any other value, a missing log or hold line: rc 2, token `PROTO`.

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
- **R-NAMES / R-ROOT.** Arm names as in D-2.2; diagnostic ids as in D-2.4. Every problem name in a store or `.row` set
  passes I-26 (TRAIN under the harness's split pins; a HOLDOUT or unknown name is rc 2, token `HOLDOUT`). Each file's
  real path lies under the given root, else rc 2.
- **R-PIN.** Production rows: per store file, `hven.pin.sha` = the arm's BINARIES `declare` SHA, and the lane binary
  sha256 = the arm's. Per runcells2 run: `RUN.prov` names the arm's SHA and lane binary sha256, and each `.row`'s
  `hven_pin_sha` = the arm's SHA. BINARIES line: present; CMAKE_BUILD_TYPE `Release`; compiler line as recorded for QB;
  recipe blob and `-D` set equal to QB's except the prefix; base = QB's SHA; QB's SHA an ancestor of the arm SHA. Any
  miss: rc 2. **A stale pin** (a row stamped with any SHA other than the arm's declared one, e.g. a pre-rider QPD head)
  is rc 2. Diagnostic rows: the D-2.4 rules (`diag` line, re-derived tree, `DIAG-STAMP`, `DIAG-IN-PROD`).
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
  - runcells2 `.row`: `hven_pin_sha`;
  - in a diagnostic-vs-canonical reproduction control only: the `diag_columns` of the `diag` line (D-2.4), which are
    the closed list of D-2.4.1: the three r3 detector keys for `pdiv6`, and no column at all for `reach-r2`.

  Each excluded column is checked by its own rule (R-MODE, R-PIN, N1). Counters and statuses compare exactly. Measure
  columns compare by R-MEASURE.
- **R-MODE (independent expected digests, per options configuration; P13 branch (a) only).** The expected options dump
  of an arm is computed from declared values and QB's dumps, never from that arm's rows. **The unit is the options
  configuration k, not the arm.** The populations mix configurations whose non-QPD option dumps differ: the default and
  `sqp-qn` labels, the CAP corpora (`caller_step_limit` 1 and 0.1), the `trust_region_initial` perturbations of `@t`
  and of the pdiv member P, and the ensemble members (whose labels carry `ens_member=`, `x0_perturb_rel=` and
  `x0_perturb_seed=`, as `tools/tasks_nlp5_x.tsv` shows). One dump per arm would therefore be wrong for most rows.
  - **k := (problem_set, problem, options_label)**, the three fields of the row, with `options_label` the full label
    string as the row records it (base label and every `+key=value` override). Every dump, digest and expected text
    below is keyed by (arm, k). The key never omits the member or the override.
  - **E_QB(k)** := the options dump of a QB run of k, byte for byte (QB has no QPD option). Its source is QB's own rows:
    every k that a QPD arm runs (E-A, @t, PILOT-62, STAB-E and complement at x101..x100+K, the pdiv cells) is also a k
    of QB's E-R or G6 rows, so QB's own dump files are the independent source. A k that no QB row covers gets one QB
    health run (dump only), recorded as such. QB's dump is never the dump of a QPD-arm row.
  - **E_Q0(k)** := E_QB(k) with the five lines `qp.degeneracy_repair_key = false`, `qp.degeneracy_drop_band = false`,
    `qp.degeneracy_ratio_band = false`, `qp.degeneracy_exchange_band = false`, `qp.degeneracy_perturbation = false`
    inserted immediately after the `qp.hessian_known_convex` line, in that order (the order of `HVEN_QP_OPTIONS_FIELDS`
    at H, include/hven/detail/qp/qp_options_fields.h). Each inserted line copies the key prefix, separator and boolean
    spelling of that neighbouring `hessian_known_convex` line in E_QB(k), so nothing about the format is taken from a
    QPD arm's output. E_QB(k) must carry that line exactly once, else rc 2 `MODE`.
  - **E_A(k)** for a band arm := E_Q0(k) with exactly the lines of the options the arm enables (D-2.2) set to `true`.
    **E_A(k) differs from E_QB(k) in those five fields only**: every other line, including `trust_region_initial`,
    `caller_step_limit`, the member keys and every non-QPD default, is copied from E_QB(k) for that same k.
  - The expected digest is sha256 over the bytes of E_A(k) (the harness's `run_serial.sha256_file`, which is what
    `options_digest` is).
  - **The k-mapping is frozen before any QPD-arm row.** It is two committed files, written by I-3's committed code
    (subcommand `optkeys`, the same blob as the reader, so the reader and the generator cannot differ):
    - `legs/OPTIONS-KEYS.txt`: one line per k: the k-id (sha256 of the canonical string `problem_set|problem|options_label`),
      the three fields, the sha256 of E_QB(k), and the path of the QB row or health run whose dump is the source.
    - `legs/OPTIONS-DIGESTS.txt`: one line per (arm, k): arm, k-id, sha256 of E_arm(k), for the seven arms of D-2.2.
    The expected dump texts are committed under `legs/optdumps/<arm>/<k-id>.txt`.
  - **The k set is derived from the declared rosters, not from any row.** I-3 enumerates the k that D-4's populations and
    the task files imply (`tu/i19_spec.json`, `tools/tasks_pdiv26.tsv`, `tools/tasks_nlp5_x.tsv`, `readings/stabe-cells-r4.txt`,
    the @t and PILOT-62 label rules at the harness sha) and requires every one to have an E_QB(k) source. A k with no
    source, a source dump that lacks the `hessian_known_convex` line, or two sources of one k with different bytes, is
    rc 2 `MODE-KEY`. Mapping and stage-2 cross-check: **the mapping is committed (with I-3's rehearsal evidence)
    before the first row of any QPD arm in any corpus leg**, which is D-14 step 9b; `preflight_leg.sh` (I-2) refuses
    (rc 1) a QPD-arm corpus leg without it.
  - **Stage-2 cross-check, per configuration class.** The health cell of each arm (D-13 pre-flight) is run for each
    class of k that differs in a non-QPD option: default, `sqp-qn`, CAP at 1, CAP at 0.1, a `trust_region_initial`
    perturbation (`@t`), an ensemble member x1 and an evaluation member x101. For a health k, E_QB(k) is QB's own health
    dump of that k, and each arm's health dump equals E_Q0(k) or E_A(k) computed from it, byte for byte. A difference is a STOP for every corpus leg (the dump format or a default is not what the
    declaration says).
  - **Per row:** the row's k must be in OPTIONS-KEYS.txt (else rc 2 `MODE-KEY`); its `options_digest` must equal the
    OPTIONS-DIGESTS.txt entry for (arm, k); and the row's dump file hashes to it and equals the committed E_arm(k)
    byte for byte. Else rc 2, token `MODE`. A QPD arm's digest for another k, or another arm's digest for this k, is
    `MODE`. For a QB row the check is that its dump equals the committed E_QB(k) and carries no `qp.degeneracy_*`
    line. The one exception is a k that only QB runs (the null-seed members x201.. of QB'): it is listed in
    OPTIONS-KEYS.txt with source `SELF`, and its row's check is that the dump carries no `qp.degeneracy_*` line and that
    its digest is the sha256 of its own dump. No QPD arm runs such a k.
  - Under P13 branch (b) no independent E_A(k) exists; that branch is a STOP (D-5), and R-MODE refuses to run in it.
  - `.row` sets (runcells2): the same per-k rule applies to a `.row` key set that carries an options digest; whether
    the harness's `.row` carries one is read from `COLUMNS-QB-row.txt` at stage 2, and where it does not, no R-MODE
    claim is made for those rows beyond I-1's lexical screen and the arm's R-PIN.
- **R-COUNT.** Unique cell keys per arm. The per-corpus count equals D-4's (REL-RES). RES key sets are equal across the
  arms compared; CNT key sets are governed by REL-CNT and are not compared across arms. A seed outside the leg's
  declared members (for example x301 or above) is rc 2. A malformed row (field count, non-integer counter, empty
  status) is rc 2.
- **R-ERR (C617; a harness exit 0 is never read alone).**
  - **Wall first.** The void and exception tests below apply only to rows whose `outcome` is not `dnf_wall` (and to
    runcells2 `.row` files that are not the wall analogue defined below). A `dnf_wall` row has null measures and, when
    the cell walled before its first iteration, zero iterations and zero f-evaluations: it is a wall, not a void row. It
    is classified at R-WALL (step 8) and nowhere else, so it is never rc 1 `VOID` here. A wall row is also not an
    `error` row, and is not counted in the 100%-error test. A replacing solo row (I-21) is a non-wall row and is
    itself subject to the tests below. Rehearsed by case 46.
  - A void row (0 iterations and 0 f-evaluations, outcome not `dnf_wall`) is rc 1.
  - A non-empty `solver_exceptions.csv` is rc 1.
  - An `outcome` outside {optimal, infeasible, dnf_budget, dnf_wall, error} is rc 2.
  - An `error` row with an empty or `null` status is rc 2.
  - **An arm whose rows in a corpus are 100% `error`, of any kind, with or without a solve: rc 2.**
  - runcells2: a `.row` without `CELL_END` whose run log records the runner's timeout for that task (exit 124 under
    `RUNCELLS_TIMEOUT`) is the wall analogue and is treated as `dnf_wall` from here on. A `.row` without `CELL_END`
    and no timeout record, with `threw=1`, or with status `error` is rc 1; 100% such rows is rc 2.
  - The per-arm, per-corpus error count is printed.
- **R-WALL (D-8; step 8, after the I-21 mapping has substituted every replacing solo row).** Each (cell, member) of a
  comparison is in exactly one class:
  - **BOTH-REACHED**: no side `dnf_wall`. Enters cross-arm equality and every population.
  - **NOT-REACHED**: every side `dnf_wall` (co-run, or reproduced alone). Listed by name. Excluded from both sides of
    every population. Never zero-filled, never counted.
  - **ONE-WALL, no re-run record**: **DIFF**, rc 1, and the leg goes to D-8 (I-21). Never an rc 2.
  - **ONE-WALL, reproduced alone (DEVIATION)**: listed by name with the other arm's outcome; class F for the walling
    arm in status conditions; absent from cost, tail and equality comparisons (it has no counters).
  - In the one-arm leg (G6) there is no NOT-REACHED; a wall with no
    re-run record is rc 2 (`WALL-NORERUN`), and a reproduced wall is the arm's class F.

### D-6.2 Per-instrument specs

- **I-1 build_arm.sh / make_arm_defaults.py.**
  - Inputs: arm name, H's SHA, QB's SHA.
  - Output: a defaults commit (none for QB and Q0); the install; the lane; the grid; one BINARIES line.
  - rc 0 = built. rc 1 = the defaults diff touches anything except the five default initializers in qp_types.h
    (LEXICAL screen). rc 2 = unknown arm name, QB not the merge-base of H with origin/m8, or a `-D` or recipe mismatch
    across arms.
  - `--diag <diag_id>`: builds a diagnostic binary from its base arm's `declare` SHA and the committed patch files, and
    writes the `diag` line of D-2.4. rc 2 on an unknown id, a patch that does not apply, a patch blob not matching
    its file, or flags differing from the base arm's. Also rc 2 `DIAG-SCHEMA`: `diag_columns` or `env_profiles` not
    equal to the closed lists of D-2.4.1 for that id; a `reach-r2` patch containing `HVEN_QPD_FORCE` or lacking the
    a70c79e34 seed hunk byte for byte.
- **I-2 preflight_leg.sh.**
  - rc 0 iff all of these hold:
    - every instrument the leg names has an INSTRUMENTS line and a matching working-tree blob, with rehearsal evidence
      that is all PASS;
    - BINARIES lines exist for the leg's arms, and each lane binary on disk hashes to its line;
    - the harness checkout is at its declared SHA;
    - decoded `libpb.so` exists for every CUTEst problem of the leg's corpora;
    - I-26 returns rc 0 over every problem name of the leg's task lists;
    - `legs/PREMISES-RESOLVED.txt` records the leg's premises as resolved, and P13 is in branch (a) for a corpus leg;
    - for a corpus leg of any QPD arm, `legs/OPTIONS-KEYS.txt`, `legs/OPTIONS-DIGESTS.txt` and `legs/optdumps/` are
      committed, their blobs equal their INSTRUMENTS.txt lines, and every k of the leg's task lists is in them
      (D-6.1 R-MODE).
  - rc 1 otherwise. rc 2 on an unknown leg or a missing INSTRUMENTS.txt.
- **I-3 qpd_store_check.py.**
  - Inputs: store root, arms, corpora with counts.
  - Applies D-6.1. Writes `manifest-<leg>.json` (files, sha256, classification of every (cell, member)).
  - Subcommand `optkeys`: generates `legs/OPTIONS-KEYS.txt`, `legs/OPTIONS-DIGESTS.txt` and `legs/optdumps/` (D-6.1
    R-MODE) from QB's dumps and the declared option values, deriving the k set from the rosters. It is the same blob as
    the reader, so the generator and the checker cannot differ. rc 2 `MODE-KEY` on a k without a QB dump, a duplicate k
    with differing bytes, or a QB dump without exactly one `qp.hessian_known_convex` line.
  - rc as D-6.1. Every reader of the leg re-runs it in-process (qpdcore). It also runs standalone before I-9 and
    before power.py.
- **I-4 n_cap.py (N-CAP). Scope: member 0 of the four corpora, and nothing else (D-9.4).**
  - Inputs: Q0 and QB member-0 stores (four corpora); the `Q0+reach-r2` diagnostic rows of the same cells (D-2.4,
    profile `REACH-ON`), after their reproduction control, whose `.row`-against-store comparison (join key k at
    member 0, `legs/ROW-MAP.txt`, columns compared, missing or extra rows rc 2, R-WALL first) is defined in D-2.4.
  - Bars, each over member-0 cells only:
    - (a) every (cell) whose Q0 and QB rows differ (outside R-EXCLUDE) carries `old_cap_would_fire` > 0 in its Q0-diag
      row: CAP-MOVER, listed with its counters;
    - (b) every cell with tally 0 is identical;
    - (c) Q0 carries all 14 `qpd.*` = 0 on every row;
    - (d) non-vacuity: compared cells per corpus > 0.
  - rc 1 on (a)-(c), rc 3 on (d). The mover set may be empty: a zero mover count is a result, not a vacuity failure.
  - The diagnostic tally's own positive control is I-8's.
  - Output: the member-0 mover list, and the line `UNATTRIBUTED-SCOPE: members x1..x5 (TRAIN/CAP) and x1, x2 (NLP-46)
    not examined; movers appearing only there are not attributed`.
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
  - The diagnostic binaries are `Q0+reach-r2` (for N-CAP) and `QP+reach-r2` (for N-R), recorded and pinned per D-2.4.
    The patch is applied to the arm's commit (local, never pushed) and adds env-gated, observation-only relaxed-atomic
    tallies:
    - the old draft's per-site tallies (§11 sites), re-pointed after A0/A2;
    - process-wide sums of the 14 counters over every QpEngine solve;
    - the new `old_cap_would_fire` tally (`pt_events > 2(n+mi)` at a point where the derived cap did not fire).
  - Reproduction control: D-2.4's corpus form (diagnostic rows with env on against the canonical arm's member-0 rows,
    exact outside `diag_columns`, the pin and the lane binary hash). For N-R's 26 pdiv cells × {H0, P, X1, X2}: D-2.4's
    pdiv form. Else rc 2 VOID.
  - Positive control: `qpd_exhaustion_scenario` seed 4718 (the old cap fired, the derived one does not) yields
    `old_cap_would_fire` > 0, else rc 3.
  - Reads `legs/SITES.txt` (D-2.4.1). rc 2 `SITES` on a tally name outside SITES.txt and the closed list, or on a
    frozen site with no mapping.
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
  - The 26 pdiv cells × {H0, P, X1, X2} for QB, QP, QmA..QmD, on the diagnostic binaries `<arm>+pdiv6` (D-2.4).
  - Reproduction control: D-2.4's pdiv form per arm (H0/P against the arm's canonical non-diagnostic i19 rows; X1/X2
    against the same diagnostic binary with only the seed variable set), else rc 2 VOID.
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
- **I-19 g1b_read.py.** As PREFREEZE-GATES-r4 r4-2, on the diagnostic binary `QB+pdiv6` pinned per D-2.4. rc 1 if a
  constant does not stand. rc 2 if a control is VOID or a D-2.4 rule fails.
- **I-20 land_check.py (LAND; a POST-selection check, never an input to decide.py).** Runs only after decide.py has
  printed a `SHIP-*` token. The landing head's member-0 rows on the four corpora equal the shipping arm's member-0 rows
  exactly (outside `hven_pin_sha`, `options_digest`, `options_label`, `wall_s`; measures by R-MEASURE), else rc 1. When
  origin/m8 has moved (D-2.5 case 2), it refuses to run (rc 2, token `NO-OBJECT-PROOF`) unless I-27's rc-0 records for
  all seven arms are committed. rc 2 per D-6.1.
  - **LAND is a row-producing leg and has walls.** Its 760 landing-head rows are produced co-run under D-11 (R-PROTO
    applies to them) and a cell can wall. Each (cell) of the comparison is classified by R-WALL (D-6.1) with the I-21
    mapping applied: a one-arm wall is a DIFF, re-run alone (I-21) before it is called anything; a landing-head wall
    reproduced alone where the shipping arm's row reached a status is a DEVIATION, which is rc 1 here (nothing ships,
    STOP 12); a cell walled on both sides is NOT-REACHED, listed on a `LAND-NOT-REACHED` line and excluded from the
    comparison (it adds no evidence and removes none). Non-vacuity: compared cells per corpus > 0, else rc 3. The
    per-leg walls budget of D-8 applies.
- **I-21 wall_rerun.sh.**
  - Re-runs each DIFF (arm, cell, member) alone under `box-lane --exclusive` with the leg's own wall, and records the
    run, the hold lines and the row, in the re-run store and mapping file of D-5.1 (P18). The co-run store is never
    edited; I-3 applies the replacement through the mapping.
  - Used by every row-producing leg (D-6 table). In G6 it runs every QB `dnf_wall` row (r4-3.3).
  - rc 2 if the box-lane log shows no exclusive hold, or if the leg's DIFF count exceeds its budget (D-8).
- **I-22 decide.py.** Reads the verdict JSONs of I-4..I-8, I-10..I-14, I-15/I-9 V2, I-18 and I-19, including Q0's
  rule-4 verdicts (S1, S2, R1, V-QP, V2, G-STAB-1 against QB). **It does not read LAND or CI**, which are
  post-selection checks (D-9.3); a LAND, CI or confirmation-row JSON among its inputs is rc 2. It evaluates the truth
  table of D-9.3 and prints exactly one outcome line: one token followed by the row id, `[T1]`..`[T11]`. Tokens:
  `SHIP-QP`, `SHIP-QmA`, `SHIP-QmB`, `SHIP-QmC`, `SHIP-QmD`, `RUN-COMP <arms>`, `SETTLER interaction <arms>`, `SHIP-CAP`,
  `NOTHING`, `STOP <reason>`. `<arms>` lists the arms in the fixed order QmA, QmB, QmC, QmD. There is no `CONFIRM`
  token (D-9.8).
  - `RUN-COMP`, `SETTLER`, `STOP` are terminal for the invocation: nothing else is evaluated after them. After
    `SETTLER` nothing ships under this declaration (D-9.3). After `RUN-COMP` the COMP leg runs the listed arms in the listed order, and decide.py is invoked again on the same
    verdicts plus the new complement verdicts.
  - rc 0 = an outcome.
  - rc 2 = a missing verdict JSON, a JSON whose producer blob is not in INSTRUMENTS.txt, a JSON for a different arm
    pin, or a forbidden input (LAND, CI, confirmation rows).
- **I-23 lean_check.sh.** At H: `lake build` rc 0. No `sorry` token in `proofs/lean/QpdProofs/*.lean`. `lake env lean
  Axioms.lean` output equals the committed `axioms.txt`: 15 theorems, each `[propext, Classical.choice, Quot.sound]`.
  rc 1 otherwise. rc 2 on a missing toolchain.
- **I-24 seam_identity.sh.** Production libhven.a and walk_engine.o at H against H with the seam's src/include delta
  reverted, built in Release and in Debug with `-ffile-prefix-map`: byte-identical, and `nm` shows no seam symbol.
  rc 1 DIFFERS. rc 2 on an unresolvable SHA.
- **I-25 runcells_qpd.sh.**
  - Inputs: leg, arm or diagnostic id, task file, width (4 co-run, 1 exclusive).
  - Before launch: R-SELF; the BINARIES `declare` or `diag` line exists and the lane binary on disk hashes to it; I-26
    passes over the task file's problem names; the requested width equals the leg's declared width; a box-lane hold
    is held (exclusive for width 1), and the hold's CPU set contains `width` CPUs on distinct physical cores per
    `legs/TOPOLOGY.txt`.
  - It sets `MKL_NUM_THREADS=1` and `OMP_NUM_THREADS=1` itself, overriding the caller's environment, and pins one
    `runcells2.py` process per chosen CPU with `taskset`.
  - **Environment profile (D-2.4.1).** It chooses the profile id from (leg, binary, member), builds the child
    environment from the id (the `HVEN_PDIV_LOG=` and `HVEN_PDIV_VEC=` empty spellings are passed as `runcells2.py`
    extra arguments; a seed and `HVEN_QPD_REACH` come from the task file), and takes nothing from the caller's
    environment. It refuses before launch (rc 2, token `ENV-PROFILE`) a task file whose seed column disagrees with the
    member, a non-empty sixth column other than the one reach entry, and any `HVEN_*` variable outside the profile.
  - Writes `RUN.prov` with the fields R-PROTO requires (D-6.1, including `env_profile` and `env_hven`), plus the R-PROV
    fields and the pin.
  - rc 0 = run complete. rc 2 = any pre-launch check failing (tokens `BINARIES`, `HOLDOUT`, `WIDTH`, `HOLD`, `PINNING`,
    `ENV-PROFILE`).
- **I-26 holdout_check.py.**
  - Inputs: a list of (set, problem) pairs, or a task file or store.
  - For each name it applies the harness's own split lookup (`tu/i19_run.py` `split_of`, imported from the harness at
    its pinned sha): `sd` names against `sets/cutest-small-dense.json`; `hs` and CUTEst NLP names against
    `sets/split-v1.json` (verified first by `schema/split.py --verify`). It also calls `schema/holdout_guard.py` on
    the `sd` names (that guard covers the small-dense set only, by its own docstring).
  - rc 0 iff every name is TRAIN. rc 2 (token `HOLDOUT`) on any HOLDOUT or unknown name, a pin that fails
    `--verify`, or `holdout_guard.py` rc 3.
- **I-27 base_move_identity.sh.** As D-2.5. rc 0 identical in library, install tree and every target; rc 1 `OBJECT-DIFFERS`, `INSTALL-DIFFERS` or `NOT-NARROW`; rc 2 per D-2.5 (including `TARGET-UNLISTED`).

## D-7 Legs and bars

| leg | what | bar | instrument |
|---|---|---|---|
| **L-BUILD** | arms built (D-2); F1 Debug full ctest and F3 Release full ctest at H; Release ctest at each band arm's defaults commit | builds rc 0; F1 and F3 100% with the N2/N3 names passing (N2 = the property tests; N3 = the Debug run with Eigen asserts, the A0 assert and the h_first_entry assert active). Arm-commit ctest is REPORTED: tests that pin a default may fail there; the ship commit's ctest is the CI leg's | I-1, I-6 |
| **L-MUT** | `qpd_mutations.py` at H, all mutants | every must-kill mutant killed by a named killer | I-7 |
| **L-LEAN** | proofs at H | as I-23 | I-23 |
| **L-SEAM** | the rider's production identity at H | as I-24 | I-24 |
| **G1-B** | calibration at QB (PREFREEZE-GATES-r4 r4-2) | every constant stands | I-19, I-21, I-25, I-26 |
| **G6** | QB's 41 evaluation members (r4-3) | K chosen, or EXPLORATORY | I-18, I-21, I-25, I-26 |
| **E-R** | QB E-A (members 0, x1..x5; NLP-46 0, x1, x2; @t; PILOT-62), then the baseline certificate leg, then `ens.py freeze` ×2 (TRAIN/CAP, NLP-46) | full counts; freeze files committed before any QPD-arm row; **a false certificate on any QB row is a STOP** (a baseline defect; it blocks QPD until dispositioned) | I-3, I-9, I-15, I-21, I-26 |
| **N-CAP** | Q0 vs QB, member 0 ONLY, four corpora; the `Q0+reach-r2` diagnostic rows (D-2.4) | I-4 (a)-(d), scoped to member 0 (D-9.4) | I-4, I-8, I-21, I-25, I-26 |
| **N0 / N1** | each band arm vs Q0, member 0, four corpora | I-5 | I-5 |
| **N-R** | the reach diagnostic (`QP+reach-r2`, D-2.4) at QP: member 0 of the four corpora + the 26 pdiv cells | every killer-less site REACHED (S-1 ruling C620). **Frozen killer-less sites (P17):** (1) R1a ride ratio test, with the ride band_commit and the declined-ride full_step argument; (2) R1a set-aside restore carrying a re-pick note, and a closing commit after it; (3) R1a PassOverScan band and its budget guard (unit killers only); (4) R1c select_exchange band at the refused-blocker site (unit killers only). QPD-P's restore sites are not read: QPD-P is not measured this round | I-8, I-21, I-25, I-26 |
| **E-A** | each QPD arm's E-A (as E-R), then its certificate leg | inputs to D-9.2 | I-3, I-9, I-15, I-21, I-26 |
| **Q** | SENS-Q grids, QB and every QPD arm, both algebras | V-QP (D-9.2) | I-14 |
| **STAB** | STAB-E at K: QB' (null seeds), QP, QmA..QmD | inputs to G-STAB-I, G-STAB-H, J1, NULL | I-3, I-12, I-21, I-26 |
| **COMP** | complement at K: QP first; a leave-one-out arm only when decide.py prints `RUN-COMP` naming it (D-9.3), in the listed order | G-STAB-C | I-3, I-12, I-21, I-26 |
| **EP** | endpoint (I-13), on the `<arm>+pdiv6` diagnostic binaries (D-2.4) | J2 inputs | I-13, I-21, I-25, I-26 |
| **GEN** | the S-1 generator (I-16) | REPORTED; no bar. Mechanical: 0 throws | I-16 |
| **LAND** | POST-selection, after decide.py prints `SHIP-*` (never an input to it): the landing head per D-2.5 (the shipping commit on QB; or, if origin/m8 moved, that commit rebased onto M′ after I-27 passes for all seven arms) vs the shipping arm's member-0 rows. Row-producing: co-run per D-11, walls per D-8 | identical (I-20) and, when m8 moved, I-27 rc 0 for every arm; else nothing ships and STOP | I-20, I-21, I-26, I-27 |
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
- Same-solution condition: \|f_A − f_B\| ≤ 1e-6·max(1, \|f_B\|), both objectives finite and non-null; otherwise the cell
  is not same-solution (R-MEASURE's non-finite rule).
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

**GATES⁻(A, a)** := GATES(A, a) without G-STAB-C: the part readable before A's complement rows exist.

**JUST(X)** := J1(X) ∧ J2(X). JUST is read in the full primary's context (C against C − X). The leave-one-out
candidacy below uses those same readings for the components a leave-one-out arm retains. No two-out arm is built, so an
interaction between two components is not measured. Disclosed, not corrected.

C = QP. C − X = QmA, QmB, QmC or QmD for X = R1a, R1b, R1c or R1d. The fixed component order is R1a, R1b, R1c, R1d
(arms QmA, QmB, QmC, QmD); every list decide.py prints is in that order.

### D-9.3 The decision rule (applied by `legs/decide.py`, I-22; one exhaustive truth table; no arm is ranked against another)

**Inputs** (booleans, each read from a named verdict JSON; D-9.2 names the instruments):
- **PRE**: every precondition holds:
  - every leg of D-7 up to and including EP and COMP for QP has completed with its instrument at rc 0 (a one-arm-wall
    DIFF first resolved by D-8);
  - L-BUILD, L-MUT, L-LEAN, L-SEAM, G1-B, E-R, N-CAP, N0/N1 and N-R have passed;
  - NULL holds; the endpoint is not VOID; no false NLP certificate on any QB row; no other D-12 STOP condition holds.
- **EXPL**: G6 read EXPLORATORY.
- **g**: G-STAB-I(QP, 0.05), i.e. p_QP ≤ 0.05 (the gate of the familywise argument, D-9.8).
- **G**: GATES(QP, 0.05). (G implies g.)
- **J_X** for X ∈ {R1a, R1b, R1c, R1d}: JUST(X). **J_all** := J_R1a ∧ J_R1b ∧ J_R1c ∧ J_R1d.
- For each X: **G⁻_X** := GATES⁻(C − X, 0.0125); **c_X**: C − X's complement verdict exists; **GC_X**: G-STAB-C(C − X)
  (read only when c_X).
- **N**: Q0 satisfies S1 ∧ S2 ∧ R1 ∧ V-QP ∧ V2 ∧ G-STAB-1 against QB (rule 4's no-harm conditions).

**Derived sets** (each evaluated only where the table row says so):
- **Cand** := { X : (∀ Y ≠ X : J_Y) ∧ G⁻_X }: the leave-one-out candidates. Qualification of a candidate is
  `JUST_others(X) ∧ direct_pass(X)`, with direct_pass(X) := GATES(C − X, 0.0125). There is no confirmed pass.
- **Need** := { X ∈ Cand : ¬c_X }: candidates whose complement rows are not yet produced.
- **Qual** := { X ∈ Cand : c_X ∧ GC_X }: the qualifying arms.
- **B** := PRE ∧ ¬EXPL ∧ g ∧ ¬(G ∧ J_all): the leave-one-out region.

**The truth table.** The conditions of the eleven rows are mutually exclusive and jointly exhaustive: rows T2-T11 all
require PRE; T2-T3 split EXPL on N; under ¬EXPL exactly one of (G ∧ J_all) [T4], ¬g [T5, T6] or B [T7-T11] holds,
because G implies g; inside B, Need is empty or not, and if empty |Qual| is 1, ≥ 2 or 0; T5/T6 and T10/T11 split on
N. Every combination of inputs therefore maps to exactly one row, and every row to exactly one outcome.

| row | condition | outcome (token) | terminal kind |
|---|---|---|---|
| T1 | ¬PRE | `STOP <first failed precondition>` | terminal; nothing decided |
| T2 | PRE ∧ EXPL ∧ N | `SHIP-CAP` | rule 4 (EXPLORATORY: no improvement-gated ship) |
| T3 | PRE ∧ EXPL ∧ ¬N | `NOTHING` | rule 4 |
| T4 | PRE ∧ ¬EXPL ∧ G ∧ J_all | `SHIP-QP` | rule 1 |
| T5 | PRE ∧ ¬EXPL ∧ ¬g ∧ N | `SHIP-CAP` | NO-BAND (gate closed: no leave-one-out arm is testable) → rule 4 |
| T6 | PRE ∧ ¬EXPL ∧ ¬g ∧ ¬N | `NOTHING` | NO-BAND → rule 4 |
| T7 | B ∧ Need ≠ ∅ | `RUN-COMP <Need, in order>` | terminal for the invocation; COMP runs the listed arms in order, then decide.py is invoked again |
| T8 | B ∧ Need = ∅ ∧ \|Qual\| = 1 | `SHIP-Qm<X>` for the one X ∈ Qual | rules 2/3 |
| T9 | B ∧ Need = ∅ ∧ \|Qual\| ≥ 2 | `SETTLER interaction <Qual, in order>` | terminal; nothing ships under this declaration, and rule 4 is NOT applied. A choice among the printed Qual needs a successor declaration (below) |
| T10 | B ∧ Need = ∅ ∧ Qual = ∅ ∧ N | `SHIP-CAP` | NO-BAND → rule 4 |
| T11 | B ∧ Need = ∅ ∧ Qual = ∅ ∧ ¬N | `NOTHING` | NO-BAND → rule 4 |

**Reading the table.**
- **Rule 1** is T4.
- **Rules 2 and 3 are one region, B.** Rule 2's situation (QP passes GATES, JUST fails for exactly one X) gives
  Cand ⊆ {X}: only C − X has every other component justified. Rule 3's situations (QP fails GATES with g holding, or
  JUST fails for two or more components) are the rest of B. With two or more JUST failures, every X has some other
  Y ≠ X failing, so Cand = ∅ and the row is T10/T11.
- **The formerly unmapped case** (QP passes GATES, exactly one JUST(X) fails, and C − X fails GATES) is T10 or T11:
  either G⁻_X fails (X ∉ Cand) or G-STAB-C(C − X) fails (X ∉ Qual), and Qual = ∅.
- **Multiple candidates.** Every candidate is evaluated, independently of the others; the outcome depends only on the
  SETS Need and Qual, so the order fixes only the printed lists and the COMP run order. Simultaneous candidates
  lacking complement rows are all named in ONE `RUN-COMP` line (T7) before any qualification is decided, so a later
  ship can never depend on which candidate's COMP happened to run first. Two or more simultaneous qualifiers are T9.
- **Terminal states.** `RUN-COMP`, `SETTLER`, `STOP`, and each `SHIP-*` and `NOTHING`, end the invocation. **Rule 4
  (T2, T3, T5, T6, T10, T11) is reached only from a terminal no-band-candidate state** (EXPLORATORY, a closed gate, or
  an empty Qual with Need empty). It is never reached from T9: under `SETTLER` no band arm and no cap ships by this
  file.
- **T9 cannot ship within this declaration (ruling, 2026-11-30).** No settler ruling after T9 ships anything under
  this file: not an arm of the printed Qual, not the cap. A settler's choice among Qual requires a **successor
  declaration** that is committed before any LAND row, names the one chosen arm, states its own familywise argument
  (this declaration's bound, D-9.8, claims nothing for that choice), and re-runs LAND, I-27 and CI under that arm's
  commits. It re-runs no decision-relevant leg, because the choice reads no new row. Until it is frozen, nothing lands.
- **No gray zone.** An arm with p ∈ (0.0125, 0.05] fails G⁻_X and is not a candidate. There is no confirmation leg and
  no `CONFIRM` token (D-9.8).
- **Re-invocation after `RUN-COMP`.** The second invocation reads the same verdicts plus the new complement verdicts.
  No leg adds rows to any arm's STAB-E population after the first invocation, so every G-STAB-I p-value is the same in
  every invocation; only GC_X (a guard) is newly read.

**Rule 4's rationale.** The N4 cap is a termination guard and the declared production change, correcting a defect that
m8 carries whatever the QPD options, so it can ship on its own no-harm evidence. Its conditions (N) read outcomes on
the E-A populations against QB. **They do not depend on attribution** (D-9.4): a Q0 mover that N-CAP did not attribute,
in a member N-CAP does not examine, still counts in S1, S2, R1, V2 and G-STAB-1 exactly as measured.

**What ships (each `SHIP-*` then passes the POST-selection checks LAND and CI; LAND is never an input to decide.py).**
- `SHIP-QP` or `SHIP-Qm<X>`: the arm's generated defaults commit on H, on QB. That commit carries A0, A1, A2, the N4
  cap, the counter fold and the dormant QPD-P option.
- `SHIP-CAP`: **Q0's commit, H as measured (every QPD default `false`), on QB.** That is the measured binary rule 4
  judged: it carries A0 (behaviour-identical), A1/A2 and R1a-d (inert with every option off), the fold and the cap. A
  commit carrying the cap without the rest of H is not a measured binary: landing it needs a successor that measures
  it (r2's "the N4 commit alone on m8" is withdrawn; finding 5's ruling allows a narrow replay only with object
  identity, which such a commit cannot have against Q0).
- Landing base and narrow replay: D-2.5.
- Test-only adjustments needed by flipped defaults are one declared test-only commit: no src/include change, checked
  lexically (necessary, not sufficient) and then by I-27 against the shipping commit (library, install tree, and every target's objects and link line identical).
- QPD-P is not an arm. It ships only as the dormant, default-off option inside a shipped commit.
- A LAND, I-27 or CI failure after a `SHIP-*` token means nothing ships: STOP.

**What is a STOP.** Every D-12 rule. In particular: any neutrality-leg failure (N-CAP, N0, N1); NULL rejecting; an
endpoint VOID; a G1-B constant not standing; a false NLP certificate on QB; a false QP certificate under a QPD arm;
an instrument rc ≠ 0 other than a DIFF awaiting D-8; the walls budget exceeded; LAND, I-27 or CI failing after a
`SHIP-*` outcome.

**What is not a STOP but a failure to ship.** Every D-9.2 condition. This includes the realized band-off risk
(D-9.5) and a JUST failure.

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

**What is asserted. Scope: member 0 of TRAIN-238, CAP-238-1, CAP-238-01 and NLP-46 (760 cells), and nothing else.**
- N-CAP attribution: every member-0 Q0-vs-QB difference on the four corpora carries `old_cap_would_fire` > 0 in its
  `Q0+reach-r2` row. Any unattributed member-0 difference is a STOP.
- The member-0 movers are listed by name with their counter deltas.
- A member-0 mover whose SQP status changes is listed on its own line, as a finding against the prediction.
- Nothing about the mover class is tuned after rows.

**What is NOT asserted (disclosed).** The diagnostic runs on member 0 only. Q0-vs-QB differences that appear only in
members x1..x5 (TRAIN/CAP), x1, x2 (NLP-46), the @t members, PILOT-62, or the evaluation seeds are **not attributed**:
this round neither lists them as cap movers nor shows that the cap caused them. They are not hidden either: they are
measured outcomes and enter every condition that reads those members.

**Rule 4 does not depend on attribution.** The movers' no-harm is judged by outcome conditions only: inside every band
arm's GATES, and in Q0's rule-4 conditions N (S1, S2, R1, V-QP, V2, G-STAB-1 against QB on the E-A populations). Those
conditions read every member they name, attributed or not, and none of them reads N-CAP's mover list. N-CAP's role in
the decision is a precondition (a member-0 unattributed difference is a STOP), not an input to rule 4's no-harm
judgement.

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

**How the risk enters the decision (no bar is relaxed or added for it).** If realized, it **may** show up as one or
more of:
- (i) an S1 robust loss or family deficit on an arm with R1a: that arm fails GATES;
- (ii) G-STAB-C or G-STAB-H worsening: that arm fails GATES;
- (iii) J1(R1a) or J2(R1a) failing: R1a is unjustified, so rule 1 cannot fire and QmA is judged in region B (D-9.3).

It need not show up in any of them. **PR-BAND is non-governing**: it is a reported readout, and no bar reads it. A
realized QP-level risk (for example more `qp_numerical_exits`, or more status churn at the QP level, on an arm with
R1a) can coexist with a `SHIP-*` outcome for that arm unless one of the named outcome bars (S1, S2, R1, V-QP, V2,
G-STAB-*, REACH, JUST) fails. The declaration accepts that: the ship rule judges SQP-level outcomes, and the QP-level
readout is disclosed in RESULTS.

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
   - So rule 1 is predicted not to fire. The expected path is region B with Cand = {R1b}: T7 (`RUN-COMP QmB`), then
     T8 (`SHIP-QmB`) if G-STAB-I(QP) holds at 0.05 (the gate), QmB passes GATES at 0.0125, and its complement holds.
     If G-STAB-I(QP) fails at 0.05, the gate is closed and the outcome is T5/T6 (rule 4), whatever QmB reads.
2. **QPD-P is not measured** (dropped by settler ruling; a candidate for a later dedicated round).
3. **QPC-C1 was exercised on 0 stable-solved ensemble cells** (RESULTS-QPC). QB's classes may differ from the census
   classes that selected STAB-E (D-4).

### D-9.8 Familywise error over every ship path (the proof)

**The family.** Each band arm A ∈ {QP, QmA, QmB, QmC, QmD} that ships makes one statistical claim: A improves stability
over QB on the STAB-E names. Its null H_A is P19's: under H_A the d_n are independent across names and symmetric about
0. The test of H_A is G-STAB-I(A): the exact one-sided signed-rank test, p-value p_A. Under H_A, P(p_A ≤ a) ≤ a for
every a (P19, [assumption]). A **false ship** is the shipping of any arm A whose H_A is true. The claim is:

> **P(some false ship) ≤ 0.05, whatever subset of the five nulls is true, with no assumption about the dependence
> between the five tests** (they share QB's rows and STAB-E's names, and are certainly dependent).

**The ship paths and their necessary conditions** (from D-9.3; every other condition of a path only shrinks it):
- QP ships only at T4, which requires G, hence g: **p_QP ≤ 0.05**.
- C − X ships only at T8. (A settler's choice after T9 is not a path of this declaration: it needs a successor
  declaration, D-9.3, and its error control is that successor's to state.) T8 requires X ∈ Qual ⊆ Cand ⊆ B, so it
  requires g (**p_QP ≤ 0.05**, the gate) and G⁻_X, hence **p_{C−X} ≤ 0.0125**.
- Rule 4 (`SHIP-CAP`, `NOTHING`) ships no band arm and makes no improvement claim; it is outside the family (below).
- There is no other path: the gray-zone confirmation of r2 is removed, so no arm with p_{C−X} > 0.0125 can ship, and no
  second set of rows is ever tested. The ship paths are T4 and T8, two; r3's third (a settler ruling after T9) is
  removed (D-9.3), and the proof below holds with one fewer path: it never used that path's extra condition, and
  removing a path can only lower the probability of a false ship.
- Re-invocation after `RUN-COMP` re-reads the same p-values (no STAB-E row is added after the first invocation, D-9.3),
  so the procedure tests each H_A exactly once.

**Proof (serial gatekeeping; Bonferroni within the second stage).** Let T be the set of true nulls, and F the event
"some arm in T ships".
- **Case 1: H_QP ∈ T.** Every ship path, for QP and for every C − X, requires p_QP ≤ 0.05. So
  F ⊆ {p_QP ≤ 0.05}, and P(F) ≤ P(p_QP ≤ 0.05) ≤ 0.05 by the validity of p_QP under H_QP.
- **Case 2: H_QP ∉ T.** Shipping QP is then not a false ship. A false ship is the shipping of some C − X with
  H_{C−X} ∈ T, which requires p_{C−X} ≤ 0.0125. So F ⊆ ∪_{X : H_{C−X} ∈ T} {p_{C−X} ≤ 0.0125}, and by the union bound
  (which needs no independence) P(F) ≤ Σ_{X : H_{C−X} ∈ T} P(p_{C−X} ≤ 0.0125) ≤ 4 × 0.0125 = 0.05.
- The two cases cover every T, so P(F) ≤ 0.05 for every configuration of true nulls: the familywise error is strongly
  controlled at 0.05. ∎

**Why the gate's logical condition actually holds for this rule.** The serial argument needs exactly one thing: no
leave-one-out arm can ship unless H_QP was rejected at 0.05. In D-9.3 that is structural: the region B, which contains
every leave-one-out ship (T8, the only one), is defined with g as a conjunct, and the closed-gate
rows T5/T6 go to rule 4. The gate is the statistical rejection of H_QP (p_QP ≤ 0.05), not "QP passes GATES": a C − X may
ship when QP fails another bar (S1, G-STAB-C, …) or a JUST, as long as H_QP was rejected. That is what the proof uses,
and it is all the proof uses.

**What the bound does not cover.**
- Rule 4. `SHIP-CAP` makes no stability-improvement claim. Its conditions are non-inferiority guards (S1, S2, R1, V-QP,
  V2, G-STAB-1 "worsening not rejected at 0.10"), which block a ship when they fail and carry no error-rate claim of
  their own.
- The guards inside GATES (G-STAB-H, G-STAB-C, G-STAB-1 at 0.10, S1, S2, R1, REACH) and JUST. Each is an extra
  necessary condition; it can only lower the probability of any ship. Their own error rates are not controlled and not
  claimed.
- The validity of each p-value under its null. That is P19, an [assumption].

**Relation to ruling C620 D-1.** C620 D-1 fixed α/k = 0.05/4 = 0.0125 for a leave-one-out arm. In r2 that level was
applied in rule 3 without the gate (a C − X could ship after QP failed G-STAB-I), alongside QP's own test at 0.05 and
the gray-zone rescue. That procedure has no valid 0.05 bound: without the gate the plain Bonferroni total is
0.05 + 4 × 0.0125 = 0.10, and the rescue added more (Codex finding 2: 0.014375 per arm under independence alone).
**On that point C620 D-1 is superseded by this section: α/k = 0.0125 survives only as the second stage of the serial
gatekeeping above, behind the gate p_QP ≤ 0.05.** QP's own level, 0.05, is unchanged and is the level at which G6's
power simulator computes the improvement power (PREFREEZE-GATES G6.4, `tools/power.py`), so G6's K stays the K of the
test QP actually faces. G6 computes no power for the leave-one-out arms at 0.0125; their power is not claimed.

**Costs of this choice, disclosed.** If R1a's band-off risk makes QP worse while QmA would improve stability, the gate
is closed (p_QP > 0.05) and QmA cannot ship by this file, whatever its own p-value. That is the price of keeping QP at
the full 0.05 with no independence assumption. A Bonferroni split across all five arms, or a graphical procedure with
part of the level reserved for the leave-one-out arms, would trade QP's level (and G6's power basis) for that
possibility. Choosing it is a successor's decision, made before rows.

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
| FloatAccum standard model | every operation is (exact)(1 + δ), \|δ\| ≤ u; underflow out of scope | the design's premise P4 (the build's FP flags; not D-5's P4) [prod]; underflow by the prose count R7 + D-5 P7 [assumption] (not enforced) |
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
| Counter legs (E-R, E-A, STAB, COMP, N-CAP diagnostic rows, N-R, EP, G1-B, G6, LAND): one process per pinned PHYSICAL core of one 4-core box lane, SMT siblings idle, `MKL_NUM_THREADS=1 OMP_NUM_THREADS=1`; counters, statuses, objectives asserted (measures by R-MEASURE); wall-clock informational, never quoted | Store files: per P14's resolved branch (D-5.1): (a) threads, width and pinning INSTRUMENT-CHECKED by R-PROTO (D-6.1); (b) width and pinning INSTRUMENT-CHECKED by R-PROTO against the runner log and hold lines, threads PROCESS-ATTESTED. runcells2 runs: INSTRUMENT-CHECKED by R-PROTO on I-25's `RUN.prov` (I-25 sets the thread variables itself and is rehearsed, D-13) | R-PROTO; runner logs; box-lane hold lines; `legs/TOPOLOGY.txt` |
| NLP-46's 10 declared solo problems (E-R, E-A and LAND alike), and every DIFF re-run, under `box-lane --exclusive`, sliced in 60-90 min resumable holds | PROCESS-ATTESTED; I-21 refuses a re-run with no exclusive hold in its log | I-21 |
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
10. P4 refuted or unresolved (STOP before any leg); P13 in branch (b) or unresolved (STOP for every corpus leg); P14 or
    P18 unresolved at a leg's stage 2 (STOP for that leg); a health-cell options dump differing from its independent
    expected text E_A(k) (D-6.1 R-MODE), or a `MODE-KEY` miss in the k-mapping; or any other premise of D-5 whose "if false" column says STOP.
11. A leg whose instruments are not committed and rehearsed (`preflight_leg.sh` rc ≠ 0).
12. LAND, I-27 or CI failing after a `SHIP-*` outcome.
13. origin/m8 moving between the pin event and the first row without D-2.1's re-pin. After the first row, an m8 move
    is handled at landing by D-2.5: I-27 rc ≠ 0 for any arm means nothing from this round lands (STOP for landing; a
    successor re-runs every decision-relevant leg on the new base).
14. An instrument changed after its leg's first row: the leg's rows are void.
15. A harness exit 0 read as success without R-ERR and R-COUNT.
16. A HOLDOUT or unknown problem name in any leg's task list, store or `.row` set (I-26).
17. A diagnostic row read as a production row, or a production SHA stamped on a diagnostic binary's row (D-2.4); a `diag_columns` or `env_profiles` outside the closed lists of D-2.4.1 (`DIAG-SCHEMA`); a run whose environment is not the exact expansion of an allowed profile (`ENV-PROFILE`).

## D-13 Rehearsal (stage 2; rows health-only and discarded)

**Pre-flight, at the start of stage 2.** Its rows are health rows, discarded, never read by a leg.
- Decoded instances present, with the manifest equal.
- Every arm built and its BINARIES line written.
- One health cell per arm and corpus, and, for the options-dump check, one per arm and per configuration class of
  D-6.1 R-MODE (default, `sqp-qn`, CAP at 1, CAP at 0.1, `@t`, an ensemble member x1, an evaluation member x101).
- One SENS-Q row per arm.
- One runcells2 row per arm (i19).
- One GEN seed per variant.
- One diagnostic health row per `diag` id (D-2.4).
- From these: `COLUMNS-QB-<kind>.txt`, `legs/MEASURE-COLUMNS.txt` (R-MEASURE), the expected dumps E_A(k) of the health
  classes computed from QB's health dump of the same k alone (R-MODE) and the byte cross-check of every arm's health
  dump against E_A(k). The full k-mapping (`legs/OPTIONS-KEYS.txt`, `legs/OPTIONS-DIGESTS.txt`, `legs/optdumps/`) is
  produced after E-R and G6, at D-14 step 9b, and committed before any QPD-arm row, the runcells2 key set, the two `DIAG-COLUMNS.txt` files, `legs/TOPOLOGY.txt` (sysfs), and the
  resolution of P4, P13, P14 and P18 (D-5.1, `legs/PREMISES-RESOLVED.txt`). If P4 fails, or P13 resolves to branch
  (b), that is STOP 10 before any corpus leg.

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
    - a synthetic rule-1 verdict set (decide);
    - a clean `runcells_qpd.sh` run under a box-lane shim (I-25), whose `RUN.prov` passes R-PROTO;
    - a TRAIN-only name list (I-26);
    - the same SHA built twice in two directories (I-27).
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
30. **decide, refused inputs**: a verdict JSON missing; a JSON whose producer blob is not in INSTRUMENTS.txt; a LAND
    or CI JSON among the inputs; a verdict computed on seed x301 or above. All rc 2. (The truth-table rows are case 42.)
31. **wall_rerun**: one DIFF more than the budget; a re-run whose box-lane log shows no exclusive hold.
32. **cert leg**: a forced timeout (CERT-NOT-READ); a planted NOT STATIONARY point under a QPD arm (rc 0; I-9's V2 =
    false); a missing point file (CERT-NOT-READ).
33. **R-PROTO, thread count**: (a) a co-run store file with `# mkl.num_threads: 2`; (b) a `RUN.prov` with
    `mkl_num_threads=4`; (c) I-25 launched with `MKL_NUM_THREADS=8` in the caller's environment (expected: I-25
    overrides it, its `RUN.prov` reads 1, rc 0).
34. **R-PROTO, width and pinning**: (a) `# run.corun.width: 3`; (b) a core map with two SMT siblings of one physical
    core (per `TOPOLOGY.txt`); (c) a core-map CPU outside the hold's CPU set; (d) I-25 asked for width 3 on a co-run
    leg (`WIDTH`); (e) I-25 under a hold whose CPU set spans only 3 physical cores (`PINNING`).
35. **R-PROTO, missing header or log**: (a) a co-run store without `run.corun.threads`; (b) a store with no matching
    box-lane hold line in the leg log; (c) a `RUN.prov` without `box_lane_log`; (d) a reader invoked in the P14 branch
    that `PREMISES-RESOLVED.txt` does not name (`PREMISE-BRANCH`); (e) I-25 with no hold held (`HOLD`); (f)
    `PREMISES-RESOLVED.txt` without the leg's P14 line (preflight).
36. **HOLDOUT**: (a) a task file with `hs001` (HOLDOUT in `sets/split-v1.json`); (b) a store with a row for a HOLDOUT
    name; (c) an unknown name; (d) `sets/split-v1.json` altered so that `split.py --verify` fails; (e) a small-dense
    HOLDOUT name (`holdout_guard.py` rc 3).
37. **Walls, for every row-producing leg** (G1-B, G6, E-R, E-A, N-CAP diagnostic rows, N-R, STAB, COMP, EP, LAND), on a
    synthetic store or `.row` set of that leg's shape (LAND's shape is the landing head's member-0 rows against the shipping arm's): (a) a one-arm wall with no re-run record; (b) the same with a
    replacing solo record; (c) the same with a reproduced-wall record. Expected: (a) rc 1 DIFF (G6: rc 2
    `WALL-NORERUN`); (b) rc 0, output equal to that of the store with the solo row in place; (c) rc 0 with the
    `DEVIATION` line and class F for the walling arm (G6: class F; LAND: rc 1, STOP 12, because the landing head walls where the measured arm reached). LAND also rehearses (d) a cell walled on both sides: rc 0, listed on `LAND-NOT-REACHED`, and the output equals that of the store with the pair removed. For runcells2 legs the wall is a `.row` without
    `CELL_END` plus a timeout record; the same `.row` without a timeout record is rc 1 (crash), not a wall.
38. **Relational schema and measure gate** (D-6.1): (a) a counters row for a `dnf_wall` key: rc 2 `REL-CNT-EXTRA`;
    (b) a reached key without its counters row: rc 2 `REL-CNT-MISSING`; (c) a one-arm wall whose other arm carries a
    counters row: rc 1 DIFF, NOT rc 2; (d) a results key missing: rc 2 `COUNT`; (e) measure pairs, each in an otherwise
    identical identity-leg store, expected agree (rc 0) or differ (rc 1): (1.0, 1.00001) agree; (1.0, 1.0000200001)
    differ; (1e-14, 9e-14) agree (floor); (0, 1.1e-13) differ; (`inf`, `inf`) agree; (`inf`, `1e308`) differ;
    (`nan`, `nan`) agree; (`nan`, `1.0`) differ; (`null`, `0`) differ; a counter differing by 1 differs (no gate); a
    float column not in `MEASURE-COLUMNS.txt` differing in its last digit differs; (f) a non-finite objective in an S2
    pool: the cell is not same-solution (excluded, rc 0).
39. **Diagnostic binaries** (D-2.4): (a) a diagnostic row stamped with its base arm's production SHA: rc 2
    `DIAG-STAMP`; (b) a `diag` line whose patches are listed in another order (the re-derived tree differs): rc 2;
    (c) a patch file altered after its blob was recorded: rc 2; (d) a diagnostic row with a column outside
    `diag_columns`: rc 2; (e) a production reader given a diagnostic store: rc 2 `DIAG-IN-PROD`; (f) a `diag` line
    whose `-D` set differs from its base arm's: rc 2; (g) a `diag` line whose `base_sha` is not the base arm's
    `declare` SHA: rc 2; (h) `build_arm.sh --diag` with a patch that does not apply: rc 2.
40. **R-MODE independence** (P13, D-6.1): (a) QmB's defaults commit silently leaves `degeneracy_ratio_band = false`
    (QmB built as rk + eb only), and every row's `options_digest` is the sha256 of its own dump (internally
    consistent): R-MODE rc 2 `MODE`, and I-1's lexical screen passes it (rc 0, showing that the screen is not
    sufficient); (b) an arm commit that also flips `independent_working_set`, digest internally consistent: R-MODE
    rc 2, I-1 rc 1; (c) a Q0 health dump that differs from E_Q0(k) in one non-degeneracy line: the stage-2 cross-check
    fails (rc 2, STOP 10); (d) health dumps without any `qp.degeneracy_*` line (branch b): R-MODE refuses
    (`PREMISE-BRANCH`, rc 2) and preflight fails (rc 1).
41. **Base-move identity** (I-27): (a) the same SHA built twice in two directories: rc 0; (b) QB against QB + a
    docs-only commit: rc 0; (c) one literal changed in a src TU (`walk_engine.cpp`): rc 1; (d) an inline function
    changed in a public header that only the lane's TU instantiates: rc 1 (the lane objects are covered); (e) a new
    src TU (an extra archive member): rc 1; (f) a rebase conflict: rc 1 `NOT-NARROW`; (g) one build without
    `-ffile-prefix-map`: rc 2; (h) an unresolvable SHA or unknown arm: rc 2; (i) a test-only commit (tests/ only): rc 0;
    (j) LAND (I-20) invoked with origin/m8 moved and no I-27 records: rc 2 `NO-OBJECT-PROOF`; **(k) a header-only
    change that leaves `libhven.a` byte-identical (an installed public header edited in a comment, and, separately, a
    new installed header that no library TU includes): rc 1 `INSTALL-DIFFERS`, with every archive member identical and
    every executable object identical (this is the case the library-only comparison passed); (l) a change in
    `legs/grid/qp_dump_grid.cpp` only: rc 1 `OBJECT-DIFFERS` naming the SENS-Q grid, library and lane identical;
    (m) a link-line-only difference on one executable (a different external library sha256 for the lane), objects
    identical: rc 1 `OBJECT-DIFFERS`; (n) a diagnostic binary whose derived objects differ (a patch applied to a base
    whose `walk_engine.cpp` moved) while the base arm's objects are identical: rc 1 `OBJECT-DIFFERS` naming the
    `diag_id`; (o) a BINARIES line for an executable that the target table of D-2.5 does not name: rc 2
    `TARGET-UNLISTED`.**
42. **decide, every truth-table row** (D-9.3), each a committed synthetic verdict set with its expected line:
    - T1: (i) NULL rejects; (ii) N-CAP failed; (iii) QP's COMP verdict missing: `STOP … [T1]`.
    - T2: G6 EXPLORATORY, N true, QP otherwise passing everything: `SHIP-CAP [T2]` (not `SHIP-QP`).
    - T3: EXPLORATORY, N false: `NOTHING [T3]`.
    - T4: everything passes: `SHIP-QP [T4]`.
    - T5: p_QP = 0.06 (gate closed); every QmX at p = 0.001 passing GATES with complements; N true: `SHIP-CAP [T5]`.
    - T6: as T5 with N false: `NOTHING [T6]`.
    - T7 (i): G, JUST(R1b) fails, GATES⁻(QmB) holds, no QmB complement: `RUN-COMP QmB [T7]`.
    - T7 (ii), simultaneous candidates: g, QP fails S1, J_all, GATES⁻ holds for QmA and QmC, no complements:
      `RUN-COMP QmA QmC [T7]`.
    - T7 (iii): Cand = {R1a, R1c}, QmA's complement present and passing, QmC's absent: `RUN-COMP QmC [T7]`, not
      `SHIP-QmA`.
    - T8 (i), the predicted path: R1b unjustified, QmB at p ≤ 0.0125 passing GATES with its complement:
      `SHIP-QmB [T8]`.
    - T8 (ii): g, QP fails G-STAB-C, J_all, only QmD passes GATES⁻ and its complement: `SHIP-QmD [T8]`.
    - T9, simultaneous qualifiers: as T7 (ii) with both complements present and passing, N true:
      `SETTLER interaction QmA QmC [T9]` (rule 4 not applied although N holds; nothing ships under this declaration).
    - T10 (i), the formerly unmapped case: G, JUST(R1b) fails, QmB fails S2: `SHIP-CAP [T10]`.
    - T10 (ii): G, JUST(R1b) fails, GATES⁻(QmB) holds, QmB's complement fails G-STAB-C: `SHIP-CAP [T10]`.
    - T10 (iii): g, JUST fails for R1a and R1b, every leave-one-out arm otherwise passing: `SHIP-CAP [T10]`.
    - T10 (iv), no gray zone: G, JUST(R1b) fails, QmB at p = 0.03 and passing everything else: `SHIP-CAP [T10]`, no
      `CONFIRM`.
    - T11: T10 (i) with N false: `NOTHING [T11]`.
    - Determinism: the T9 set with its verdict JSONs supplied in another order prints the same line.
43. **R-MODE per options configuration** (D-6.1; P13 branch (a)). Committed synthetic dumps for five configurations of
    one problem (default, `sqp-qn`, CAP at 1, CAP at 0.1, and a `trust_region_initial` perturbation `@t`), with QB
    dumps that differ from one another in non-QPD lines, and an `OPTIONS-KEYS.txt` / `OPTIONS-DIGESTS.txt` generated
    from them by I-3 `optkeys`. (a) the clean store, QP and Q0 rows for every configuration: rc 0, and each row's dump
    differs from QB's dump of the same k in the five QPD lines only; (b) a QP row on the `sqp-qn` cell carrying the
    digest of the default cell's E_QP (a one-dump-per-arm error): rc 2 `MODE`; (c) the same on a CAP cell and on an `@t`
    cell: rc 2 `MODE`; (d) an `@t` row whose dump has a different `trust_region_initial` line from E_QB(k), digest
    internally consistent: rc 2 `MODE`; (e) a row whose k is not in OPTIONS-KEYS.txt: rc 2 `MODE-KEY`; (f) `optkeys`
    given a k with no QB dump, and a QB dump without the `hessian_known_convex` line: rc 2 `MODE-KEY`; (g) the
    stage-2 per-class cross-check with a QmB health dump on the CAP class only that differs from E_QmB(k) in one
    non-degeneracy line: rc 2, STOP 10; (h) a QPD-arm corpus leg's preflight without the committed mapping: rc 1;
    (i) a QB null-seed row (source `SELF`) with a `qp.degeneracy_*` line: rc 2 `MODE`.
44. **Diagnostic schema closure** (D-2.4.1): (a) a `diag` line whose `diag_columns` contains a production column
    (`status`, `outcome`, `factorizations`, `qp_numerical_exits`, or `qpd.drop_band_repicks`): rc 2 `DIAG-SCHEMA`, at
    `build_arm.sh --diag` and at every diagnostic reader; (b) a `diag` line whose `diag_columns` is the closed list
    plus one more key (`side.backend_solves`): rc 2; (c) a `reach-r2` line with a non-empty `diag_columns`: rc 2;
    (d) a diagnostic row that differs from its canonical row in a production column while that column is NOT in
    `diag_columns`: the reproduction control is VOID (rc 2), and the same row with the column added to `diag_columns` is
    still rc 2 by (a), so the control cannot be made to pass by widening the list; (e) a `pdiv6` row differing in one
    of the three detector keys only: reproduction control passes (rc 0); (f) a `reach-r2` patch containing
    `HVEN_QPD_FORCE`, and one lacking the seed hunk or carrying it altered: rc 2 `DIAG-SCHEMA` at `build_arm.sh
    --diag` (I-1 verifies both).
45. **Environment profiles** (D-2.4.1): (a) one run of each allowed profile id through I-25: rc 0, `RUN.prov` carries
    `env_profile` and the exact `env_hven`; (b) `PDIV-DIAG` launched with `HVEN_PDIV_QPDUMP` set in the caller's
    environment: I-25 drops it, `RUN.prov` shows the profile's list, rc 0; the same variable set in the task file's sixth
    column: rc 2 `ENV-PROFILE`; (c) an X1 task with seed 3, an H0 task with a seed, and an X2 task with no seed: rc 2;
    (d) `HVEN_QPD_FORCE` in a `REACH-ON` task: rc 2; (e) a `RUN.prov` without `env_profile`, or with an id not allowed for
    its (leg, binary, member) (`PDIV-SEEDONLY-1` on an H0 row; `REACH-ON` on a `pdiv6` binary), or with an `env_hven`
    that is not the profile's expansion: rc 2 `ENV-PROFILE` in the readers; (f) a seed-only control run whose
    `HVEN_PDIV_LOG` is a path: rc 2.
46. **Zero-work walls** (R-ERR, R-WALL; D-6.1), on a synthetic store and a `.row` set: a `dnf_wall` row with 0
    iterations, 0 f-evaluations and null measures (and, for runcells2, a `.row` without `CELL_END` plus a timeout
    record). (a) a one-arm zero-work wall with no re-run record: rc 1 with the `R-WALL` DIFF line, NOT the `VOID` line
    (G6: rc 2 `WALL-NORERUN`); (b) with a replacing solo row: rc 0, output equal to the store with the solo row in
    place; (c) with a reproduced-wall record: rc 0, `DEVIATION` line, class F; (d) walled on every arm: rc 0, listed
    NOT-REACHED, output equal to the store with the pair removed; (e) the same zero-work row with `outcome = error`
    (not a wall): rc 1 `VOID`, so the void test still binds every non-wall row; (f) a replacing solo row that is
    itself void: rc 1 `VOID`.
47. **Reach site names** (D-2.4.1 OPEN-1; I-8). On a committed synthetic `.reach` file and SITES.txt: (a) a tally name
    in the `.reach` file that is neither in SITES.txt nor in the closed list: rc 2 `SITES`; (b) a SITES.txt in which one
    of the four frozen killer-less sites has no mapping: rc 2 `SITES`; (c) a SITES.txt mapping a fifth site: rc 2;
    (d) the clean file: rc 0; (e) preflight with SITES.txt not committed, or its blob not equal to its INSTRUMENTS.txt
    line: rc 1; (f) a site tally name appearing in a `diag_columns` list: rc 2 `DIAG-SCHEMA`.
48. **Diagnostic `.row` against canonical store** (D-2.4 corpus control; I-4). On synthetic member-0 `.row` sets and
    store rows for the four corpora: (a) identical content: rc 0; (b) one counter differing: control VOID, rc 2; (c) a k
    on the `.row` side only, a k on the store side only, and a duplicate k: rc 2 `COUNT`; (d) a member other than 0 on
    either side: rc 2; (e) a `.row` key absent from ROW-MAP.txt: rc 2 `ROW-MAP`; (f) a `.row` without `CELL_END` plus a
    timeout record against a canonical `dnf_wall` row: rc 0, NOT-REACHED, listed; against a reached canonical row: rc 1
    DIFF (R-WALL first, not a counter comparison); (g) a `.row` with a mismatching `options_label` for the same
    problem: rc 2 `COUNT`.

### Applicability matrix (instrument by case)

**Instruments:**
- **A** I-3; **B** I-4; **C** I-5; **D** I-10; **E** I-11; **F** I-12; **G** I-18 (g6_input_check; power.py runs only
  after G); **H** I-8; **I** I-13; **J** I-9 (ens.py/i19_run);
- **K** I-14; **L** I-16; **M** I-19; **N** I-7; **O** I-6; **P** I-23; **Q** I-24; **R** I-17; **S** I-22; **T** I-2;
- **U** I-21; **V** I-1; **W** I-20; **X** `stabe_r4.py`; **Y** I-15; **Z** I-25; **AA** I-26; **AB** I-27.

**Cell codes:**
- `rc` = the expected rc;
- `si` = n/a, the instrument reads no store or row (it is a build, test, CI or decision tool);
- `ni` = n/a, it does not read the artifact the case mutates;
- `→A` = n/a for J: J runs only after A has passed on the same root, and no bar reads J's own handling of the case
  (the declared reliance in I-9);
- `see` = several sub-cases with the expected rc given per sub-case in the case text.

| case | A | B | C | D | E | F | G | H | I | J | K | L | M | N | O | P | Q | R | S | T | U | V | W | X | Y | Z | AA | AB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | 2 | ni | 2 | si | →A | ni | ni | si |
| 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | ni | ni | →A | ni | ni | ni | si | si | si | si | si | ni | 1 | ni | ni | 2 | si | ni | 2 | ni | si |
| 3 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | ni | 2 | 2 | 2 | si | →A | 2 | ni | 2 |
| 4 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni | ni | ni | si |
| 5 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni | ni | ni | si |
| 6 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | ni | ni | →A | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni | ni | ni | si |
| 7 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | →A | ni | ni | si |
| 8 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | →A | ni | 1 | 1 | si | si | si | si | si | ni | ni | ni | ni | 1 | si | ni | ni | ni | si |
| 9 | 1 | 1 | 1 | 1 | 1 | 1 | 2 | 1 | 1 | →A | ni | ni | 1 | si | si | si | si | si | ni | ni | 0 | ni | 1 | si | ni | ni | ni | si |
| 10 | 0 | 0 | 0 | 0 | 0 | 0 | ni | 0 | 0 | →A | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | 0 | si | ni | ni | ni | si |
| 11 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | 2 | ni | ni | ni | si |
| 12 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni | ni | ni | si |
| 13 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | 2 | 2 | si | si | si | si | si | ni | ni | ni | ni | 2 | si | ni | ni | ni | si |
| 14 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | ni | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2,1 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 |
| 15 | ni | 1 | 1 | ni | ni | ni | ni | 2 | 2 | ni | 1 | ni | 2 | si | si | si | si | si | ni | ni | ni | ni | 1 | si | ni | ni | ni | si |
| 16 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| 17 | ni | 3 | 3 | ni | 3 | 3 | ni | 3 | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni | ni | ni | si |
| 18 | ni | ni | 1 | ni | ni | ni | ni | ni | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni | ni | ni | si |
| 19 | ni | ni | ni | 0 | 0 | ni | ni | ni | ni | 0 | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni | ni | ni | si |
| 20 | ni | ni | ni | ni | ni | 0,0,1 | ni | ni | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni | ni | ni | si |
| 21 | ni | ni | ni | 0 | 0 | 0 | 2 | ni | 0 | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | 2 | ni | ni | ni | si |
| 22 | ni | ni | ni | ni | ni | ni | ni | ni | ni | ni | ni | 2,1,2,0 | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | ni | ni | ni | si |
| 23 | ni | ni | ni | ni | ni | ni | 2,2,2 | ni | ni | ni | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | 2 | ni | ni | ni | si |
| 24 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,1,1,1,2 | ni | si | si | si | si | si | si | si | si | si |
| 25 | si | si | si | si | si | si | si | si | si | si | si | si | si | 2,1,2 | si | si | si | si | ni | si | si | si | si | si | si | si | si | si |
| 26 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,1,1,2 | si | si | si | ni | si | si | si | si | si | si | si | si | si |
| 27 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,1,1,2 | si | si | ni | si | si | si | si | si | si | si | si | si |
| 28 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 1,2 | si | ni | si | si | si | si | si | si | si | si | si |
| 29 | 2,2,2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | ni | 2 | 2 | 2,2,1 | 2 | si | 2 | 2 | ni | 2 |
| 30 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 2,2,0… | si | si | si | si | si | si | si | si | si |
| 31 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 2,2 | si | si | si | si | si | si | si |
| 32 | ni | ni | ni | ni | ni | ni | ni | ni | ni | V2=false | ni | ni | ni | si | si | si | si | si | ni | ni | ni | ni | ni | si | 1,0,1 | ni | ni | si |
| 33 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | 2 | ni | 2 | si | si | si | si | si | si | ni | ni | ni | 2 | si | ni | 0 | ni | si |
| 34 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | ni | ni | 2 | si | si | si | si | si | si | ni | ni | ni | 2 | si | ni | 2,2 | ni | si |
| 35 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | ni | ni | 2 | si | si | si | si | si | si | 1 | ni | ni | 2 | si | ni | 2 | ni | si |
| 36 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | →A | ni | ni | 2 | si | si | si | si | si | si | 1 | ni | ni | 2 | si | ni | 2 | 2,2,2,2,2 | si |
| 37 | 1,0,0 | 1,0,0 | 1,0,0 | 1,0,0 | 1,0,0 | 1,0,0 | 2,0,0 | 1,0,0 | 1,0,0 | →A | ni | ni | 1,0,0 | si | si | si | si | si | si | ni | 0 | ni | 1,0,1,0 | si | ni | ni | ni | si |
| 38 | see | see | see | see | see | see | see | see | see | →A | ni | ni | see | si | si | si | si | si | si | ni | ni | ni | see | si | ni | ni | ni | si |
| 39 | 2 | see | 2 | 2 | 2 | 2 | ni | see | see | →A | ni | ni | see | si | si | si | si | si | si | ni | ni | 2 | 2 | si | ni | ni | ni | si |
| 40 | see | see | see | see | see | see | ni | ni | ni | →A | ni | ni | ni | si | si | si | si | si | si | 1 | ni | 0,1 | see | si | ni | ni | ni | si |
| 41 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 2 | si | si | si | si | 0,0,1,1,1,1,2,2,0,1,1,1,1,2 |
| 42 | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | si | 0 | si | si | si | si | si | si | si | si | si |
| 43 | see | see | see | see | see | see | ni | ni | ni | →A | ni | ni | ni | si | si | si | si | si | si | 1 | ni | ni | see | si | ni | ni | ni | si |
| 44 | 2 | 2 | 2 | 2 | 2 | 2 | ni | 2 | 2 | →A | ni | ni | 2 | si | si | si | si | si | si | ni | ni | 2 | 2 | si | ni | ni | ni | si |
| 45 | 2 | 2 | ni | ni | ni | ni | ni | 2 | 2 | →A | ni | ni | 2 | si | si | si | si | si | si | ni | ni | ni | ni | si | ni | 0,0,2,2,2,2 | ni | si |
| 46 | see | see | see | see | see | see | 2,0,0,ni,1,1 | see | see | →A | ni | ni | see | si | si | si | si | si | si | ni | 0 | ni | see | si | ni | ni | ni | si |
| 47 | ni | ni | ni | ni | ni | ni | ni | 2,2,2,0,2 | ni | ni | ni | ni | ni | si | si | si | si | si | si | 1 | ni | ni | ni | si | ni | ni | ni | si |
| 48 | 2 | see | ni | ni | ni | ni | ni | ni | ni | →A | ni | ni | ni | si | si | si | si | si | si | ni | 0 | ni | ni | si | ni | ni | ni | si |

**Notes on the matrix:**
- **Case 9, G = 2** (`WALL-NORERUN`). G6 has one arm, so a wall without a solo record is refused, never a DIFF.
- **Case 9, U = 0.** wall_rerun accepts a DIFF list and runs it. Rehearsed with a box-lane shim, and its log shows the
  exclusive hold.
- **Case 10, J.** Rehearsed and its behaviour recorded (whether ens.py zero-fills). No bar reads it (I-9).
- **Case 2, T = 1**: preflight re-hashes the lane binaries on disk.
- **Case 20, F** = REJECT, NO-REJECT, NULL-REJECTS.
- **Case 30, S**: 2 on each refused input.
- **Case 42, S**: rc 0 with the expected line, token and row id, per synthetic set; every row T1-T11 appears at least
  once.
- **Cases 33-36**: store-reading cells apply to sub-cases (a)/(b) of the artifact the reader reads (store files for
  A-G, W; `RUN.prov` and `.row` sets for H, I, M); Z's cells are I-25's own sub-cases ((c) for 33; (d), (e) for 34;
  (e) for 35; (a) for 36); T's cells are (f) of 35 and (a) of 36.
- **Case 37**: every row-producing leg's reader is rehearsed on its own leg's shape; U runs each leg kind's DIFF list
  under the box-lane shim.
- **Case 38, `see`**: (a), (b), (d) rc 2; (c) rc 1; (e) per pair; (f) rc 0.
- **Case 39, `see`**: (a)-(d), (f), (g) rc 2 for the diagnostic readers B, H, I, M; A, C-F, W are given (e).
- **Case 40, `see`**: (a), (b), (d) rc 2 for every R-MODE reader; (c) is A's stage-2 derivation (rc 2).
- **Case 41**: AB's fourteen cells are (a)-(i) and (k)-(o); W's is (j). In (k)-(o) every comparison other than the one
  named is identical, so the failing component is the one the case isolates.
- **Case 37 and LAND.** W is I-20: its cells are (a) rc 1 DIFF, (b) 0, (c) rc 1 (a reproduced landing-head wall is a
  DEVIATION that stops the landing), (d) 0 (`LAND-NOT-REACHED`).
- **Case 43, `see`**: (a) rc 0; (b), (c), (d), (e), (f), (g), (i) rc 2; (h) is T's cell (rc 1). A-F and W read rows (W reads the
  landing head's rows against the arm's); (f) and (g) are A's stage-2 derivation. All use committed synthetic dumps for
  the five configurations.
- **Case 47, H** (I-8): (a), (b), (c) rc 2, (d) rc 0, (f) rc 2; T's cell is (e).
- **Case 48, `see`** (B, I-4): (a) rc 0, (b) 2, (c) 2, (d) 2, (e) 2, (f) rc 0 against a wall and rc 1 against a reached row,
  (g) 2. A: (e) is A's map check. U runs (f)'s DIFF under the box-lane shim.
- **Case 44.** (a) and (b) rc 2 in every diagnostic reader (B, H, I, M), in A's core and in V (`build_arm.sh --diag`);
  C-F and W given a diagnostic store refuse it (rc 2, `DIAG-IN-PROD`, as case 39 (e)).
- **Case 45, Z**: (a) 0; (b) 0 for the caller's environment, 2 for the task-file column; (c) 2; (d) 2; (f) 2. A, B, H, I,
  M: (e) rc 2 `ENV-PROFILE`.
- **Case 46, `see`**: (a), (e), (f) rc 1; (b), (c), (d) rc 0. G: (a) 2 `WALL-NORERUN`, (b) 0, (c) 0 (class F), (d) not
  applicable (one-arm leg), (e), (f) 1. U is rehearsed with the box-lane shim on (a)'s DIFF.
- **Case 29**: A's three cells are the deleted line, the Debug build type and the stale base. V's three cells are the
  stale base, the unknown arm and the defaults patch touching `walk_engine.cpp` (lexical: rc 1). Every other
  applicable instrument is rehearsed on the deleted line.

**Coverage, by construction:**
- Every case row has at least one applicable cell.
- Every instrument column except J has at least one fail-closed (rc 2) cell: A-I, K, M, W by cases 1-13; L by 22;
  N by 25; O by 26; P by 27; Q by 28; R by 24; S by 30; T by 14; U by 31; V by 29; X by 21 and 23; Y by 29; Z by 2,
  34 and 35; AA by 36; AB by 41.
- The co-run enforcement path (R-PROTO, I-25) is rehearsed on wrong thread count (33), wrong width or pinning (34) and
  missing header, log or premise branch (35), in both P14 branches.
- Walls are rehearsed for every leg where a wall can occur, LAND included (37), the relational order that turns a
  one-arm wall into a DIFF rather than a count refusal (38 (c)), and the order that classifies a zero-work wall as a
  wall before the void test (46).
- The options configuration is rehearsed per k, on the default, `sqp-qn`, CAP and `@t` configurations (43). The closed
  diagnostic schema (44) and the allowed environment profiles (45) are rehearsed, including a production column
  placed in `diag_columns`, which must fail.
- The reach site names are rehearsed against the SITES.txt conditions (47), and the diagnostic `.row`-against-store
  join, with its missing, extra and wall cases, is rehearsed (48).
- I-27's install-tree and executable coverage is rehearsed on a header-only change that leaves `libhven.a` identical
  (41 (k)), on the SENS-Q grid (41 (l)) and on a link-line-only change (41 (m)).
- Every decision truth-table row is rehearsed (42).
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
9b. The options k-mapping (D-6.1 R-MODE): I-3 `optkeys` from QB's E-R and G6 dumps (and one QB health run for any k they
    do not cover), committed with its rehearsal evidence. No QPD-arm row exists before it.
10. E-A for Q0, then QP, QmA..QmD, each with its certificate leg.
11. N-CAP, N0/N1.
12. N-R.
13. Q.
14. STAB (QB', then the arms).
15. COMP (QP).
16. EP.
17. GEN (any time after step 4).
18. Readers.
19. `decide.py` (truth table, D-9.3); after `RUN-COMP`, COMP for the listed arms in the listed order, then `decide.py`
    again.
20. After a `SHIP-*` token only: the D-2.5 landing-base check (I-27 when origin/m8 has moved), then LAND (I-20, a
    row-producing leg, co-run, with I-21). After a `SETTLER` token nothing is landed: a successor declaration naming
    the chosen arm of the printed Qual is frozen first, and this step then runs under it (D-9.3).
21. CI.

**Budget (informational; co-run lane-hours, central estimates from the old draft and from QPC's E-A).**

| leg | cell-runs | lane-hours |
|---|---|---|
| G6 | 29,479 | 3-12 |
| E-A, 7 arms (QB, Q0, QP, QmA..QmD) | 5,984 each (4,422 + 1,190 @t + 372 PILOT), 41,888 in all | about 15 lane-min per TRAIN/CAP member, plus the NLP-46 exclusive tier |
| STAB, 6 binaries (QB' null seeds, QP, QmA..QmD) | 1,116·K | — |
| COMP | 533·K for QP, plus 533·K for each leave-one-out arm a `RUN-COMP` names (0 to 4): 533·K to 2,665·K | — |
| G1-B | 104 diagnostic + 104 control (52 canonical H0/P + 52 seed-only X1/X2) = 208 | — |
| N-CAP | 760 `Q0+reach-r2` rows (member 0 of the four corpora; its control reads the existing E-A member-0 rows) | — |
| N-R | 760 `QP+reach-r2` corpus rows + 104 pdiv rows + 104 pdiv control rows = 968 | — |
| EP | 6 arms × 104 × 2 (self-reproduction) = 1,248, + 6 × 104 control rows = 624: 1,872 | — |
| LAND | 760 member-0 rows of the landing head, co-run, with its own walls budget (D-8); I-27 builds (no rows) | — |
| options k-mapping (D-14 step 9b) | no row of its own: QB's E-R and G6 dumps; one QB dump-only health run for each k they do not cover, if any (the count is recorded in `OPTIONS-KEYS.txt`) | — |

GEN is in-process QP solves, about 1.2M per run.

The round is several lane-days. A 2-member pilot of QB (x101, x102) calibrates this before G6 is queued. QPD is ahead of
QPC-S in the landing queue (C688). The box is shared under the two-lane protocol.

**RESULTS.** `RESULTS-QPD.md`, containing:
- the provenance;
- every verdict JSON with the INSTRUMENTS blob shas that produced it;
- the NOT-REACHED, DEVIATION, SPIKE and PRE-EXISTING lists by name;
- the N-CAP mover list, member 0 only, with the `UNATTRIBUTED-SCOPE` line (D-9.4);
- the PR-BAND readout (D-9.5);
- the G-STAB tables;
- the endpoint counts;
- every decide.py line (token and truth-table row), in invocation order;
- the D-2.5 landing-base record (I-27 output if origin/m8 moved), LAND and CI.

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

**Disclosures added in r3.**
8. N-CAP attributes member-0 differences only; Q0-vs-QB movers that appear only in other members are not attributed
   (D-9.4). Rule 4 does not depend on attribution.
9. The familywise bound (D-9.8) rests on P19 [assumption] and covers the stability-improvement claim of a band-arm ship
   only. The gate costs the leave-one-out arms any chance to ship when H_QP is not rejected.
10. `SHIP-CAP` lands Q0's commit (H with every QPD default off), not a cap-only commit: only Q0 was measured.
11. PR-BAND is non-governing: a realized QP-level band-off risk can coexist with a `SHIP-*` outcome (D-9.5).
12. The measure gate is a relative gate with an absolute floor, which CLAUDE.md §7 calls "near-ulp"; it is not a
    count of ulps (D-6.1 R-MEASURE).

**Settler rulings on the Codex review of r2 (verdict REWORK, 11 findings; 2026-11-30), applied in r3.**
1. Decision totality: D-9.3 is an exhaustive truth table (T1-T11); `RUN-COMP`, `SETTLER` and `STOP` are terminal; rule
   4 only after a terminal no-band-candidate state; LAND is post-selection (I-20, I-22); every row rehearsed (case 42).
2. Familywise error: the gray-zone confirmation is removed (no x301 seeds, no CONF leg, no `CONFIRM`); a serial
   gatekeeping proof bounds every ship path at 0.05 with no independence assumption between tests (D-9.8); C620 D-1's
   α/k survives only as the gatekeeping's second stage, and is superseded on the ungated reading.
3. Diagnostic binaries: the `diag` record, its R-PIN rules and the reproduction control (D-2.4); I-8, G1-B and EP read
   diagnostic rows only through it; rehearsal case 39.
4. N4 attribution scoped to member 0 with disclosure; rule 4 independent of attribution (D-9.4, I-4, P1).
5. Base moves: QPD lands on frozen QB; a narrow replay only with object identity for all seven arms (D-2.5, I-27);
   otherwise a successor and a re-run of every decision-relevant leg; rehearsal case 41.
6. Coverage: I-25 and I-26 in D-6 and the matrix; R-PROTO defined (D-6.1); rehearsal cases 33-37; I-21 named in every
   row-producing leg (D-6, D-7).
7. P13 branch (b) is a STOP; R-MODE uses expected digests computed independently from QB's dump and the declared
   option values (D-6.1); rehearsal case 40.
8. Wall handling and the reader contract: processing order, relational schema, R-MEASURE (columns, metric, NaN/Inf/null,
   source) (D-6.1); rehearsal cases 37-38.
9. G4 population: PREFREEZE-GATES-r4 r4-0 records the actual row count and states that the erroneous wording neither
   governs nor contributes evidence.
10. Band-off wording: "may show up"; PR-BAND non-governing (D-9.5).
11. `[assumption]` premise tag added; P7 re-tagged; P19 added under it.

**Settler rulings on the Codex review of r3 (verdict FREEZE-WITH-RIDERS, 5 riders; 2026-11-30), applied in r4.**
1. R-MODE per options configuration: the expected dump is E_QB(k) per (problem_set, problem, options_label), and E_A(k) is
   E_QB(k) with the five QPD fields changed and nothing else; dumps and digests are keyed by (arm, k); the k-mapping is
   generated by I-3 `optkeys` from QB's own dumps and committed before any QPD-arm row (D-14 step 9b); the default,
   `sqp-qn`, CAP and `@t` configurations are rehearsed (D-6.1, D-13 case 43; P13, D-5.1).
2. I-27 compares the normalized install tree (headers, package and config files) and, for every decision-relevant
   executable (the corpus lane, the i19 lane, the SENS-Q grid, the S-1 generator, the diagnostic binaries), its own
   objects and link line; any difference forces the successor branch (D-2.5; case 41 (k)-(o)).
3. T9 cannot ship within this declaration. A choice among Qual needs a successor declaration naming the chosen arm and
   re-running LAND, I-27 and CI under it; D-9.8 has two ship paths (T4, T8) (D-9.3, D-9.8, case 42 T9).
4. Diagnostic schema closure: the diagnostic binaries add no row column; `diag_columns` is the closed list (empty for
   `reach-r2`; the three detector keys for `pdiv6`); the environment profiles are a closed table recorded in `RUN.prov`
   (D-2.4.1; cases 44, 45). OPEN-1 settled: the per-site tally names are stage-2 data in `legs/SITES.txt` under five
   binding conditions (D-2.4.1; case 47).
5. LAND is a row-producing leg: it is in I-21's legs, D-7, D-11 and case 37; R-ERR's void test applies only to non-wall
   outcomes, so a zero-work `dnf_wall` row is a wall first (D-6.1 R-ERR; case 46).

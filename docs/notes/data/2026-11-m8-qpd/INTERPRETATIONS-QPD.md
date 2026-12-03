# INTERPRETATIONS-QPD -- settler-approved readings of DECLARATION-QPD on the measurement kit (stage 2)

DECLARATION-QPD.md and PREFREEZE-GATES-r4.md (frozen at stage 1, 496022437) govern. This file records how the kit
configuration (`round.toml`) reads the places where the frozen text had to be interpreted to run on the kit, and the
settler's rulings on the stage-2 translation (ledger C731, C732). Every entry is APPROVED; none changes a bar, a
threshold, a corpus, an arm or a member set of the declaration. An entry here is cited by id from `round.toml`,
`INSTRUMENTS.txt` and the results.

## I-ROWMAP -- the ROW-MAP join (D-2.4 reproduction control; I-4; rehearsal case 48)

`legs/ROW-MAP.txt` is a BIJECTION on the compared surface. The compared surface is every canonical column of the
kit's rows of the arm (results columns and the arm's counters columns) minus the declared R-EXCLUDE columns. Every
`.row` key in any `.row` file is in the map; no key is listed twice; every target is a canonical column or `none`; no
target is an R-EXCLUDE column; every compared canonical column has EXACTLY ONE source key. A compared column with zero
sources, or with two or more, is rc 2 `ROW-MAP` (it would silently drop, or arbitrarily choose, a compared value).
Instrument: the kit's `rows` artifact kind and `row_identity` reader (join on (problem_set, problem, base label) at the
recorded member; walls classified first, R-WALL; measures by the frozen R-MEASURE gate). Rehearsal sub-cases: a counter
with zero sources -> rc 2; with two sources -> rc 2.

## I-WALL -- walls at member-pair grain

A wall is classified per compared arm pair at MEMBER-PAIR grain (one (cell, member) of arm A against the same (cell,
member) of arm B), not per cell. Both walled: NOT-REACHED, absent from every numerator and denominator, listed. One
walled: ONE-WALL, which must be SOLO-CONFIRMED (the kit's solo-confirm rule: a co-run wall is re-run alone under
`box-lane --exclusive`; an unconfirmed wall is refused, WALL-UNCONFIRMED). A confirmed one-arm wall is a genuine budget
outcome: class F (not solved) in S1 and in G-STAB's per-member outcome, and absent from S2 and R1 (they read cost on
cells solved in both arms). QPD runs `[wall] rule = "solo-confirm"` for every leg; the kit's conservative NOT-REACHED rule
is not used (it is admissible only for solved-count / cost readers, and QPD's certificate, N0/N1, J2 and REACH reads
need the solo rule).

## F-rulings (C732)

- **F1 -- lanes tree.** Every QPD arm's lane is built from the DECLARED lanes tree 4319ab1512e2de6dbc385eb964be182f0af4eb70
  (hven-bench `qpc-harness-glue` e80654847, D-2.3), not the kit checkout's own `lanes/`. `round.toml` declares it
  (`[build] lanes_tree`); `hvb build` builds the lane from that tree and records it as the build's `lane_src`; the loader
  refuses a build whose `lane_src` is not the declared tree (PIN-LANE-SRC).
- **F2 -- instrument identity.** An instrument is identified by the git blob sha of its shim (`legs/*`, this branch) plus
  the tagged, read-only kit export it calls (`kit-p3-qpd-<sha7>`, exported to `$HVB_DATA/kits/<tag>/`, its KIT-TREE).
  `INSTRUMENTS.txt` lists both for every instrument.
- **F3 -- pdiv NLP5 cells.** The five NLP-46 STAB-E (pdiv) cells, and G6's NLP5 cells, may run on the kit's corpus lane
  only if a QB health-cell row-identity check against runcells2 on those cells passes: condition `LANE-NLP5`
  (`row_identity`, the runcells2 `.row` artifact leg `H5R` against the kit leg `H5`, QB at x101), a PRE member. If it does
  not pass, PRE is false (a STOP): the cells are then run as an artifact leg on the declared i19 lane by a successor.
  The compared surface excludes R-EXCLUDE's `wall_s`, `options_label`, `options_digest` (D-6.1; `hven_pin_sha` on the
  `.row` side maps to `none` and is checked by RUN.prov's pin) and the planner-derived kit columns no harness emits
  (`cell_id`, `set_digest`, `split`, `budget_wall_s`, `counters.cell_id`): every status, counter and measure column is
  compared. The check needs box time (5 kit cells + 5 runcells2 cells) and has NOT been run.
- **F4 -- declared row reuse.** QPD's reuse of rows already measured (D-7) is the kit's row cache: a hit is journalled
  with its provenance (source round, leg, cell, measured-at time, solo|corun tier, source grade) and cited by every
  verdict. `round.toml` declares `[run] cache` explicitly. A governed lookup accepts only GOVERNED sources, and a
  non-baseline hit measured before the freeze is refused.
- **F5 -- NULL is two-sided** (approved as proposed): `signed_rank` `alternative = "two_sided"`, `expect = "no_reject"`.
- **F6 -- family_sign's parameters equal QPC 5.1's; none is set in `round.toml`.** QPC DECLARATION (hven m8
  f02e11035, docs/notes/data/2026-11-m8-qpc/DECLARATION-QPC.md) against the kit (hven-bench kit-p3):
  - currencies LA = factorizations, EV = eval_f + eval_jac (QPC :359) = `hvb/stats/rules.py:16` CURRENCIES and
    `hvb/stats/populations.py` `Obs.la` / `Obs.ev`;
  - cell rule WIN iff 10*lower <= 9*higher, LOSS symmetric, else TIE (QPC :368) = `rules.cell_verdict` (rules.py:21-28,
    100*lower <= 90*higher) with `win_percent` 10 (`hvb/stats/ensemble.py:40`);
  - same-solution |f_H - f_R| <= 1e-6 max(1, |f_R|) (QPC :368-370) = `same_solution` 1e-6 (ensemble.py:42) applied at
    ensemble.py:120;
  - "no family is '-' and the pool is not '-'; the reader's vote T_{j,f} < -floor_f in >= votes_needed(n) seeds;
    pooled_minus_vetoes" and "one term per problem NAME" (QPC :385-387) = `votes_num`/`votes_den` 5/6, `dedup_names`
    True, `pooled_minus_vetoes` True (ensemble.py:40-42), `votes_needed` = ceil(5n/6) (ensemble.py `votes_needed`),
    identical to the reader QPC names (hven-bench e80654847 `tu/ens.py:66-76, 92-93, 388`).
- **F7, F8** -- approved as proposed in the stage-2 translation report (ledger C732).
- **F9 -- frozen round-local instruments** (the declaration's I-numbered tools that are not kit readers) enter the kit
  only as TYPED PRECONDITION RECORDS (`hvb precondition record`, `[[precondition]]`), never as readers.
- **F10 -- N1 and N-CAP (c) are kit readers.** N1 ("no counter of a component the arm disables is non-zero anywhere")
  and N-CAP (c) ("Q0 carries all 14 qpd.* = 0 on every row") are `zero_counters` conditions (N1-QP .. N1-QmD, NCAPc),
  PRE members. N-CAP (a), (b), (d) stay the external precondition `N-CAP`.
- **F11 -- diagnostic production stays bespoke.** The diagnostic binaries, runcells2 runs and reach/endpoint/SENS-Q
  producers are run by their declared tools; the kit ingests their outputs only (artifact legs).
- **F12** -- approved as proposed in the stage-2 translation report (ledger C732).
- **hvcheck strict readings** (pass-set, mutations, object-identity) are approved as implemented in `tools/hvcheck`.
- **L-BUILD** -- the Debug (L-F1) and Release (L-F3) build + ctest at H run as a standard tool step under `box-lane`,
  each result recorded with `hvb precondition record`.
- **I-1 -- `build_arm.sh` is superseded by kit `hvb build`** (settler ruling): the arm BINARIES are the kit's, recorded in
  the store's BINARIES.json. `hvb build` runs from a detached hven-bench checkout at the pinned kit commit 8d91377 (KIT-TREE
  verified); every other kit call runs from the read-only export.
- **I-27 -- D-13 case 41 (f) NOT-NARROW and (o) BINARIES-target refusal** are not object-identity behaviours; their
  coverage is `legs/base_move_identity.sh`, which is needed before LAND, not before L-MUT.

## I-REPIN-P5 -- kit re-pin to kit-p5-qpd-f5a8437 (dated reading, 2026-12-03)

The kit pin moves from kit-p3-qpd-8d91377 (KIT-TREE 1773dabce5943d62288f8206ba77ffe3775b4215) to kit-p5-qpd-f5a8437
(hven-bench f5a8437, KIT-TREE d9b0267372d66188afd34e3b02fda32a05268474) before G1-B, the first cache-using leg, because
kit-p5 carries the cache-provenance fixes and cache entries must be re-derived from their source leg (rider 2, C733)
before any cache-using leg. F2 and the I-1 entry above read with the new tag and commit in place of kit-p3 / 8d91377.
round.toml is unchanged (`kit = "1.0.0"` holds for both), so config_sha256 is unchanged. The precondition records of
L-BUILD (L-F1, L-F3), L-MUT, L-LEAN and L-SEAM were recorded under the old export and keep its KIT-TREE in their `kit`
field; they are not re-taken or altered: a precondition record is a typed copy of an instrument output, reads no row and
uses no cache, and `hvb decide` validates it by round id, config_sha256, kind, source hash and rc, none of which the
re-pin moves (kit-p5's `precondition.value` is byte-identical to kit-p3's; read from the kit-p5 export, all five
records evaluate true). At the re-pin `hvb cache stats` (kit-p5) reports governed=0, old-format=46, conflicts=0.


## I-IMPORT -- the stage-1 import of the gate files and tools/, made late (C739 ruling 7; disclosed 2026-12-03)

PREFREEZE-GATES-r4 (header) and DECLARATION-QPD D-3 say the stage-1 freeze commit imports `PREFREEZE-GATES.md`, `-r2`,
`-r3`, `readings/stabe-cells.txt`, `readings/G1.txt` and `tools/` from branch `qpd` at 846377366 byte for byte, blob-checked.
**That import was not made at stage 1** (the freeze commit 496022437 carries no `tools/` or `readings/`). It is made now, at
stage 2 for G1-B, before any G1-B or G6 row exists: every file is `git cat-file blob 846377366:<path>`, and each file's git
blob equals the 846377366 blob and, where r4 names one, the r4-declared blob (PREFREEZE-GATES 460f0ffc, -r2 274c007e,
-r3 0e5ea655, stabe-cells ec8bc88e, G1 26ec7bef, power.py 335aa1d6, runcells2.py 64f99796, tasks_pdiv26.tsv d214416a,
tasks_nlp5_x.tsv a2508b8b; diaglines.py 97fbefdd per C739). No byte differs from the frozen source, so no frozen content
changes; what changes is only that the files now live in this directory. `tools/diaglines.py` is imported by `band.py` and
`calib_extra.py` (sys.path of their own directory) and is therefore in I-19's closure; INSTRUMENTS.txt lists it.

## I-G1B-WALL -- the G1-B wall, a declaration gap (C739 ruling 4; recorded 2026-12-03)

**Gap.** Neither DECLARATION-QPD (D-8, D-6.2 I-25) nor PREFREEZE-GATES-r4 r4-2 names the per-cell wall of the G1-B runcells2
runs; `tools/runcells2.py` (blob 64f99796) takes it from `RUNCELLS_TIMEOUT` (default 3600 s) in whatever environment launches
it. **Ruling C739-4:** G1-B uses the wall the original calibration run actually used. Evidence, read 2026-12-03 ~10:05 local:
the G1 run of 2026-11-26 (`r6`, `r6R`, `r6S`; driver `hven/.claude/worktrees/qpd/.scratch/qpd/leg_g1.sh` under
`chain_qpd.sh`) invoked the committed `tools/runcells2.py` three times without setting `RUNCELLS_TIMEOUT` (neither script
mentions it), so the default 3600 s applied; its logs carry no `rc=124` (no cell walled); the earlier pdiv provisional run's
runcells2 copy (`pdiv/.scratch/qpd/tools/runcells2.py`, blob 325905824) hard-codes `timeout 3600`. Both scratch directories
were deleted by another process between ~10:05 and 10:25 the same morning, after they were read; this paragraph is the record
of what they showed. **G1-B's wall is therefore 3600 s.** `legs/runcells_qpd.sh` (I-25) sets `RUNCELLS_TIMEOUT=3600` itself
for leg G1-B and launches runcells2 under `env -i` with a declared environment (PATH, LC_ALL, HOME/TMPDIR under the sub-run,
MKL_NUM_THREADS=1, OMP_NUM_THREADS=1, RUNCELLS_TIMEOUT, BOX_LANE_PHYS) plus the profile's HVEN_* values, so no caller
variable reaches a cell; RUN.prov records `timeout_s`. A solo re-run (I-21) uses the same wall (D-8).

## I-C739 -- how the C739 rulings were applied at stage 2 for G1-B (factual record)

- **Ruling 1 (builders).** `qpd-diag-QB-pdiv6` = QB f02e11035 + `git am --keep-cr` of the six `legs/diag/pdiv-<n>-<commit>.patch`
  (format-patch -1, D-2.4 order): commit 9400544ea7f3, tree f736bd2a25f9096dbe840ced5fcb4747af560ad2 (= the required tree); local,
  never pushed. `hvb build` takes its lanes tree only from round.toml `[build]` (one tree per round) and builds round arms only,
  so `legs/l_build.sh` gained `i19-declare` / `i19-diag`, which call the kit's own `hvb.data.builds.build_arm` from the detached
  kit checkout at f5a8437 (KIT-TREE d9b02673 verified) with `lanes_tree` = hven-bench 56fa03f:lanes (2282ece2b): build_id,
  recipe and library closure are the kit's computation, BUILD.json lands in `$HVB_DATA/builds/`, BINARIES.json is untouched, and
  the records are `legs/lbuild/BINARIES-extra.txt` (QB lane=i19: build 41e9bd90f0a03ecf; QB+pdiv6: build 6b46c451c7f80aca).
- **Ruling 3 (pre-flight artifacts).** `legs/TOPOLOGY.txt` (sysfs); health rows ACOPP30__default__H0 on QB lane=i19 (PROD-R)
  and QB+pdiv6 (PDIV-DIAG) through I-25 leg PREFLIGHT (`legs/health/`); `legs/COLUMNS-QB-row.txt` (326 keys) and
  `legs/diag/DIAG-COLUMNS.txt` derived from those rows by the commands in commit 358be3fab. The derived DIAG-COLUMNS equals the
  D-2.4.1 closed list in set and order, so the frozen "byte copy" and the ruling's "derived from the health row" coincide.
- **Ruling 5 (I-25).** runcells2.py (64f99796) was read before I-25 was written: it pins each solver child with `taskset -c <cpu>`
  to one cpu of `BOX_LANE_PHYS` and runs at most one child per listed cpu; I-25 sets `BOX_LANE_PHYS` to `width` cpus on distinct
  physical cores (TOPOLOGY.txt) whose SMT siblings lie inside the held lane (so they stay idle), and pins the runcells2 parent
  (which only polls) to the same cpus. One runcells2 process per sub-run, one sub-run per profile (`<out>/<profile>/`).
- **Ruling 6 (walled cells).** qpdcore `filtered_view` builds band.py's input: a reached cell's .diag (co-run, or the replacing
  solo re-run's, journalled `REPLACE ...`), a walled cell's partial .diag excluded; `VIEW-diag.json` (task, source, sha256) is
  recorded and its sha256 printed and written into I-19's JSON.
- **Ruling 9.** G1-B reads no kit row cache. **Ruling 10.** Every shim prints INSTRUMENT/STAMP/INTERP (and KIT where it imports
  the kit); the one bare kit call (l_build.sh's build_arm) is preceded by a logged `HVB-CALL` line.

## I-C741 -- the settler's C741 rulings for G1-B (dated reading, 2026-12-03)

1. **I-19's reproduction control compares measure keys by the gate (ruling 1).** The near-ulp gate of D-6.1 R-MEASURE (D-13
   case 38(e), column M) applies to measure (residual-class) keys only; counters, statuses and every non-measure key compare
   exactly. When every remaining difference outside `hven_pin_sha` and the three closed `diag_columns` keys is a measure key on
   which the gate accepts every pair, the control PASSES (rc 0 path; `CONTROL-DIFF ... gate agrees` lines, the keys and pair
   count in I-19's JSON); `CONTROL-FORM` no longer exists. Any other difference is VOID (rc 2). The `.row` measure set is
   `legs/MEASURE-COLUMNS.txt`, derived mechanically from the harness's `schema/columns.py` (klass `measure`) and
   `schema/side_columns.py` `MEASURE_COLUMNS` at 56fa03f (command and source blobs in its header and its commit), replacing the
   hard-coded result-column tuple that stood in for it in `legs/qpdcore.py`; qpdcore re-derives the list from the harness on
   every read and STOPs (`R-MEASURE`) if they differ. D-6.1 names `COLUMNS-QB-counters-hven-sqp.txt` as the presence filter for
   the side names; that file does not exist at G1-B's stage 2, so the filter is the committed `COLUMNS-QB-row.txt` (`side.<name>`
   present). For `.row` comparisons the two filters have the same effect (a key absent from the `.row` cannot differ); the corpus
   legs' re-derivation against the counters column list is theirs to make.
2. **I-2 case 29 is rc 2 (ruling 2).** A deleted BINARIES line of the leg is a missing pin input, refusal class: rc 2, token
   `PIN-INPUT` (the other checks still run and print). The frozen texts disagreed: D-13's matrix gives T = 2 for case 29, while
   D-6.2 I-2's spec text lists rc 2 only for an unknown leg or a missing INSTRUMENTS.txt (rc 1 otherwise). The ruling follows
   the matrix. A BINARIES key matched by more than one line stays an rc 1 failed check (not ruled; not a missing input).
3. **Other rulings, recorded (C741 ruling 3):**
   - `python -c` inside `legs/l_build.sh` is accepted (kit calls only).
   - The five D-4 spike cells stay in G1-B's population (I-19 prints the SPIKE line, as it does now).
   - I-19's rc 3 on an empty input set applies per constant (as implemented: the NONVAC check names each empty set).
   - The profile key includes the run name (`allowed_profile(leg, run, binary, member)`, as implemented).
   - Only `HVEN_I19_ARM_SHA` is normalised (sha) in the `-D` flag comparison of a diag record against its base arm's. As
     implemented (`qpdcore._norm_flags`), the record's own commit sha is replaced in every `-D` value, and in the two G1-B
     records (BINARIES-extra.txt) it occurs in `D:HVEN_I19_ARM_SHA` only, so the sha normalisation touches that key alone.
     Separately, the per-build directory `<build>/install|lanesrc|src` is mapped to a placeholder (it differs by build id
     by construction) in `CMAKE_CXX_FLAGS`, `CMAKE_INSTALL_PREFIX`, `CMAKE_PREFIX_PATH`, `HVEN_I19_ARM_PREFIX`; that path
     mapping is not a sha normalisation and is kept as it is (blob unchanged per ruling 3), reported for confirmation.
   - P18 is in G1-B's premise list (preflight `PREMISES="P18"`).
   - The corpus-lane P18 (`P18-corpus`, UNRESOLVED) is deferred to before the first corpus leg; it does not gate G1-B.
   - Later legs will use a leg-scoped R-SELF. It is NOT implemented now: G1-B's instruments keep their blobs except the I-19
     (`g1b_read.py`, `qpdcore.py`, `MEASURE-COLUMNS.txt`) and I-2 (`preflight_leg.sh`) changes above.
   The qpdcore change touches `measures_agree` / `is_measure_key` only, which nothing but I-19 calls; the I-21 (`wall_rerun.sh`
   imports `qpdcore.corun_manifest`) and P18 (`qpdcore.py p18`) evidence taken at the old qpdcore blob exercised functions whose
   text is unchanged.

## I-RSELF-LEG -- leg-scoped R-SELF; the ambiguous BINARIES key; the rulings for G6's stage 2 (dated reading, 2026-12-03)

Settler rulings given with the G6 stage-2 dispatch (2026-12-03), recorded here as made:
1. **Leg-scoped R-SELF, implemented before any instrument blob changes for G6.** An INSTRUMENTS.txt line carries path, blob and
   the leg set it serves (`legs={...}`); R-SELF matches the line whose leg set includes the current leg. G1-B's existing lines are
   scoped to {G1-B, P18, PREFLIGHT, REHEARSAL} so G1-B stays reproducible at its blobs. Rehearsed: right blob / wrong leg -> rc 2;
   two lines covering one leg -> rc 2. **As implemented:** one implementation, `legs/qpdcore.py` `self_check(rel, path, leg)`
   (CLI `qpdcore.py rself` for the shell shims): every line naming the path must carry exactly one `legs={}` token (an unscoped
   line is refused), exactly one line's set must contain the leg, and that line's blob must be the file's; the core checks its own
   line for the same leg. Adopted at new blobs of qpdcore.py, holdout_check.py (new required `--leg`), runcells_qpd.sh,
   wall_rerun.sh and preflight_leg.sh (in the shell shims R-SELF now follows a `--leg` pre-scan; in preflight the closed leg list
   is checked first, so an unknown leg stays rc 2 LEG). Those new-blob lines are scoped to the rehearsal pseudo-leg
   `REHEARSAL-RSELF` only: they serve no D-7 leg until a leg's stage 2 adds it with that leg's own rehearsal. The L-* lines are
   scoped to their own legs. Disclosed: shims at the pre-scoped blobs count every line naming their path, so the G1-B shims
   reproduce G1-B against G1-B's stage-2 commit's INSTRUMENTS.txt (unchanged in git), not against the current file.
2. **A BINARIES key matched by more than one line is rc 2 PIN-INPUT** (ambiguous pin input), in the next preflight_leg.sh blob
   (324d4faa). This supersedes the last sentence of I-C741 item 2 ("stays an rc 1 failed check (not ruled)").
3. **P18 on the corpus lane.** The declaration makes unresolved P18 a STOP for every corpus leg and G6. If G6 runs any cell on the
   corpus lane, P18 is resolved there first by the D-5.1 (line 430) observation through the kit's solo-confirm path, recorded in
   legs/PREMISES-RESOLVED.txt; if the kit cannot produce that observation, STOP and report.
4. **MEASURE-COLUMNS for corpus rows** are re-derived against `COLUMNS-QB-counters-hven-sqp.txt` (created per the declaration
   when a leg needs it), completing what I-C741 item 1 left to the corpus legs.
5. **Walls: QPD legs run solo-confirm** -- every wall is re-run alone via I-21 under `box-lane --exclusive` before it counts.

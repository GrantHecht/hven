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

# DECLARATION-QPD-EXEC: the execution successor of DECLARATION-QPD (mechanics only)

> **Status: DRAFT for settler review, 2026-12-03. Not frozen; governs nothing yet.** It is frozen by one settler commit
> that sets this line to FROZEN, after which the steps of X-19 run in order. No G6 or corpus-leg row exists, and none may
> be produced under this file before that commit.
>
> **What it is.** The narrow execution successor that D-3 (DECL:348-350) and the status block (DECL:6-8) require for any
> change to how a frozen spec is carried out. It incorporates `DECLARATION-QPD.md` (DECL; frozen at stage 1, 496022437),
> `PREFREEZE-GATES-r4.md` (r4) and `INTERPRETATIONS-QPD.md` (INT) **by reference**: everything there stands except the
> mechanics this file replaces, section by section. Each section names the audit gap it closes (G-n, the audit of
> 2026-12-03, ruled by the settler the same day) and the DECL / r4 / INT lines it amends.
>
> **What it may not do (binding on every section).** No bar, threshold, α, population, member set, K rule, arm, premise
> outcome or decision row changes. Where a mechanic would move one of those, the part is written as **PENDING RULING**
> (X-21), not drafted. A section that only re-states how the kit carries out a frozen rule says so.
>
> **Results that stand** (their kit records are re-recorded under the new config hash only, X-8; no row is re-taken):
> L-BUILD (L-F1, L-F3), L-MUT, L-LEAN, L-SEAM, G1-B, and P18 on the i19 lane (`legs/PREMISES-RESOLVED.txt`).

## X-0 Terms

- **KIT** = the read-only export `$HVB_DATA/kits/kit-p5-qpd-f5a8437` (hven-bench f5a8437, KIT-TREE d9b02673; INT I-REPIN-P5),
  run with the pinned interpreter (INSTRUMENTS.txt INTERPRETER PIN), `TMPDIR=$HVB_DATA/tmp/<leg>`.
- **The edit** = the one batched `round.toml` change committed with this file (X-20). config_sha256 before
  `0294e434…`, after `0b5bc806…` (full values in X-20).
- **Kit leg** = a `[[leg]]` of round.toml that the kit runs (`hvb run`). **Declared leg** = a D-7 leg (DECL:888-909).
- **Owed** = an instrument this file specifies that does not yet exist; it is committed and rehearsed before its leg's
  first row (D-3 stage 2, DECL:335-342), never in this task (X-12).

## X-1 P18 on the corpus lane: two kit observations (G-1)

Amends D-5 P18 (DECL:413), the P18 row of D-5.1 (DECL:430), I-21 (DECL:836-841) for kit legs; supersedes the
`P18-corpus UNRESOLVED` line of `legs/PREMISES-RESOLVED.txt`.

The D-5.1 observation (a short-wall re-run AND a normal-wall re-run of one walled cell) cannot be produced on the kit:
the kit re-runs a co-run wall alone only at the leg's planned wall (KIT `hvb/run/leg.py:841-843`, the `pool/wall ->
P_EXCL` transition; the re-run's cap is `planned.budget_wall_s`, `leg.py:672-673`, which the planner sets from the
corpus's `wall_cap_s`, `hvb/run/plan.py:285`). P18 on the corpus lane is resolved instead by two observations:
1. **Reproduced wall (observed).** A separate UNGOVERNED round (`legs/p18c/round.toml`, round id `2026-12-qpd-p18c`, QB's
   corpus-lane build, one health cell known to need more than 1 s, `wall_cap_s = 1`, co-run) is run once. Resolved iff the
   kit loader reads its leg rc 0 and the journal shows, for that uid, a co-run attempt with verdict `wall` and flag
   `corun-ended-on-wall`, then one exclusive attempt (hold `box_lane = all`) with verdict `wall` as the final record
   (cache class `wall-confirmed`), and nothing else. Its rows are ungoverned, so a governed lookup never hits them (KIT
   `hvb/store/cache.py` module docstring, "A GOVERNED lookup accepts only GOVERNED sources").
2. **Replacing row (structural).** The exclusive re-run that reaches a status is written by the same writer and journal as
   every other attempt (`run_cell` -> journal `Attempt`, `leg.py:672-680`), it is the uid's final record (`_transition`,
   `leg.py:836-850`), and a stale or partial store is never extended (`leg.py:375-392`, `RESUME-MISMATCH`). The kit
   rehearsal's wall-replacement fault cases (the `hvb rehearse` record re-run in X-8; their fault ids are cited in
   PREMISES-RESOLVED) are the fail-closed evidence. Because the re-run cap IS the leg's planned (normal) wall, the
   D-5.1 "normal-wall re-run" and the kit's re-run are the same run.

PREMISES-RESOLVED gains `P18-corpus RESOLVED (kit)` citing (1)'s store path, its loader record and (2)'s fault ids. Until
then: STOP for every corpus leg and G6 (unchanged, DECL:413).

## X-2 Walls under kit semantics; the D-8 budget (G-2)

Amends D-8 (DECL:911-924), R-WALL (DECL:663-672), I-21 for kit legs (DECL:836-841), STOP 9 (DECL:1309), INT I-WALL.

- **Kit semantics govern** (ruling). Every co-run wall of every arm is re-run alone under `box-lane --exclusive` at the
  leg's planned wall, including a cell that walls in both arms of a comparison (D-8 would list that pair NOT-REACHED
  without a re-run). This is stricter evidence: every wall that counts is solo-confirmed. R-WALL's classes are then read
  on the final records: both final records walls = NOT-REACHED; one = ONE-WALL reproduced alone (DEVIATION, class F for the
  walling arm); a re-run that reaches a status replaces the co-run attempt. The `ONE-WALL, no re-run record` DIFF of
  R-WALL cannot arise on a completed kit leg; I-21 (`legs/wall_rerun.sh`) stays the re-run instrument for runcells2 legs
  only (G1-B, the I-25 legs).
- **Budget reader (owed, `legs/journal_read.py budget`).** From the journals of the kit legs it counts, per (arm,
  declared leg), the exclusive attempts that follow a `corun-ended-on-wall` flag. Kit leg -> declared leg: ER, ERN, ERT,
  ERP -> E-R; EA, EAN, EAT, PILOT -> E-A(arm); G6 -> G6; NUL, STAB -> STAB(arm); COMP-* -> COMP(arm); N0-* -> E-A(arm)
  (their cells are cache hits of EA, X-10); H5 -> health (no budget). Every such re-run counts, **both-arm walls included**
  (ruling C748-3). More than 60 for any (arm, declared leg) is STOP 9.
  Planned exclusive-tier cells (NLP-46 solo problems, PILOT-62) are not re-runs and are not counted.
- **Co-run errors (ruling C748-4).** The kit re-runs a co-run `error` attempt (threw=1, non-zero exit, no fields) alone
  (`hvb/store/journal.py:150`). A co-run error REPLACED by a reached solo attempt is **not** a STOP: under CLAUDE.md §7 a
  deviation seen under a co-run is a candidate until reproduced alone. A solo-REPRODUCED error stays R-ERR rc 1 (DECL:647-662),
  a STOP (D-12 rule 1). `legs/journal_read.py budget` lists every replaced co-run error (leg, arm, uid, both attempts'
  verdicts and exit codes), and RESULTS discloses the list.

## X-3 G6's input view for power.py (G-3)

Amends r4-3 items 1, 3, 4 (r4:76-104) and I-18 (DECL:458, 821).

power.py (blob 335aa1d6, unedited) reads `i19_run.load_arm_data(store, "R@x<seed>", …)` from the harness checkout given as
its first argument. The G6 rows now live in the kit store, so:
- **`legs/g6_run.sh` (owed)** writes a LEGACY-LAYOUT DERIVED VIEW: for each corpus and seed, `<view>/<corpus>/R@x<seed>/`
  results and counters files in the harness `run_serial` layout, generated from the kit's FINAL records of leg G6 (after
  solo-confirm), each derived file's sha256 recorded. The view replaces r4-3 item 1's symlinked view and item 3's
  "derived copies with the mapped rows substituted": the final kit record already is the replacing or reproduced row.
- **power.py's harness argument is the corpus harness checkout at e80654847** (D-2.3). Its `load_arm_data` maps a
  `dnf_wall` row without counters to `ended=False`, i.e. class F (`tu/i19_run.py:577-592` at e80654847), which is r4-3
  item 3's rule. The i19 checkout (56fa03f) is refused: there the same row raises `Stop` (no wall branch).
- **`legs/g6_input_check.py` (owed)** runs before power.py: (i) the kit loader reads leg G6 rc 0 (it carries D-6.1's file,
  schema, count, error and wall rules for kit rows); (ii) a ROW-FOR-ROW CROSS-CHECK: every final kit row of G6 maps to
  exactly one view row and back, and every column of the view row equals the kit row's byte for byte (rc 2 `VIEW` on a
  missing, extra or differing row); (iii) the NLP5 `.row` checks of r4-3 item 4 (X-4); (iv) `stabe-cells-r4.txt` as
  r4-3 item 4. rc ≠ 0 is a STOP.
- Both are rehearsed before any G6 row: D-13 cases 9, 21, 23, 37, 46 (G's cells) plus three view faults (a dropped row, a
  counter changed in the view, an extra row: each rc 2 `VIEW`).

## X-4 NLP5 (G-4; ruling C748-1)

Amends r4-3 items 1, 4 (r4:76-104), F3 (INT, "pdiv NLP5 cells"), D-4 (DECL:363, 370-371).

**The ruling as given:** G6's NLP5 exactly as frozen (I-25 on the i19 lane, 300 s wall, real `.row` files into power.py,
a G6 table in `runcells_qpd.sh`); in STAB all arms including QB run NLP5 on the corpus lane gated by LANE-NLP5; QB's STAB
NLP5 rows are disclosed as not being its G6 rows.

**Finding that blocked "on the i19 lane" (2026-12-03, `legs/spike-g13/labelcheck.log`).** The frozen NLP5 task file
`tools/tasks_nlp5_x.tsv` (blob a2508b8b) labels every task `…+ens_member=x<s>+x0_perturb_rel=3.552713678800501e-15+
x0_perturb_seed=<s>`, budget_facts 250000. The i19 lane (lanes tree 2282ece2b, QB build 41e9bd90f0a03ecf) refuses that
label: `--dump-options-only` exits 2, "'ens_member' is not an overridable hven-sqp key". The corpus lane (4319ab15, build
3eabb21723212e26) accepts it (rc 0). The ensemble keys exist only in the corpus lanes tree
(`legs/spike-g13/lanes-2282ece2b-to-4319ab15.diff`). The frozen text itself says "R's ens lane" (PREFREEZE-GATES G6.1,
`tools/runcells2.py` with the census labels plus the ens keys). The same refusal hits LANE-NLP5's runcells2 side H5R as
F3 declares it ("runcells2 on the declared i19 lane", member x101) and F3's fallback (an i19 artifact leg).

**Ruled (C748-1, option (a)).**
- **G6's NLP5** (205 tasks, `tools/tasks_nlp5_x.tsv` unchanged) runs through I-25 on **QB's corpus-lane build 3eabb21723212e26**
  (kit `BINARIES.json` QB; lane sha256 0fd3d30d…), which is the frozen G6.1 "R's ens lane" via runcells2. The edit removes
  `qpd-stabe-nlp@1` from the kit leg G6, so G6's kit cells are the 714 TRAIN/CAP cells × 41 = 29,274, and the 205 NLP5
  rows reach power.py as real `.row` files (owed: a G6 table in `runcells_qpd.sh` -- run `g6`, binary record for the
  corpus-lane QB build, profile PROD-R, width 4, wall 300 s, budget_facts from the task file; walls re-run alone by I-21).
- **H5R** (the runcells2 side of the kit condition LANE-NLP5) runs through I-25 on the same corpus-lane build at x101. The kit
  condition is thereby runnable; it now checks the runcells2 path against the kit runner on one binary (round.toml's
  condition text is unchanged).
- **F3's i19 fallback is withdrawn** (it could not run: same refusal).
- **LANE-NLP5 as declared (F3: i19 lane at x101) is unrunnable and is REPLACED (disclosed)** by an UNPERTURBED identity check:
  the five NLP5 cells at H0 (their census labels, no `ens_member` / `x0_perturb_*` keys, budget_facts 250000, wall 300 s) run
  through I-25 (profile PROD-R) on BOTH QB lane builds, i19 41e9bd90f0a03ecf and corpus 3eabb21723212e26, before G6. Compared
  by the qpdcore `.row` rules (R-ERR, R-WALL first; every key exact except `hven_pin_sha`, which is equal by construction, and
  measure keys by R-MEASURE). Any disagreement, a wall reproduced on one side only, or an rc ≠ 0 is a **STOP** (owed:
  `legs/nlp5_lane_check.py` + the `runcells_qpd.sh` table, recorded as precondition `NLP5-LANE`). What it shows: the two
  lanes agree on these five problems where both can run them; it does not test the perturbed members, which only the corpus
  lane can run.
- STAB, NUL (QB and QBN) and the complement keep NLP5 on the corpus lane, run only after LANE-NLP5 and NLP5-LANE are rc 0
  (X-19). Disclosures: QB's STAB/NUL NLP5 rows are kit rows, not its G6 `.row` rows; LANE-NLP5's replacement as above.

## X-5 P14: a kit branch (G-5)

Amends D-5 P14 (DECL:410), its D-5.1 row (DECL:429), R-PROTO for store files (DECL:524-546), D-11 row 1 (DECL:1290).

P14 is resolved as **branch (k)**: the kit writes every store file's provenance block itself, including
`# mkl.num_threads: 1` and `# run.mode` (KIT `hvb/guard/provenance.py:70-73`), from the child environment the kit builds
(`hvb/run/lane.py`, pinned by the cache's `cell_protocol` sha256). The threads header is INSTRUMENT-CHECKED by the kit
loader (`PROTO-THREADS`, step S7, `hvb/store/load.py:440-441`). Width, pinning and hold are INSTRUMENT-CHECKED at the
loader's step S7 from the journal's slice records (`hvb/guard/protocol.py:73-99`: `PROTO-WIDTH` against `[run] corun_width = 4`, `PROTO-HOLD` box_lane 0|1 for co-run
and `all` with both lane locks for exclusive, `PROTO-COREMAP` cpus inside the hold affinity and in TOPOLOGY.txt,
`PROTO-SMT` no two cpus on one physical core). Branches (a) and (b) are not run for kit legs; runcells2 legs keep R-PROTO
on `RUN.prov` (unchanged). PREMISES-RESOLVED gains `P14 RESOLVED branch (k)` citing these lines and the first kit leg's
loader record.

## X-6 Mode: MODE.json is the k-mapping (G-6); P4 and P13

Amends P4 (DECL:400), P13 (DECL:409), their D-5.1 rows (DECL:427-428), R-MODE (DECL:590-642), I-2's list
(DECL:696-698), I-3 `optkeys` (DECL:703-706), D-13 pre-flight (DECL:1334-1337), D-14 step 9b (DECL:1706-1707).

- **The k-mapping is the kit's mode table.** `hvb mode round.toml` produces `MODE/` (MODE.json, dumps, COLUMNS) by dump-only
  runs of every (arm, lane, label, budget_facts) the legs plan, binds each arm's dump to the baseline's plus exactly its
  declared options (`MODE-BIND`, KIT `hvb/guard/mode.py:98-126`) and each arm's counters columns to the baseline's plus
  exactly its declared extras (`MODE-COLUMNS`, `mode.py:161`). MODE.json's sha256 (and the MODE manifest's) is committed
  as `legs/MODE.sha256` before any corpus-leg row; it **replaces OPTIONS-KEYS.txt, OPTIONS-DIGESTS.txt and optdumps/** in
  I-2's list. Per row, the kit loader refuses a row whose `options_digest` differs from the table's or whose dump is
  absent, does not hash to it, or differs from the table's text (`MODE-DIGEST`, `MODE-DUMP`, step S13,
  `hvb/store/load.py:876-891`).
- **Key unit.** The kit keys a dump by (arm, lane, label, budget_facts); DECL keys it by (problem_set, problem,
  options_label). The label carries every override and member key, so the two agree whenever a dump does not depend on the
  problem; if one ever did, S13 refuses the row (fail-closed), so the coarser key can never accept a wrong dump.
- **Independence (owed, `legs/mode_ea_check.py`).** For every MODE entry of a QPD arm, the dump text equals E_A(k) built
  from QB's dump of the same (lane, label, budget_facts) by DECL:603-611 (five lines after `qp.hessian_known_convex`, the
  arm's options `true`), byte for byte; every QB and QBN dump carries no `qp.degeneracy_*` line. rc 2 `MODE` otherwise.
  Because MODE enumerates every label every leg runs, this covers all seven configuration classes of D-5.1 P13 at once.
- **P13** resolves as branch (a) iff `mode_ea_check.py` is rc 0 (branch (b) and "unresolved" stay STOPs). **P4** resolves
  iff, for each QPD arm, `MODE/COLUMNS` differs from QB's by exactly the 14 `qpd.<f>` names (printed by the same check).
  Both lines go into PREMISES-RESOLVED with the MODE sha256.

## X-7 FREEZE.json (G-7)

Amends D-3 (DECL:320-350) and D-14's order (DECL:1696-1722). `FREEZE.json` (the kit's frozen-round record; `hvb/guard/self.py`
FreezeInfo, refused on any later round-file change: `FREEZE-CONFIG`) is written right after this file is frozen, the edit
is in, the six records are re-recorded (X-8) and MODE is committed (X-6), and **before G6**. From then on a non-baseline
cache hit measured at or before the freeze is refused (KIT cache docstring), which is the kit form of "freeze files before
any QPD-arm row" (DECL:898).

## X-8 One edit; re-record; re-rehearse (G-8)

Amends D-3 stage 2 (DECL:335-346) and INT I-REPIN-P5. Exactly one batched round.toml edit (X-20). After review: the six
existing precondition records (L-F1, L-F3, L-MUT, L-LEAN, L-SEAM, G1-B) are re-recorded with `hvb precondition record`
from their KEPT source JSON (`$HVB_DATA/stores/2026-12-qpd/preconditions/*.source.json`, unchanged bytes) because `hvb
decide` validates a record by config_sha256; then `hvb rehearse` is re-run on the edited round (record committed). No
instrument is re-run and no row is re-taken.

## X-9 Kit-leg instrument identity (G-9)

Amends D-3 stage 2 items 1-4 (DECL:336-342), I-2 (DECL:687-699), INT F2. A kit leg's instrument identity is the triple
(round.toml config_sha256, KIT-TREE, the committed `hvb rehearse` record of that config). `legs/preflight_leg.sh` gains ONE
generic kit-leg table (owed): for any kit leg it checks the triple against INSTRUMENTS.txt, the leg's BINARIES entries
(kit BINARIES.json, lane sha256 re-hashed), the harness/lanes tree, decoded instances, I-26 over the leg's names,
PREMISES-RESOLVED for the leg's premises, and the MODE sha256 (X-6) for a corpus leg.

## X-10 E-R as QB-only legs, run first (G-10)

Amends D-7's E-R and E-A rows (DECL:898, 902), D-14 steps 9-10 (DECL:1705-1708), D-4 (DECL:370-371), INT F4.
- The edit adds kit legs **ER** (TRAIN/CAP, members 0, x1..x5), **ERN** (NLP-46, 0, x1, x2), **ERT** (@t, t1..t5), **ERP**
  (PILOT-62), all `arms = ["QB"]`, and **CERT-QB** (certificates of ER, ERN, ERP). They run before any QPD-arm leg.
  V2-QB reads CERT-QB; CERT covers the six QPD arms only. **A false certificate on any QB row is a STOP** (DECL:898,
  STOP 7): `hvb read` of V2-QB on CERT-QB is taken right after CERT-QB and before the first QPD-arm cell, and a false
  verdict halts the round there (V2-QB is also a PRE member at decide). `baseline_false = "STOP"` is declarative only: the
  kit declares the field (`hvb/config/model.py:147`) and enforces nothing from it, so the read and the order carry the STOP.
- EA, EAN, EAT, PILOT keep QB in their arms; those QB cells are governed cache hits of ER*. QB's TRAIN/CAP cells in NUL,
  STAB and COMP (x101..x100+K) are governed cache hits of G6 (D-4: "QB's evaluation rows are its G6 rows").
  `legs/journal_read.py cache` (owed) asserts, per leg, that every planned QB cell of those legs is a governed hit with a
  journalled source in the named leg; a miss is rc 2 `QB-NOT-CACHED`, a STOP before any reading (it would mean a second QB
  measurement of a cell). Before G6 it also compares the cache-key cell documents of STAB/NUL/COMP's QB cells with G6's
  from the planner alone (no rows), so a key mismatch is found before any row.

## X-11 origin/m8 moved (G-11)

Amends D-2.1 (DECL:66-77), D-2.5 (DECL:266-275), STOP 13 (DECL:1315-1317). Record, read 2026-12-03:
- b10ecc8f6 (pushed 2026-12-03T06:03-05:00; CLAUDE.md §7 text only) — after the pin event (e54948c20, 2026-12-02T19:33-05:00),
  before the first row. Read literally that is STOP 13; the settler ruled QB stays (G-11).
- b9b6fffc8 (pushed 2026-12-03T16:21-05:00; CLAUDE.md §6 text only) — after G1-B's first row (19:17Z): D-2.5 governs it.
  origin/m8 = b9b6fffc8 at this writing; `git diff --stat f02e11035 origin/m8` = CLAUDE.md only.
**QB stays f02e11035. I-27 (`legs/base_move_identity.sh`) is mandatory for all seven arms at landing** (D-2.5 case 2),
against the m8 head of that day. Disclosed in RESULTS.

## X-12 Owed round-local instruments (G-12; plus G-2, G-6, G-14)

Not built here. Each is committed, listed in INSTRUMENTS.txt with its leg set and rehearsed before its leg's first row:

| instrument | leg(s) | before |
|---|---|---|
| `legs/n_cap.py` (I-4 (a), (b), (d)) | N-CAP | N-CAP |
| `legs/reach_read.py` + `legs/reach/qpd-reach-diag-r2.patch` + `legs/reach/SITES.txt` (I-8) | N-CAP, N-R | the reach diag builds |
| `legs/endpoint.py` + committed pdiv `cmp.py`, `qpflip.py`, `harm.py` (I-13; scratch sha256 a72f5291…, 39b03178…, bdda1d57…, `pdiv/.scratch/tools/`, read 2026-12-03) | EP | EP |
| `legs/vqp_qpd.py` + grid `legs/grid/qp_dump_grid.cpp` (I-14) | Q | Q |
| `legs/g6_run.sh`, `legs/g6_input_check.py` (X-3), `legs/stabe_r4.py` (I-18) | G6 | G6 |
| `legs/gen_s1.py` (I-16) | GEN | — (GEN STOPPED, X-15) |
| `legs/ci_check.py` (I-17), `legs/land_check.py` (I-20), `legs/base_move_identity.sh` (I-27) | CI, LAND | LAND |
| diag builds: `Q0+reach-r2`, `QP+reach-r2` (corpus lane, X-13), `QP+pdiv6`, `QmA..QmD+pdiv6` (i19 lane) | N-CAP, N-R, EP | each diag's first row |
| `legs/journal_read.py` (`budget` X-2 incl. replaced co-run errors, `cache` X-10) | every kit leg | the first kit leg (ER) |
| `legs/nlp5_lane_check.py` (NLP5-LANE, X-4) | G6 gate | G6 |
| canonical QP i19-lane build (`l_build.sh i19-declare` QP; X-13) | N-R | N-R |
| `legs/mode_ea_check.py` (X-6) | every corpus leg | FREEZE.json |
| `legs/srank_xcheck.py` (X-14) | STAB, NUL, COMP, EA | the first `hvb read` of a signed-rank condition |
| `runcells_qpd.sh` G6/H5R/NLP5-LANE/reach/endpoint tables; `preflight_leg.sh` kit-leg table (X-9) | G6, H5R, NLP5-LANE, N-CAP, N-R, EP | each leg |

## X-13 Which lane each reach-r2 binary uses for corpus cells (G-13)

Amends D-2.4 (DECL:149-181), the D-2.5 target table (DECL:304-308). **Spike result** (`legs/spike-g13/SPIKE-G13.txt`):
QB built on the i19 lanes tree (2282ece2b) and on the corpus lanes tree (4319ab15) prints the SAME `.row` key set in the
same order (326 keys, key-list sha256 e7b9abfe…); on ACOPP30__default__H0 the four `.row` files (each binary, each harness
checkout as cwd) are byte-identical (sha256 29680952…) and equal to the committed G1-B preflight health row. The lanes diff
adds only harness-owned ensemble keys, RST-B overrides and `--print-x0`; no row writer changes. Frozen:
- `Q0+reach-r2` and `QP+reach-r2` are built on the **corpus lanes tree 4319ab15** (the tree of the canonical rows they are
  compared against), each with one `diag` record, and run on corpus cells through I-25 (`.row` form, profile `REACH-ON`).
- `legs/ROW-MAP.txt` is derived from ONE health cell, ACOPP30__default__H0, run both ways on QB's corpus-lane build (I-25
  `.row` and the kit row); the spike shows the i19 lane's key list is the same, so the map does not depend on the lane.
- The `pdiv6` binaries stay on the i19 lane (G1-B done; EP), as D-2.3 states.
- **N-R's 26 pdiv cells (ruling C748-2, option (a)).** The corpus-lane `QP+reach-r2` build also runs the 26 pdiv cells × {H0,
  P, X1, X2} (profiles `REACH-ON`, `REACH-ON-SEED-n`, `REACH-SEEDONLY-n`; the corpus lane accepts every i19 label, the lanes
  diff being additive), and its pdiv reproduction control is the D-2.4 pdiv form against QP's canonical i19 rows (H0, P) and
  the seed-only runs (X1, X2). The control itself detects any cross-lane difference: a failing control is VOID (rc 2), never
  silent; the spike (one cell, byte-identical across lanes) is the reason to expect it to pass, not a substitute for it.
  D-2.4's closed id list is unchanged (one `QP+reach-r2` record). This needs a canonical QP i19-lane build (`l_build.sh
  i19-declare` for QP; owed).

## X-14 Signed-rank cross-check (G-14)

Amends I-12 (DECL:784-791) for kit readers. Every G-STAB / NULL / J1 / G-STAB-1 p-value the kit's `signed_rank` reader
prints (exact ranks as `Fraction`) is recomputed by `legs/srank_xcheck.py` (owed) with power.py's routine (blob 335aa1d6,
floats) on the SAME d_n vector: the per-name values the kit reader reports, or, where it does not print them, d_n recomputed
from the same final rows by DECL:785-789 (then D_n is cross-checked too). Agreement: the same names, the same zero-drop set,
the same n, |Δp| ≤ 1e-12, and the same side of the condition's α. Any disagreement is rc 1 `SRANK-XCHECK`, a STOP (D-12
rule 1).

## X-15 GEN (G-15)

Amends P15/P16 (DECL:411-412), I-16 (DECL:810-816), D-2.5's target table row (DECL:307). The declared generator path
(`qpd-amend/.scratch/n/scratch_s1.cpp`) is gone (`qpd-amend/.scratch/n` absent, 2026-12-03). The surviving same-named file
`qp-polish-oob/.scratch/n/scratch_s1.cpp` (6,053 bytes, sha256 1bc4e865…, mtime 2026-11-29T04:40-05:00) differs from the
declared generator: its own header calls it a copy of `scratch_seam.cpp` "run on m8's walk"; its variants are the two
working-set algebras with default options only (no QB/Q0/QP option variants, I-16's six), and it prints a solve count but no
per-variant kOptimal / kNumericalError / kIterationLimit / zero-motion-cap tallies. **GEN is STOPPED** (P15's "if false":
reported leg, no decision depends on it). The file is not committed and is never presented as the original. I-27's target
list drops the generator row accordingly.

## X-16 LAND and CI through a post-decision round file (G-16)

Amends I-20 (DECL:824-835), I-17 (DECL:817-820), D-7's LAND and CI rows (DECL:908-909), D-14 steps 20-21. LAND and CI are
not in round.toml (they are never decide inputs, `post_selection = []`). After a `SHIP-*` token only, a separate
post-decision round file `land/round.toml` is written, naming the shipping arm and the landing head per D-2.5, with one
ensemble leg of the landing head's member-0 rows on the four corpora (solo-confirm walls, X-2) and the I-20 identity reading
against the shipping arm's member-0 rows; I-27 and CI run as declared. Declared now, written then; no row of it exists before
the token.

## X-17 The D-14 QB pilot (G-17)

Amends D-14 (DECL:1741-1742). The 2-member QB pilot (x101, x102) is a separate UNGOVERNED round (`pilot/round.toml`). Its
rows cannot seed the governed cache (ungoverned sources never satisfy a governed lookup) and are never read by a leg; its
only output is the lane-hour estimate.

## X-18 P4 before any leg (G-18)

Amends P4's "before ANY leg's stage-2 commit" (DECL:400) and D-5.1 (DECL:419-423). Recorded: P4 was not resolved before the
stage-2 commits of L-BUILD, L-MUT, L-LEAN, L-SEAM and G1-B. None of those legs reads a `counters-hven-sqp` column of a QPD
arm (G1-B reads QB `.row` files only), so no data is affected. P4 is resolved by X-6 before FREEZE.json.

## X-19 Order (replaces D-14 steps 5-17 for what remains; DECL:1700-1717)

1. Freeze this file (settler). 2. Re-record the six records; re-run `hvb rehearse` (X-8). 3. `hvb mode`; commit
MODE.sha256; `mode_ea_check.py` rc 0; P4 and P13 into PREMISES-RESOLVED (X-6). 4. P18-corpus observations (X-1); P14 (k)
(X-5). 5. FREEZE.json (X-7). 6. Owed G6 instruments, NLP5-LANE rc 0, H5 + H5R + LANE-NLP5 rc 0 (X-4), G6 (kit
TRAIN/CAP + I-25 NLP5 on the corpus-lane build), `gate-QPD/G6.md`, `hvb bind K`. 7. ER, ERN, ERT, ERP, CERT-QB; `hvb read` V2-QB (false =
STOP, X-10). 8. EA, EAN, EAT, PILOT, CERT (QPD arms). 9. N-CAP (owed instruments, reach diag builds), N0/N1. 10. N-R. 11. Q. 12. NUL, STAB. 13. COMP-QP. 14. EP.
15. Readers, `srank_xcheck.py`, decide. 16. After `SHIP-*`: X-16. The D-14 pilot (X-17) may run any time before G6.

## X-20 The round.toml edit (committed with this file)

One batched edit (diff in the same commit): header block naming this file; legs ER, ERN, ERT, ERP, CERT-QB added before EA;
CERT's arms = the six QPD arms; G6's corpora drop `qpd-stabe-nlp@1`; V2-QB reads CERT-QB. Nothing else moves: arms,
corpora, members, preconditions, every condition's test and parameters, the decision table and the FWER block are
byte-identical. `hvb check` rc 0 (`legs/interp/hvb-check-exec.log`; decision: 21 inputs, 11 rows, FWER bound 0.05,
unchanged) and `hvb render` regenerated `round-render.md`, both from KIT with the pinned interpreter.
- before: config_sha256 `0294e4347a2cfec3e900cb50b9438ead84599d772a3d86815071adb3c1742921`, raw `e945bf44c509d9299f73a75795b372298f1070cbec0c8f6bcfc0ec279a24e5d1`
- after: config_sha256 `0b5bc806bc45ddaa19d160ed149570ee698a83cd1ef053a76b64fadccaa2aa1d`, raw `821b579a83060b3a283787ce5387c1f3ffae9934af19179dd7ed6d5507abe5ff`

## X-21 Settler rulings applied (ledger C748, 2026-12-03)

1. **NLP5 lane: option (a)** (X-4). G6's NLP5 and H5R run through I-25 on QB's corpus-lane build 3eabb217 (frozen G6.1 "R's
   ens lane"; the i19 lane rejects the frozen labels, `legs/spike-g13/labelcheck.log`). F3's i19 fallback withdrawn. LANE-NLP5
   as declared (i19 at x101) is unrunnable; replaced, and disclosed, by the unperturbed H0 identity check NLP5-LANE of the five
   NLP5 cells on both lane builds, before G6; any disagreement is a STOP.
2. **N-R pdiv cells: option (a)** (X-13). The corpus-lane `QP+reach-r2` runs them, controlled against QP's i19 rows; a
   cross-lane difference fails the control (VOID), never silently. D-2.4's id list unchanged.
3. **D-8 budget** (X-2): re-runs of both-arm walls count toward the 60.
4. **Co-run errors** (X-2): a co-run error replaced by a solo success is not a STOP (CLAUDE.md §7); a solo-reproduced error
   stays R-ERR rc 1, a STOP. `journal_read.py` lists every replaced error; RESULTS discloses them.

No item is open. The status stays DRAFT pending review.

# DECLARATION-QPD-EXEC: the execution successor of DECLARATION-QPD (part I substantive amendments, part II mechanics)

> **Status: FROZEN r3, 2026-12-03 -- frozen by settler ruling C753 at f1946d6ab + this commit (r3 = r2 + the rulings C752 on the Codex re-review of r2).** It is frozen by one settler commit
> that sets this line to FROZEN, after which the steps of M-17 run in order. No row of any leg governed by this file exists,
> and none may be produced under it before that commit.
>
> **What it is.** The successor that D-3 requires when a spec cannot be carried out as written (DECL:348-350: "If an
> instrument cannot be built to its spec, or a spec turns out wrong, that leg is STOPPED. The only way past is a successor
> declaration, frozen the same way") and that the status block names (DECL:8-9). It incorporates `DECLARATION-QPD.md`
> (DECL; frozen at stage 1, 496022437), `PREFREEZE-GATES-r4.md` (r4) and `INTERPRETATIONS-QPD.md` (INT) **by reference**:
> everything there stands except what part I amends and what part II carries out on the kit, each section citing the lines
> it touches.
>
> **It is not "mechanics only."** r1 of this file claimed that; the Codex review of r1 (2026-12-03) showed the claim false
> for several sections, and the settler ruled that those sections be named as amendments. **Part I** lists every
> SUBSTANTIVE amendment, meaning a change to a premise outcome, a STOP condition or its timing, a population's row source,
> the content of a pass condition, or a frozen order. Each one gives the frozen text (file:line), the new text, why it is
> needed, and why it is blind to data. **Part II** is mechanics: how the kit carries out a frozen rule, with the rule itself
> unchanged.
>
> **Binding on both parts.** No bar, threshold, α, K rule, arm, member set, decision row or FWER term changes. The decision
> block of `round.toml` is byte-identical to bc21c4052 (M-18).
>
> **Blindness.** No decision-relevant ROW exists. The rows taken so far are: G1-B's 208 pdiv rows (QB's diagnostic and
> control rows, i19 lane), the P18 i19 health rows, the stage-2 pre-flight health rows, and the G-13 spike's four
> ACOPP30__default__H0 rows. None of them is a row of a population that a bar or a decision input reads (E-R, E-A, G6,
> STAB, COMP, N-CAP, N0/N1, N-R, EP, Q). Six decision inputs already have results: the preconditions L-F1, L-F3, L-MUT,
> L-LEAN, L-SEAM and G1-B, all passed. No amendment below changes their rules, their readings, or how decide treats them.
> Every amendment was written from code, configuration and those health and calibration facts alone.
>
> **Results that stand:** L-BUILD (L-F1, L-F3), L-MUT, L-LEAN, L-SEAM and G1-B. Their kit records are re-recorded in the
> fresh store from their kept source JSON (M-1, M-8); no instrument is re-run and no row is re-taken. Also P18 on the i19
> lane (`legs/PREMISES-RESOLVED.txt`).

## Terms

- **KIT** = the read-only export `$HVB_DATA/kits/kit-p5-qpd-f5a8437` (hven-bench f5a8437, KIT-TREE d9b02673; INT
  I-REPIN-P5, INT:83), run with the pinned interpreter (INSTRUMENTS.txt INTERPRETER PIN), `TMPDIR=$HVB_DATA/tmp/<leg>`. Kit
  citations are paths under `hvb/` in the export.
- **The store** = `$HVB_DATA/stores/2026-12-qpd-x`, the fresh store of round id `2026-12-qpd-x` (M-1).
- **The edit** = the one batched `round.toml` change relative to bc21c4052, committed with this file (M-18).
- **Kit leg** = a `[[leg]]` of round.toml that the kit runs (`hvb run`). **Declared leg** = a row of D-7's table (DECL:890-909).
- **Planned-tier outcome** of a kit uid (M-2; ruling C752-N1) = `wall` iff its journal record sequence holds an Attempt with
  `phase = "pool"` and verdict `wall` (the POOL-phase wall transition, `store/journal.py:149`), or (exclusive-tier cell) its
  one exclusive attempt has verdict `wall`; otherwise `reached`. A **solo-phase** wall (pool error, then a solo attempt that
  walls, `store/journal.py:150`, `:153`) is NOT a co-run wall, although it carries the same flag `corun-ended-on-wall`: the
  flag alone does not separate the two, the Attempt's `phase` field (`store/journal.py:64`) does (A-7, M-2).
- **Owed** = an instrument this file specifies that does not yet exist. It is committed, listed in INSTRUMENTS.txt and
  rehearsed before its leg's first row (D-3 stage 2, DECL:335-342), never in this task (M-14).

---

# Part I -- Substantive amendments

## A-1 A move of origin/m8 that touches no source does not re-pin (review B5)

**Frozen text.**
- DECL:55-61 (D-2.1): "QB := origin/m8 at the arm-pin event ... If origin/m8 has moved past f02e11035 before the pin event:
  QPD rebases onto the new head first. It re-runs F1, F2, F3, the seam identity and the Lean build there ... QB is then
  that head."
- DECL:1315-1317 (STOP 13): "origin/m8 moving between the pin event and the first row without D-2.1's re-pin."

**New text.** A move of origin/m8 whose diff against QB (`git diff --stat f02e11035 <new head>`) touches no path under
`src/`, `include/`, `tests/`, `cmake/`, `bench/` or `dep/`, no file named `CMakeLists.txt`, and not `.gitmodules`
(a submodule pointer move changes binaries), needs no D-2.1 re-pin and is not STOP 13 (ruling C751-4; `scripts/` stays out). QB stays f02e11035. A move that touches any of those paths keeps the frozen rule. Whenever origin/m8 ≠ QB at
landing, **I-27 (`legs/base_move_identity.sh`) is mandatory for all seven arms** (D-2.5 case 2, DECL:272-275), against
the m8 head of that day, before LAND.

**Record (read 2026-12-03, `git diff --stat` of each commit against its parent).**
- b10ecc8f6 (parent f02e11035; committed 2026-12-03T06:03:51-05:00; "section 7 gains the conservative NOT-REACHED rule"):
  `CLAUDE.md | 1 +`, one file. This is after the pin event (e54948c20, 2026-12-02T19:33-05:00) and before the first row
  (G1-B, 2026-12-03 19:17Z), so under the frozen text it is STOP 13.
- b9b6fffc8 (parent b10ecc8f6; committed 2026-12-03T16:21:54-05:00; CLAUDE.md §6): `CLAUDE.md | 13 +++++++------`, one
  file. It is after G1-B's first row, so D-2.5 governs it.
- origin/m8 = b9b6fffc8; `git diff --stat f02e11035 origin/m8` = `CLAUDE.md | 14 ++++++++------`, one file. Re-verified
  2026-12-03 after C751-4 (`git diff --name-only f02e11035 origin/m8` = `CLAUDE.md`): no path of the extended list is touched.

**Why needed.** The frozen rule would re-pin QB to a head whose library, headers, tests and build files are byte-identical to
f02e11035, and re-run L-BUILD, L-SEAM, L-LEAN and G1-B on that head, for a CLAUDE.md text change. It would also leave the
round permanently exposed to STOP 13 from documentation-only pushes.

**Why blind.** The rule is a function of which paths a commit touches, read by `git diff --stat`. No measured value enters
it, and no decision-relevant row existed when it was written. I-27 at landing keeps the object-level proof (D-2.5)
mandatory, so the landing guarantee of D-2.1 (DECL:62-67) is unchanged. Disclosed in RESULTS.

## A-2 P4 was resolved late; it is resolved by `hvb mode` before any further leg (review B6)

**Frozen text.**
- DECL:400 (P4, "if false"): "RESOLVED by observation on the stage-2 health cells before ANY leg's stage-2 commit: the Q0
  health row carries exactly the 14 `qpd.<f>` columns. If not, or unresolved: STOP before any leg."
- DECL:419-423 (D-5.1) and DECL:427 (P4's observation: "The Q0 health cell's `counters-hven-sqp.csv` header, read against
  QB's"); DECL:1310 (STOP 10, "P4 refuted or unresolved (STOP before any leg)").

**Disclosed.** Stage-2 commits of five legs preceded P4's resolution, which is still UNRESOLVED in
`legs/PREMISES-RESOLVED.txt` at b4913c9d8:
- L-BUILD and L-MUT: ffd248901 (shims), 797461354 (INSTRUMENTS.txt), 2b6f145c3 (hvcheck re-pin);
- L-LEAN: d27ed10f5;
- L-SEAM: 91eea12fe, and its fix c19c9982f;
- G1-B: the series ending ba62a0e01.

**New text.**
- P4 is resolved in the store by `hvb mode`, before any further act of any leg (M-17 step 3).
- Observation: MODE.json's `columns` for lane `hven-sqp`, written from one probe solve per arm (M-6). P4 is resolved iff
  Q0's columns, and those of each QPD arm, are QB's columns plus exactly the 14 `qpd.<f>` names. The kit itself refuses any
  other result (`MODE-COLUMNS`, `guard/mode.py:154-161`), and `legs/mode_ea_check.py` prints the difference.
- Refuted or unresolved: STOP before any leg (unchanged).
- After P4, the six stage-2 precondition records are re-recorded in the store and re-committed (M-8). The five earlier legs
  are not re-run.

**Why needed.** The frozen order was not followed. Under the frozen text, the only remedy is a successor.

**Why blind.**
- P4's observation is a list of column names. It reads no outcome.
- The five legs that preceded it read no QPD-arm counters column. L-BUILD, L-MUT, L-LEAN and L-SEAM are build, test, proof
  and object-identity checks; G1-B reads QB `.row` files only. P4's truth therefore could not have changed any of their
  results.
- The observation's source moves from a Q0 health cell's header to the probe solve's side keys. Both print through the same
  lane, and the side keys are the counters columns (`guard/mode.py:153-161`).

## A-3 P18 on the corpus lane: what stands in for the replacing-row observation (review B8)

**Frozen text.**
- DECL:413 (P18; unresolved: "STOP for every corpus leg and G6").
- DECL:430 (D-5.1 P18). It requires a short-wall solo re-run "and again with the cell's normal wall", each read by I-3,
  with "the short-wall re-run as a reproduced wall and the normal-wall re-run as a replacing row".
- DECL:836-841 (I-21). On the corpus lane, `legs/PREMISES-RESOLVED.txt` records `P18-corpus UNRESOLVED`.

**Why the frozen observation cannot be taken.** The kit re-runs a co-run wall alone only under the leg's planned wall:
`run_cell(..., watchdog_s=planned.budget_wall_s)` (`run/leg.py:672-674`), with `budget_wall_s = float(corpus.wall_cap_s)`
(`run/plan.py:285`). A short-wall cell can never be re-run at the cell's normal wall.

**New text.** P18-corpus is RESOLVED iff all three hold, each recorded in PREMISES-RESOLVED with its evidence path:
- **(i) The i19 observation already made** (PREMISES-RESOLVED, line P18): LAKES__default__H0 walled co-run at 1 s, was
  REPRODUCED alone at 1 s, and REPLACED alone at 3600 s (CELL_END, status numerical_error). Both re-run rows passed
  R-SCHEMA, R-PIN, R-PROV and R-PROTO, and the co-run sub-run was byte-unchanged (`legs/p18/`). It shows that a replacing
  solo row is readable on the runcells2 path.
- **(ii) The kit rehearsal's wall-path fault cases**, re-run on the edited round (M-8). The record before this edit,
  `legs/rehearsal/hvb-rehearse-p5.json`, has 123 faults, all PASS. Its wall-path cases are `wall-one-arm`, `wall-both`,
  `wall-all` (`rehearse/faults.py:603-625`), `wall-shape` (`faults.py:1158`), `exclusive-without-wall`
  (`faults.py:849-859`), `one-wall-unconfirmed` (`rehearse/matrix.py:291`) and `rows-wall`. Of these,
  **`exclusive-without-wall` is the replacing path's guard**: an exclusive-phase final record that does not follow a co-run
  wall flag of the same uid is refused (S3, `JOURNAL-STATE`). So an exclusive final record is accepted only as the re-run of
  exactly one co-run wall.
- **(iii) A real reproduced wall on the corpus lane at 1 s.** The ungoverned round `legs/p18c/round.toml` (committed here;
  `hvb check --corpora-dir legs/p18c/corpora` rc 0, `legs/p18c/hvb-check.log`) runs LAKES default at member 0 on QB's corpus-lane build 3eabb217, co-run,
  with `wall_cap_s = 1.0`. It is resolved iff three things hold:
  - the kit loader reads leg P18C rc 0;
  - its journal shows, for the one uid, exactly a pool attempt with verdict `wall` and flag `corun-ended-on-wall`, then one
    exclusive attempt (hold `box_lane = all`) with verdict `wall`, final;
  - its BINARIES.json names build 3eabb21723212e26.

  Steps, in its own store: `hvb build` (idempotent), `hvb mode`, `hvb run --leg P18C`, each with `--corpora-dir`. Its
  `[run] cache = false` (no lookup and no ingest, `run/leg.py:482`, `:825`), and it is ungoverned, so none of its rows
  reaches another round.

**Disclosed plainly.** No corpus-lane normal-wall replacing row is observed. Three things support a REACHED exclusive re-run
on the corpus lane: (i), which is the same rule on another harness; the kit's transition table (`store/journal.py:146-158`),
which the loader re-applies at S3; and (ii)'s guard. **None of the 123 fault cases synthesizes a co-run wall followed by a
reached exclusive attempt**. Accepted with this disclosure (ruling C751-2); no case is added now.
**Kit rider registered (C751-2):** a rehearsal fault "reached exclusive re-run replaces a co-run wall".

**Why needed.** The frozen observation cannot be produced on the kit (above), so P18-corpus stays a STOP for every corpus leg
and G6 (DECL:413) unless amended.

**Why blind.** P18 concerns whether re-run rows can be read, not what they show. Every observation named is a health cell or
a synthetic fault in a round no reader reads.

## A-4 P14: branch (k) replaces "mixed: STOP" for kit legs (review B12, N1)

**Frozen text.** DECL:410 (P14), DECL:429 ("Branch (a) iff every file carries `mkl.num_threads` and, for every co-run file,
all the `run.corun.*` fields R-PROTO names; branch (b) iff none does. **Mixed: unresolved, STOP**"), DECL:524-546 (R-PROTO
(a)/(b)) and DECL:1290 (D-11 row 1).

**Fact.** The kit's store-file header writer emits `# mkl.num_threads: 1` and `# run.mode: <mode>` and none of the
`run.corun.*` fields (`guard/provenance.py:51-79`). Under DECL:429 that is the mixed case: unresolved, STOP for every kit leg.

**New text: branch (k), for kit legs only.**
- **Threads (two independent checks).** The thread header is written by the kit's header writer as a constant
  (`provenance.py:70`); it is not read back from the child process. It is INSTRUMENT-CHECKED at the loader's step S7
  (`PROTO-THREADS`, `store/load.py:439-441`).
- Independently, the child environment is built from nothing with `MKL_NUM_THREADS=1` and `OMP_NUM_THREADS=1`
  (`run/lane.py:25-32`). Each slice's recorded environment must equal it exactly (`PROTO-ENV`, `guard/protocol.py:101-105`).
- **Width, pinning and hold** are INSTRUMENT-CHECKED at S7 from the journal's slice records (`guard/protocol.py:63-100`):
  - `PROTO-WIDTH`: equal to `[run] corun_width = 4`;
  - `PROTO-HOLD`: box_lane 0|1 for co-run; `all`, with both lane locks, for exclusive;
  - `PROTO-COREMAP`: every cpu inside the hold affinity and in TOPOLOGY.txt;
  - `PROTO-SMT`: no two cpus on one physical core.

  The journal is bound to the manifest, whose evidence-duplicating fields are re-derived from the journal replay and checked
  at S3 (`store/manifest.py:46`, `:96`).
- runcells2 legs keep R-PROTO on `RUN.prov`, unchanged.
- PREMISES-RESOLVED gains `P14 RESOLVED branch (k)`, citing these lines; every kit leg's loader record (S7 rc 0) is its
  per-leg check. Branches (a) and (b) are not run for kit legs.

**Why needed.** The kit records the co-run facts in the journal's slice records, not in store headers. Under the frozen text
every kit leg is unresolved and STOPs.

**Why blind.** The amendment concerns where protocol facts are recorded and how they are checked. No outcome is read.
Branch (k) INSTRUMENT-CHECKS the thread count twice, where frozen branch (b) only PROCESS-ATTESTS it.

## A-5 QB's NLP5 evaluation rows in STAB and NUL are kit rows, not its G6 `.row` files (review B3)

**Frozen text.** DECL:363 ("G6 input | QB: 714 TRAIN/CAP + 5 NLP-46 pdiv cells | x101..x141 | 29,274 + 205 = 29,479") and
DECL:370-371 ("QB's evaluation rows are its G6 rows x101..x100+K"); r4:100-105 (r4-3 item 4, the NLP5 `.row` checks).

**New text.**
- For the 714 TRAIN/CAP STAB-E and complement cells, QB's evaluation rows in NUL, STAB and COMP are its G6 kit rows at
  x101..x100+K, as governed cache hits of leg G6 (M-10).
- For the **five NLP5 cells**, QB's evaluation rows in NUL and STAB are **kit rows** of QB's corpus-lane build 3eabb217,
  measured in those legs.
- G6's 205 NLP5 rows are `.row` files (I-25 on the same build, M-5). They go to power.py only.

**Why needed.** The kit's ensemble and signed-rank readers read kit rows only. A `.row` file enters the kit only through a
`rows` artifact leg, which only `row_identity` reads (`stats/row_identity.py`, docstring). So STAB-E's NLP5 population
cannot be fed from G6's `.row` files.

**Why blind.** No G6, STAB or NUL row exists. Both row sets come from one binary (build 3eabb21723212e26) and one lanes tree,
and differ only by runner. RUNNER-NLP5 (M-5) compares the two runners on these five cells at x101 before any G6, NUL or STAB
row, and a failure stops those legs. Disclosed in RESULTS: QB's NLP5 evaluation rows are measured twice (G6 `.row` for
power.py; kit rows for the stability readers).

## A-6 LANE-NLP5 is the unperturbed cross-lane check (review B7)

**Frozen text.**
- INT:40-47 (F3): the NLP5 cells "may run on the kit's corpus lane only if a QB health-cell row-identity check against
  runcells2 on those cells passes: condition `LANE-NLP5` (`row_identity`, the runcells2 `.row` artifact leg `H5R` against
  the kit leg `H5`, QB at x101), a PRE member".
- round.toml at bc21c4052, lines 1299-1303: the `[[condition]] LANE-NLP5` with `test = "row_identity"` and
  `legs = ["H5R", "H5"]`. H5R ran "runcells2 on the declared i19 lane" (bc21c4052 round.toml, the H5R producer comment).

**Why the frozen check cannot run.** The i19 lane (lanes tree 2282ece2b, QB build 41e9bd90f0a03ecf) refuses every member
label the check needs: `--dump-options-only` exits 2, "'ens_member' is not an overridable hven-sqp key"
(`legs/spike-g13/labelcheck.log`). The ensemble keys exist only in the corpus lanes tree
(`legs/spike-g13/lanes-2282ece2b-to-4319ab15.diff`).

**New text.**
- `LANE-NLP5` keeps its id and its place in PRE. The decision table is unchanged.
- It is now a recorded precondition: `[[precondition]] LANE-NLP5`, `kind = "external"`, instrument
  `legs/nlp5_lane_check.py` (owed), `nonvac = ["compared_cells"]`. Its record is written by `hvb precondition record` and
  read by decide as a boolean (`decide/engine.py:309-320`).
- What it checks: the five NLP5 cells **at H0** run through I-25 (profile PROD-R) on BOTH QB lane builds, i19
  41e9bd90f0a03ecf and corpus 3eabb21723212e26. H0 means their census labels with no `ens_member` / `x0_perturb_*` keys,
  budget_facts 250000 and wall 300 s.
- How they are compared: by the qpdcore `.row` rules, R-ERR and R-WALL first. Every key must match exactly except
  `hven_pin_sha`, which is equal by construction (both builds are f02e11035); measure keys go by R-MEASURE.
- Passed iff rc 0 and compared_cells ≥ 1. Any difference, a wall on one side only, or rc ≠ 0 records `passed = false`.
- The cross-lane check runs before G6. A false LANE-NLP5 makes PRE false, i.e. T1 STOP at decide, so the round stops at that
  point.
- The runner half of the old condition (runcells2 against the kit runner, x101) is now the preflight check RUNNER-NLP5 on
  one binary (M-5).

**What it shows.** The two lanes agree on these five problems where both can run them. It does not test the perturbed
members, which only the corpus lane can run. Together with RUNNER-NLP5, it covers the old check's two parts (lane and
runner) except the perturbed cross-lane case.

**Why needed.** As declared, the condition cannot run.

**Why blind.** Both checks use health cells (H0 runcells2 rows; H5 and H5R at x101). Neither is a row of any population a
bar reads, and none exists yet.

## A-7 A co-run error replaced by a solo success is not a STOP (ruling C748-4)

**Frozen text.**
- DECL:654-655 (R-ERR: "A void row ... is rc 1. A non-empty `solver_exceptions.csv` is rc 1").
- DECL:659-661 (runcells2: "a `.row` ... with `threw=1`, or with status `error` is rc 1").
- DECL:1301 (D-12 rule 1, "Any instrument rc ≠ 0 ... is a STOP").

**New text.**
- A kit attempt with verdict `error` in the pool phase (threw=1, non-zero exit, or no fields) is re-run by the kit as one
  process on one cpu of the co-run lane hold. This is the `solo` phase: `store/journal.py:150-152`, `run/leg.py:776`.
- If that solo attempt reaches a status, the co-run error is **not** R-ERR rc 1 and **not** a STOP; the solo attempt is the
  cell's row. CLAUDE.md §7: a deviation seen under a co-run is a candidate until reproduced alone.
- A solo-REPRODUCED error (final verdict `error`) stays R-ERR rc 1, a STOP (D-12 rule 1).
- **Pool error → solo wall → exclusive (ruling C752-N1).** If the solo attempt walls, the kit flags it
  `corun-ended-on-wall` and re-runs the cell once more in the exclusive phase (`store/journal.py:153`, `:155`). This is
  **not a co-run wall**: the cell's planned-tier outcome is `reached` for M-2's classification (Terms), so it never makes a
  pair CORUN-NR and never forces NOT-REACHED. The exclusive result governs: if it reached, it replaces the row; if it walled
  again, the wall is a reproduced DEVIATION, class F for that arm (frozen D-8, DECL:913-921). The exclusive attempt is a solo
  re-run and **counts toward its declared leg's cap of 60** (M-3). `journal_read.py errors` lists these cells too, with all
  three attempts' verdicts.
- `legs/journal_read.py errors` (owed) lists every replaced co-run error: leg, arm, uid, both attempts' verdicts and exit
  codes. RESULTS discloses the list.
- Disclosed: the kit's solo phase holds one lane, not the whole box (`--exclusive`). Statuses and counters are deterministic
  per process at `MKL_NUM_THREADS=1` (CLAUDE.md §7), so this is enough for an error that does not reproduce.

**Why needed.** The kit re-runs co-run errors, so a transient error would stop the round on a fault that does not reproduce.

**Why blind.** The rule is fixed before any row and does not depend on which cells error.

## A-8 N-R's 26 pdiv cells run on the corpus-lane `QP+reach-r2` (ruling C748-2)

**Frozen text.** DECL:105 ("pdiv-cell harness: i19 56fa03f ... for G1-B, N-R and the endpoint"); DECL:181-184 (the pdiv
reproduction-control form); DECL:901 (N-R: "member 0 of the four corpora + the 26 pdiv cells"); DECL:1734 (N-R's 968 rows).

**New text.**
- `QP+reach-r2` is built once, on the corpus lanes tree 4319ab15 (M-11). D-2.4's closed id list allows one `QP+reach-r2`
  record (DECL:130-131); this file adds none.
- That build also runs the 26 pdiv cells × {H0, P, X1, X2}, with profiles `REACH-ON`, `REACH-ON-SEED-n` and
  `REACH-SEEDONLY-n` (DECL:244-246). The corpus lane accepts every i19 label: the lanes diff is additive
  (`legs/spike-g13/lanes-2282ece2b-to-4319ab15.diff`).
- The pdiv reproduction control keeps D-2.4's pdiv form:
  - H0 and P rows against QP's canonical i19-lane rows (PROD-R; a canonical QP i19-lane build, `l_build.sh i19-declare` QP,
    owed);
  - X1 and X2 against the REACH-SEEDONLY runs of the same corpus-lane binary.
- A failing control is VOID (rc 2), never silent.
- **What the control does and does not test (ruling C752-N5).** H0 and P are the **cross-lane** controls: corpus-lane
  `QP+reach-r2` rows against QP's canonical i19-lane rows. X1 and X2 are compared against the REACH-SEEDONLY runs of the
  **same** corpus-lane diagnostic binary, so they test the diagnostic patch, not the lane. **Cross-lane equivalence of the X1
  and X2 rows is untested**, and no build is added to test it. Disclosed in RESULTS.

**Why needed.** The frozen layout would need two `QP+reach-r2` binaries (one per lane), which the closed id list does not
allow.

**Why blind.** No reach row exists, and the layout (which members get a cross-lane control and which do not) was fixed from
the build constraint above, before any row. The controls fail closed. The untested part (X1/X2 across lanes) is disclosed,
not argued away: it rests on the lanes diff being additive (harness-owned keys only, no row-writer change, M-11) and on the
H0/P cross-lane controls of the same binary. The G-13 spike (one cell, four byte-identical `.row` files
across both lanes and both cwd checkouts, `legs/spike-g13/SPIKE-G13.txt`) is the reason to expect the control to pass, not a
substitute for it.

---

# Part II -- Mechanics (the kit carries out a frozen rule; the rule is unchanged)

## M-1 A fresh round store `2026-12-qpd-x` (review B10)

- The edit sets `[round] id = "2026-12-qpd-x"`, so the store is `$HVB_DATA/stores/2026-12-qpd-x`.
- The old store `$HVB_DATA/stores/2026-12-qpd` stays read-only as provenance: BINARIES.json sha256 `271785d5d6372c38…`,
  and the six records with their `.source.json` files. Nothing writes to it again.
- **Why a fresh store.** A precondition record binds `round_id` and `config_sha256` and is immutable: an existing record with
  different content is refused (`store/precondition.py:172-179`). Decide refuses a record of another round or config
  (`store/precondition.py:206-213`). The edit changes the config sha (M-18), so the old records cannot be re-recorded in
  place.
- **BINARIES.json.** `hvb build` of the new round id is idempotent: an existing COMPLETE build with the same build_id is
  returned untouched (`data/builds.py:204`). The resulting `<store>/BINARIES.json` must equal the old store's byte for byte
  (sha256 `271785d5d6372c38db098e094621e0e57dc12b09fae18a0d2178f19ab3bd393d`). A different file is a different binary:
  STOP before any leg.
- **Verified with no code change.** The round id matches the kit's pattern (`config/model.py:62`). `hvb check` of the edited
  round is rc 0 (`legs/interp/hvb-check-exec.log`).
- The row cache is keyed without round, leg or arm name (`store/cache.py` docstring), so the new id changes no cache
  semantics. No cache entry names any of the seven QPD build ids (grep of `$HVB_DATA/cache`, 2026-12-03).

## M-2 Walls: the frozen classes, read from the kit journal (review B1)

Frozen semantics are kept (settler ruling on B1).
- D-8 (DECL:913-921) and R-WALL (DECL:663-672) classify each (cell, member) pair of a comparison by its co-run outcome. A pair
  walled on every side is NOT-REACHED: not re-run and excluded from both sides. A pair walled on one side is a DIFF: re-run
  alone (I-21), then replaced or reproduced.
- The kit re-runs EVERY co-run wall alone at the planned wall, both-arm walls included (`_transition`,
  `run/leg.py:836-849`). Its population classifier reads FINAL records only (`store/reading.py:359-391`; `_row_of` reads the
  leg's final row).
- So a pair walled on every side in the co-run, whose solo re-run reached on some side, would enter the kit's population as
  BOTH-REACHED or ONE-WALL. This section keeps the frozen classification.

- **Where the co-run classification comes from.**
  - `JournalReplay.records[uid]` keeps every record of the uid, in order (`store/journal.py:114-127`).
  - The uid's **planned-tier outcome** is `wall` iff one of its Attempt records has `phase = "pool"` and verdict `wall`
    (ruling C752-N1). The kit sets the flag `corun-ended-on-wall` on that transition (`store/journal.py:149`) AND on a solo
    wall after a pool error (`:153`), so the flag alone does not identify a co-run wall. The Attempt's `phase` field
    (`store/journal.py:64`) does; the replay has already checked each record's flag against the transition table
    (`store/journal.py:365-367`), so a pool-phase `wall` record is exactly the `:149` transition.
  - A uid whose sequence is pool `error` → solo `wall` → exclusive is a **solo wall** (A-7): planned-tier outcome `reached`,
    never part of a CORUN-NR pair; its exclusive result governs (reached replaces the row; walled again = reproduced
    DEVIATION, class F for that arm) and its exclusive attempt counts toward the cap (M-3).
  - For an exclusive-tier cell (state `P_EXCL` from the start, `store/journal.py:304`), the outcome is its one exclusive
    attempt's verdict.
  - For a cache hit (`CachedAttempt`, `store/journal.py:96-111`), the outcome is read from the SOURCE leg's journal at
    `source.leg_id` / `source.uid` (`CacheSource`, `store/journal.py:84-95`). For example, QB's EA cells are read from ER.
- **Comparisons** are the arm pairs of the conditions that read the leg (round.toml `[[condition]]`): QB against each QPD arm;
  Q0 against each band arm (N0/N1); QB against QBN (NULL). A one-arm population (G6) has none.
- **Classes.**
  - **CORUN-NR** (planned-tier wall on both sides) is NOT-REACHED, whatever the exclusive re-runs show. Their exclusive
    attempts stay in the journal and are listed; they are never used to admit the pair.
  - **DIFF** (planned-tier wall on one side): the kit's exclusive attempt is the I-21 re-run. If it reached, it replaces the
    co-run attempt (D-8); if it walled, the result is a reproduced DEVIATION, class F for the walling arm.
  - In G6, every wall is re-run (r4-3.3), and a reproduced wall is QB's class F.
- **Owed check `legs/journal_read.py walls`.** It lists, per comparison, every CORUN-NR pair with the kit's final class on each
  side.
- **When the kit reading is the frozen reading.** If every CORUN-NR pair of a condition's population is also NOT_REACHED in
  the kit's own classification (each side's exclusive re-run walled), the kit's population equals the frozen one; the
  filtered file then equals the kit's file byte for byte (m6), and the filtered file is still the input (C752-N2).
- **The round-local filter `legs/corun_nr.py` (owed; ruling C751-1, declared before any data; it runs in every case,
  C752-N2).** If the kit admits any CORUN-NR pair (some side's exclusive re-run reached), its own reading has used a solo
  result to admit a pair. The pinned kit cannot exclude a member pair after the fact (`[exclude]` is cell-grain and fixed in the config,
  `store/reading.py:349-350`; the `corun-nr` tier is keyed on the baseline's solo wall and confined to cost readers,
  `run/wallrule.py:8-14`, INT:27-29). So:
  - `legs/corun_nr.py` reads each uid's journal record sequence (`JournalReplay.records`), following a cache hit to its
    source leg's journal as above, and takes the planned-tier outcome by the POOL-phase wall rule above (phase and verdict,
    never the flag alone). It forces every pair whose planned-tier outcome is `wall` on all arms of the comparison to
    NOT-REACHED, whatever the exclusive result. It then computes the condition's reading on that filtered population.
  - **Every decision input passes through it, and its artifacts are the SOLE inputs (ruling C752-N2)** accepted by
    decide, the certificate reads and the LAND checks; the contract is below. The kit's own `hvb read` output is never
    passed to decide; when it differs from the filtered reading, both are reported.
  - **Rehearsal / mutation test (before its first use; one fixture per artifact class below):**
    - (m1) standard condition: a planted solo-reached exclusive row for a pair pool-walled on all arms must come out
      NOT-REACHED, and removing the filter must change the verdict on that fixture;
    - (m2) the same planted pair in the N-CAP fixture must leave `NCAP-POP.json` with that pair NOT-REACHED and change
      `n_cap.py`'s counts when the filter is removed;
    - (m3) the same planted pair in a LAND-round fixture must come out NOT-REACHED in LAND-ID's filtered verdict and change
      it when the filter is removed;
    - (m4, C752-N1) a planted pool-`error` → solo-`wall` → exclusive-`reached` uid on one arm, with the other arm pool-walled,
      must NOT be forced to NOT-REACHED (the pair is a DIFF; the exclusive row replaces);
    - (m5, C752-N1) a planted pair pool-walled on all arms with one side's exclusive re-run reached MUST be forced to
      NOT-REACHED;
    - (m6) a reproduction case: with no CORUN-NR pair the filtered file must equal the kit's own `hvb read` file byte for
      byte.
- **The artifact and self-check contract (ruling C752-N2).** Mechanism, checked against the kit: decide never recomputes a
  reader from rows. It accepts an `hvb-verdict/1` file whose round, config sha, condition, test, legs and
  `declared_params` match the round, whose claim-reader rc follows its exact p at the declared α (`check_params`,
  `decide/engine.py:81-110`), whose identity counts are present (`check_identity_counts`, `:113-137`), and whose cited
  manifests re-hash, re-resolve, re-load to the claimed relaxations and re-derive the claimed cache-hit citation
  (`bind_manifests`, `:140-223`; the input checks at `:275-306`). The answer is taken from the file's `rc` and `passed`
  (`:332-337`, `:358-361`). So a filtered verdict file passes decide iff it passes those same functions, with no kit change:
  - **(F1) Every affected standard condition** = every decision-input condition whose reader reads a `paired` or `identity`
    population (`read/engine.py:172-184`, `:237-242`): ensemble readers on EA, EAN, STAB, NUL, COMP-*, and the identity
    conditions N0-*. `corun_nr.py` loads the legs with the kit's `load_legs` (`read/engine.py:146`), builds the kit's own
    population with `classify` exactly as `hvb read` does, and re-tags each CORUN-NR pair as
    `("NOT_REACHED", key, corpus, frozenset())` in a new `PairedPopulation` (for identity, a new `IdentityInput`). The pinned
    kit has no public constructor for either: they are built with the module sentinels `store/reading.py:20` `_PRIVATE` and
    `stats/identity_read.py:21` `_TOKEN`, as the kit's own second loader does (`store/legacy.py:39`). That is a round-local
    use of kit-internal names, not a kit change; disclosed. The payload is empty: a forced pair is an ordinary NOT-REACHED
    pair under frozen D-8, not the kit's `corun-nr` unconfirmed class (`make_verdict`, `stats/verdict.py:123-127`).
    The reader is `REGISTRY[test].fn(pop', params)` with the condition's params verbatim; the file is a `VerdictFile` with
    `manifests` and `read_records` from the same load (`read/engine.py:281-284`); the cache-hit citation comes from the
    unchanged legs (`stats/verdict.py:133`). It is self-checked with the kit's `self_check` (`read/engine.py:287-292`:
    decide's own `check_params`, `check_identity_counts`, `bind_manifests`) and written with `write_verdict`
    (`read/engine.py:295-308`) to `filtered/<COND>.verdict.json`, beside `filtered/<COND>.corun-nr.json` (the forced pairs
    with every attempt's phase and verdict, the kit file's sha256, the filtered file's sha256). A condition whose reader
    reads a `single`, `certs` or `artifact` population (V2-QB, V2-*, NCAPc, N1-*, REACH-*, VQP-*) has no pair to
    force: its filtered file is the kit's file, asserted byte-equal. **decide is given exactly the `filtered/` directory's
    verdict files, one per condition** (a second file for a condition is refused, `decide/engine.py:294-295`); the
    certificate halt (V2-QB, M-10) reads the filtered V2-QB file.
  - **(F2) N-CAP** (a precondition PRE consumes; its control reads E-A member-0 Q0-vs-QB rows, DECL:1733). `corun_nr.py`
    writes `filtered/NCAP-POP.json`: the member-0 Q0-vs-QB pair classes of EA and EAN after the filter, the forced pairs,
    and the sha256 of every cited manifest. `legs/n_cap.py` takes its Q0/QB population ONLY from that file; its
    `hvb-external/1` ExternalResult (`store/precondition.py:79-84`) carries in `inputs` the file's path and sha256 and in
    `values` the forced-pair count. n_cap.py refuses (rc 2) if `NCAP-POP.json` is absent, does not re-hash, or cites a
    manifest whose live sha256 differs. decide reads the recorded precondition (`decide/engine.py:309-327`) and does not
    inspect `inputs`, so this binding is n_cap.py's own check, rehearsed by (m2).
  - **(F3) LAND** (M-15). The LAND round's LAND-ID verdict is produced by `corun_nr.py` on the LAND round's config, exactly as
    (F1), with `self_check` against that round; `land_check.py` accepts only that filtered file and its `.corun-nr.json`,
    and computes (b) and (d) of M-15 on the same filtered population.
  - If any of these cannot be built as stated, or any self-check or mutation case fails: STOP, and a successor (unchanged).
  - **Disclosed.** decide cannot tell a filtered file from a kit-read one; that it accepts the file proves the file's
    provenance and params, not the filter's correctness. The filter's correctness rests on (m1)-(m6) and on the per-condition
    `.corun-nr.json` record.
  - If the instrument cannot be built, or its mutation test fails: STOP, and a successor.
  - **Kit rider registered (C751-1):** classifier support for a co-run wall class (rider only; no re-pin now).
  - The rule is deterministic and fixed here, so no reading depends on a ruling taken after rows are seen.
- **Exclusive-tier cells** (NLP-46's declared solo problems, PILOT-62): the planned attempt already ran alone under the planned
  wall (D-11 row 2, DECL:1291), and the kit records it as final with no second solo run. A one-side wall there is a
  reproduced DEVIATION without a separate I-21 run; the frozen re-run would repeat the same solo run under the same wall.
  Disclosed.
- R-WALL's "ONE-WALL, no re-run record" cannot arise on a completed kit leg. I-21 (`legs/wall_rerun.sh`) stays the re-run
  instrument for the runcells2 legs (G1-B and the I-25 legs).

## M-3 The D-8 walls budget: one cap of 60 per declared leg (review B2)

This supersedes ruling C748-3 ("both-arm re-runs count"). D-8: "Walls budget, per leg: at most 60 solo re-runs. More is a
STOP" (DECL:922-923).
- **The counted set is the frozen re-run set.** `legs/journal_read.py budget` (owed) counts, per declared leg, the exclusive
  attempts that are I-21 re-runs under M-2:
  - uids whose planned-tier wall is a DIFF in at least one comparison;
  - in a one-arm population (G6), every wall;
  - uids whose solo-phase wall after a pool error was re-run in the exclusive phase (A-7; ruling C752-N1);
  - plus the I-21 re-runs of the leg's runcells2 rows (G6's NLP5 `.row` tasks).

  Each uid counts once. Planned-tier outcomes are taken by the POOL-phase rule (Terms, M-2), never from the flag alone.
- **Granularity (ruling C751-3).** D-8 says "per leg" (DECL:922), and a leg is one D-7 row: E-A has one cap over all six
  QPD arms, COMP one, STAB (including NUL) one, LAND its own (DECL:1736). D-14 step 10 lists E-A per arm (DECL:1708); where
  that listing reads otherwise, D-8 governs and the stricter per-leg reading is taken.
- **Kit leg → declared leg** (a declared leg is one D-7 row):
  - ER, ERN, ERT, ERP → E-R;
  - EA, EAN, EAT, PILOT → E-A (a QB cell there is a cache hit, so its re-run belongs to E-R, where it ran);
  - G6 → G6;
  - NUL, STAB → STAB;
  - COMP-QP, COMP-A..COMP-D → COMP;
  - N0-* → N0/N1;
  - LAND (the LAND round's one kit leg, M-15) → LAND;
  - H5 → none (health cells; logged).
- **More than 60 in one declared leg is STOP 9**, for a settler ruling (DECL:1309).
- **LAND's cap is enforced (ruling C752-N4).** `journal_read.py budget` runs on the LAND round's store after the LAND leg and
  before `land_check.py`, I-27 and CI (M-15, M-17 step 19). It is fail-closed: an unreadable journal, a missing leg, or more
  than 60 qualifying re-runs on the LAND D-7 row is rc ≠ 0, STOP 9, and nothing after it runs.
- **Logged, not counted:**
  - the kit's extra re-runs of CORUN-NR pairs (M-2), listed with leg, comparison, uid and both verdicts;
  - the solo attempts of replaced co-run errors (A-7), listed separately;
  - planned exclusive-tier attempts, which are not re-runs.

## M-4 G6's input view for power.py (r1 X-3)

Carries out r4-3 items 1, 3 and 4 (r4:76-104) and I-18 (DECL:458, 821). power.py (blob 335aa1d6, unedited) reads
`i19_run.load_arm_data(store, "R@x<seed>", …)` from the harness checkout given as its first argument.
- **`legs/g6_run.sh` (owed)** writes a LEGACY-LAYOUT DERIVED VIEW: for each corpus and seed, `<view>/<corpus>/R@x<seed>/`
  results and counters files in the harness `run_serial` layout. They are generated from the kit's final records of leg G6
  after solo-confirm, and each derived file's sha256 is recorded.
- The view takes the place of r4-3 item 1's symlinked view and item 3's "derived copies with the mapped rows substituted".
  The final kit record already is the replacing or reproduced row (M-2; G6 has one arm).
- **power.py's harness argument is the corpus harness checkout at e80654847** (D-2.3). There `load_arm_data` maps a `dnf_wall`
  row without counters to `ended=False`, i.e. class F (`tu/i19_run.py:577-592` at e80654847), which is r4-3 item 3's rule.
  The i19 checkout (56fa03f) is refused: there the same row raises `Stop`.
- **`legs/g6_input_check.py` (owed)** runs before power.py. rc ≠ 0 is a STOP. It checks:
  - (i) the kit loader reads leg G6 rc 0;
  - (ii) a ROW-FOR-ROW cross-check: every final kit row of G6 maps to exactly one view row and back, byte for byte (rc 2
    `VIEW` on a missing, extra or differing row);
  - (iii) r4-3 item 4's checks on the 205 NLP5 `.row` files (M-5);
  - (iv) `stabe-cells-r4.txt` per r4-3 item 4.
- Both are rehearsed before any G6 row: D-13 cases 9, 21, 23, 37 and 46, plus three view faults (a dropped row, a counter
  changed in the view, an extra row), each rc 2 `VIEW`.

## M-5 NLP5 in G6, and the runner check RUNNER-NLP5 (r1 X-4; review B7 second half, S3)

Carries out r4-3.1 (r4:78) and D-2.3 (DECL:101-104: the corpus harness serves NLP-46). It also withdraws INT F3's i19
alternative and fallback (INT:40-43), which cannot run (A-6).
- **G6's NLP5 rows.** 205 tasks (`tools/tasks_nlp5_x.tsv`, blob a2508b8b, unchanged), run through I-25 on **QB's corpus-lane
  build 3eabb21723212e26**, with kit BINARIES.json QB and lane sha256 0fd3d30d….
  - Settings: profile PROD-R, width 4, wall 300 s, budget_facts from the task file. Walls are re-run alone by I-21.
  - Owed: a G6 table in `runcells_qpd.sh`, with a binary record for that build.
  - This is r4-3.1's "G6.1's R's ens lane is QB's lane ... on the harness of D-2".
- The edit removes `qpd-stabe-nlp@1` from kit leg G6, which then holds 714 TRAIN/CAP cells × 41 = 29,274.
- **RUNNER-NLP5** is the r1 condition `LANE-NLP5` renamed, with its params unchanged (`row_identity`, legs `["H5R", "H5"]`, QB
  at x101). It compares H5R (`.row` files by I-25 on the corpus-lane build) with H5 (kit rows), i.e. one binary through two
  runners.
  - **It is a preflight gate:** `preflight_leg.sh` for G6, NUL and STAB requires `hvb read` of RUNNER-NLP5 rc 0, else rc 2
    `RUNNER` and a STOP for those legs.
  - It is not a decision input. Decide never reads it, and `hvb check` accepts an unreferenced condition (rc 0).
- **round.toml comments (S3).** The header, the H5R producer comment and the G6 role now name the corpus-lane build; the r1
  wording ("i19 lane", "pending ruling") is gone.

## M-6 MODE.json is the k-mapping; P13 (r1 X-6; review S1)

Carries out P13 (DECL:409, 428), R-MODE (DECL:590-642), I-2's list (DECL:696-698), I-3 `optkeys` (DECL:703-706), the D-13
pre-flight (DECL:1334-1337) and D-14 step 9b (DECL:1706-1707).
- **The k-mapping is the kit's mode table.** `hvb mode round.toml` writes `MODE/` in the store: MODE.json, the dumps and
  COLUMNS.
  - It runs `--dump-only` for every (arm, lane, label, budget_facts) the legs plan. An unbound K is dumped at max(grid) = 41,
    whose labels are a superset of every smaller K's (`store/bindings.py:159-163`).
  - It binds each arm's dump to the baseline's dump plus exactly the arm's declared options (`MODE-BIND`,
    `guard/mode.py:98-126`).
  - It binds each arm's counters columns to the baseline's plus exactly its declared extras (`MODE-COLUMNS`,
    `guard/mode.py:154-161`).
  - MODE.json's sha256 (and the MODE manifest's) is committed as `legs/MODE.sha256` before any leg's row. It **replaces
    OPTIONS-KEYS.txt, OPTIONS-DIGESTS.txt and optdumps/** in I-2's list.
  - For each row, the kit loader refuses an `options_digest` that differs from the table's, and a dump that is absent, does not
    hash to the digest, or differs from the table's text (`MODE-DIGEST`, `MODE-DUMP`, step S13, `store/load.py:876-891`).
  - It is produced before any leg (earlier than D-14 step 9b), from dumps alone.
- **Probe solves (disclosed, S1).** `hvb mode` is not dump-only. To read COLUMNS it runs **one real probe solve per arm per
  lane** (`run/moderunner.py:1-4`, `:49-68`; `guard/mode.py:154-158`).
  - The probe cell is the first planned cell of the first identity/ensemble leg in round order (`run/moderunner.py:78-87`).
    Under the edit that is ER's first cell: CAP-238-01, `cutest/ACOPP30`, base label `default`, `--budget-iters 0`.
  - It runs on each of the eight arms (QB, QBN, Q0, QP, QmA..QmD; QBN shares QB's binary), under the 600 s process timeout,
    in the closed child environment.
  - **Only the side-column NAMES are used** (`moderunner.py:67`). The probe's status, counters and objective are not
    recorded: its outputs go to `MODE.work/`, which `write_mode` deletes (`moderunner.py:99-100`).
  - ACOPP30 is a TRAIN name (I-26 holds). The probe is no row of any leg.
- **Key unit.** The kit keys a dump by (arm, lane, label, budget_facts); DECL keys it by (problem_set, problem,
  options_label). The label carries every override and member key, so the two agree whenever a dump does not depend on the
  problem. If one ever did, S13 refuses the row: the coarser key can never accept a wrong dump.
- **Independence (owed, `legs/mode_ea_check.py`).**
  - For every MODE entry of a QPD arm, the dump text must equal, byte for byte, E_A(k) built from QB's dump of the same
    (lane, label, budget_facts) by DECL:603-611 (five lines after `qp.hessian_known_convex`, with the arm's options `true`).
  - Every QB and QBN dump must carry no `qp.degeneracy_*` line.
  - Otherwise rc 2 `MODE`.
  - MODE enumerates every label every leg runs, so this covers all seven configuration classes of D-5.1 P13 at once.
- **P13** resolves as branch (a) iff `mode_ea_check.py` is rc 0; branch (b) and "unresolved" stay STOPs. P4: A-2. Both lines
  go into PREMISES-RESOLVED with the MODE sha256.

## M-7 FREEZE.json: a writer and a fail-closed preflight (review B9)

Carries out D-3 (DECL:320-350), D-7 E-R's "freeze files committed before any QPD-arm row" (DECL:898) and D-14's order. The
kit defines and validates FREEZE.json (`guard/self.py:27-30` FreezeInfo; `config/load.py:100-107` `load_freeze`; `FREEZE-CONFIG`
at S1, `guard/self.py:114-121`). It has **no writer**, and a run without FREEZE.json only prints `UNFROZEN`
(`run/leg.py:192-193`).
- **`legs/freeze_write.py <round.toml> <freeze-commit>` (owed).**
  - It writes `FREEZE.json` beside the round file, which is where `load_freeze` reads it. The document holds exactly the
    FreezeInfo fields:
    - `format = "hvb-freeze/1"`;
    - `round_id`, `config_sha256` and `raw_sha256`, from the kit loader on the committed round file;
    - `kit_version` and `kit_tree`, from `kit_identity` of the export, which must equal INSTRUMENTS.txt's KIT-TREE;
    - `commit_utc` = the committer time of `<freeze-commit>` (the settler commit that freezes this file), in UTC
      `YYYY-MM-DDTHH:MM:SSZ`.
  - It validates the document with the strict FreezeInfo model and round-trips it through `load_freeze`.
  - It refuses (rc 2 `FREEZE-EXISTS`) if FREEZE.json already exists.
  - Its rehearsal: an existing file → rc 2; the written file loads and equals the inputs.
- **Preflight refusal (owed, every governed leg).** `legs/preflight_leg.sh` (the kit-leg table and every runcells2 table of
  this round) returns rc 2 `FREEZE`, before the leg's first act, if FREEZE.json is:
  - absent beside round.toml;
  - not valid as FreezeInfo;
  - different from the live round file in `round_id`, `config_sha256` or `raw_sha256`, or from the export in `kit_tree` or
    `kit_version`.

  Rehearsal cases: absent, config sha edited, kit tree edited, extra field (each rc 2).
- Governed legs are every leg of round 2026-12-qpd-x run after M-17 step 8. The P18C observation round (A-3) and the pilot
  round (M-16) are not legs of this round and need no FREEZE.json. The LAND round has its own FREEZE.json (M-15).
- From the freeze on, the kit refuses a non-baseline cache hit measured at or before `commit_utc` (`store/cache.py`
  docstring). That is the kit form of "freeze files before any QPD-arm row".

## M-8 Re-record and re-rehearse in the fresh store (r1 X-8; review B10)

Carries out D-3 stage 2 (DECL:335-346) and INT I-REPIN-P5 (INT:83).
- After P4 (A-2), the six records (L-F1, L-F3, L-MUT, L-LEAN, L-SEAM, G1-B) are recorded in the store with
  `hvb precondition record` from their KEPT source JSON (`$HVB_DATA/stores/2026-12-qpd/preconditions/<ID>.source.json`,
  unchanged bytes). Each new record carries round `2026-12-qpd-x`, the new config sha and the recording kit tree d9b02673.
- The measurements' own provenance stays the unchanged source JSON and the kept old records. L-F1, L-F3, L-MUT, L-LEAN and
  L-SEAM were measured under kit-p3 (tree 1773dabc), per INT I-REPIN-P5. Disclosed.
- The new records are committed as `legs/<leg dir>/<ID>.record-x.json` (new files; the old ones are kept).
- `hvb rehearse` is re-run on the edited round and its record committed (`legs/rehearsal/hvb-rehearse-x.json` and log). It
  supplies A-3 (ii).
- No instrument is re-run and no row is re-taken.

## M-9 Kit-leg instrument identity (r1 X-9)

Carries out D-3 stage 2 items 1-4 (DECL:336-342), I-2 (DECL:687-699) and INT F2.
- A kit leg's instrument identity is the triple (round.toml config_sha256, KIT-TREE, the committed `hvb rehearse` record of
  that config).
- `legs/preflight_leg.sh` gains ONE generic kit-leg table (owed). For any kit leg it checks:
  - the triple against INSTRUMENTS.txt;
  - the leg's BINARIES entries (kit BINARIES.json, lane sha256 re-hashed);
  - the harness/lanes tree;
  - the decoded instances;
  - I-26 over the leg's names;
  - PREMISES-RESOLVED for the leg's premises;
  - the MODE sha256 (M-6);
  - FREEZE.json (M-7);
  - and, for G6, NUL and STAB, RUNNER-NLP5 (M-5).

## M-10 E-R as QB-only legs; certificates over every E-R and E-A row (r1 X-10; review B4)

Carries out D-7's E-R and E-A rows (DECL:898, 902), D-14 steps 9-10 (DECL:1705-1708), D-4 (DECL:370-371) and INT F4.
- **E-R legs.** The edit adds kit legs ER (TRAIN/CAP, members 0, x1..x5), ERN (NLP-46: 0, x1, x2), ERT (@t, t1..t5) and ERP
  (PILOT-62), all `arms = ["QB"]`, plus **CERT-QB with `of_legs = ["ER", "ERN", "ERT", "ERP"]`**. They run before any
  QPD-arm leg.
- **CERT** covers the six QPD arms with **`of_legs = ["EA", "EAN", "EAT", "PILOT"]`**.
- The kit plans certificate candidates only from the listed `of_legs` (`run/plan.py:323-346`). Listing the @t legs keeps D-7's
  population: E-R includes @t, and "a false certificate on any QB row is a STOP"; E-A is "as E-R". r1 omitted ERT and EAT.
- **V2-QB reads CERT-QB.** It is read with `hvb read` right after CERT-QB, before the first QPD-arm cell, and a false verdict
  halts the round there (STOP 7). V2-QB is also a PRE member at decide.
- `baseline_false = "STOP"` is declarative only: the kit declares the field (`config/model.py:147`) and enforces nothing from
  it. The read and the order carry the STOP.
- EA, EAN, EAT and PILOT keep QB in their arms; those QB cells are governed cache hits of ER, ERN, ERT and ERP.
- QB's TRAIN/CAP cells in NUL, STAB and COMP (x101..x100+K) are governed cache hits of G6 (D-4). For the five NLP5 cells, see
  A-5.
- **`legs/journal_read.py cache` (owed).**
  - It asserts, per leg, that every planned QB cell that should be a hit is a governed hit with a journalled source in the
    named leg. A miss is rc 2 `QB-NOT-CACHED`, a STOP before any reading, since it would mean a second QB measurement.
  - Before G6, it compares the cache-key cell documents of STAB/NUL/COMP's QB TRAIN/CAP cells with G6's, from the planner
    alone (no rows), so a key mismatch is found before any row.

## M-11 Reach-r2 builds on the corpus lane; ROW-MAP (r1 X-13, without A-8)

Carries out D-2.4 (DECL:120-185) and the D-2.5 target table.
- **Spike** (`legs/spike-g13/SPIKE-G13.txt`): QB built on the i19 lanes tree (2282ece2b) and on the corpus lanes tree
  (4319ab15) prints the same `.row` key set in the same order (326 keys, key-list sha256 e7b9abfe…).
  - On ACOPP30__default__H0 the four `.row` files (each binary, each harness checkout as cwd) are byte-identical (sha256
    29680952…) and equal to the committed G1-B preflight health row.
  - The lanes diff adds only harness-owned ensemble keys, RST-B overrides and `--print-x0`; no row writer changes.
- `Q0+reach-r2` and `QP+reach-r2` are built on the **corpus lanes tree 4319ab15**, the tree of the canonical rows they are
  compared against, each with one `diag` record. They run on corpus cells through I-25 (`.row` form, profile `REACH-ON`).
- `legs/ROW-MAP.txt` is derived from ONE health cell, ACOPP30__default__H0, run both ways on QB's corpus-lane build (I-25
  `.row` and the kit row).
- The `pdiv6` binaries stay on the i19 lane (G1-B is done; EP), as D-2.3 states. N-R's pdiv cells: A-8.

## M-12 Signed-rank cross-check (r1 X-14)

Carries out I-12 (DECL:784-791) for kit readers.
- Every G-STAB / NULL / J1 / G-STAB-1 p-value that the kit's `signed_rank` reader prints (exact ranks as `Fraction`) is
  recomputed by `legs/srank_xcheck.py` (owed) with power.py's routine (blob 335aa1d6, floats) on the SAME d_n vector.
- The d_n vector is the per-name values the kit reader reports. Where it does not print them, d_n is recomputed from the
  same final rows by DECL:785-789, and D_n is cross-checked too.
- Agreement means: the same names, the same zero-drop set, the same n, |Δp| ≤ 1e-12, and the same side of the condition's α.
- Any disagreement is rc 1 `SRANK-XCHECK`, a STOP (D-12 rule 1).

## M-13 GEN is STOPPED by the frozen rule (r1 X-15)

Applies P15/P16 (DECL:411-412), I-16 (DECL:810-816) and D-3 (DECL:348-349: an instrument that cannot be built to its spec
STOPs its leg).
- The declared generator (`qpd-amend/.scratch/n/scratch_s1.cpp`) is gone: `qpd-amend/.scratch/n` was absent on 2026-12-03.
- The surviving same-named file `qp-polish-oob/.scratch/n/scratch_s1.cpp` (6,053 bytes, sha256 1bc4e865…, mtime
  2026-11-29T04:40-05:00) is a different program. Its header calls it a copy of `scratch_seam.cpp` "run on m8's walk". It has
  only the two working-set algebras with default options, not I-16's six variants, and no per-variant status tallies.
- **GEN is STOPPED** (P15's "if false": a reported leg; no decision depends on it). The surviving file is not committed and is
  never presented as the original. I-27's target list drops the generator row.

## M-14 Owed round-local instruments (review B9 adds rows)

Not built here. Each is committed, listed in INSTRUMENTS.txt with its leg set, and rehearsed before its leg's first row.

| instrument | leg(s) | before |
|---|---|---|
| `legs/freeze_write.py` (M-7) | the round; the LAND round | FREEZE.json (M-17 step 8) |
| `legs/preflight_leg.sh` kit-leg table + FREEZE (M-7) + RUNNER (M-5) checks; runcells2 tables FREEZE check (M-9) | every governed leg | each leg |
| `legs/corun_nr.py` (M-2: POOL-phase CORUN-NR filter; artifacts F1 standard conditions, F2 `NCAP-POP.json`, F3 LAND-ID; self-checks; mutation cases m1-m6) | every decision-input condition, N-CAP, LAND | the first `hvb read` of a decision input |
| `legs/journal_read.py` (`walls` M-2, `budget` M-3 incl. the LAND run C752-N4, `errors` A-7, `cache` M-10) | every kit leg; LAND | the first kit leg (H5) |
| `legs/mode_ea_check.py` (M-6; prints P4's column difference, A-2) | every corpus leg | P4/P13 into PREMISES-RESOLVED |
| `legs/nlp5_lane_check.py` + its `runcells_qpd.sh` table (LANE-NLP5, A-6) | LANE-NLP5 | G6 |
| `legs/g6_run.sh`, `legs/g6_input_check.py` (M-4), `legs/stabe_r4.py` (I-18) | G6 | G6 |
| `legs/n_cap.py` (I-4 (a), (b), (d); population only from `filtered/NCAP-POP.json`, M-2 F2) | N-CAP | N-CAP |
| `legs/reach_read.py` + `legs/reach/qpd-reach-diag-r2.patch` + `legs/reach/SITES.txt` (I-8) | N-CAP, N-R | the reach diag builds |
| diag builds `Q0+reach-r2`, `QP+reach-r2` (corpus lane, M-11, A-8); canonical QP i19-lane build (A-8); `QP+pdiv6`, `QmA..QmD+pdiv6` (i19 lane) | N-CAP, N-R, EP | each diag's first row |
| `legs/endpoint.py` + committed pdiv `cmp.py`, `qpflip.py`, `harm.py` (I-13; scratch sha256 a72f5291…, 39b03178…, bdda1d57…) | EP | EP |
| `legs/vqp_qpd.py` + grid `legs/grid/qp_dump_grid.cpp` (I-14) | Q | Q |
| `legs/srank_xcheck.py` (M-12) | STAB, NUL, COMP, EA | the first `hvb read` of a signed-rank condition |
| `legs/ci_check.py` (I-17), `legs/land_check.py` (I-20, M-15: (a)-(d), its own exact counter comparison incl. the 14 extras, C752-N3), `legs/base_move_identity.sh` (I-27, A-1) | CI, LAND | LAND |
| `runcells_qpd.sh` tables: G6 NLP5, H5R, LANE-NLP5, reach, endpoint | G6, H5R, LANE-NLP5, N-CAP, N-R, EP | each leg |
| `legs/gen_s1.py` (I-16) | GEN | none (GEN STOPPED, M-13) |

Committed with this file (configurations, not instruments): `legs/p18c/round.toml` and `legs/p18c/corpora/p18c-lakes@1.toml`
(A-3), `pilot/round.toml` (M-16), and `land/round.toml.in`, `land/SUBSTITUTIONS.tsv`, `land/render_land.sh` (M-15).

## M-15 LAND and CI: the post-decision round frozen now as a template (review B11)

Carries out I-20 (DECL:824-835), I-17 (DECL:817-820), D-7's LAND and CI rows (DECL:908-909), D-2.5 (DECL:266-275) and D-14
steps 20-21. LAND and CI are not in round.toml: they are never decide inputs (`post_selection = []`).
- **Committed now, complete:** `land/round.toml.in` (the round), `land/SUBSTITUTIONS.tsv` and `land/render_land.sh`.
- **Exactly two runtime inputs, both fixed by events:**
  - (1) the SHIP-* token decide prints, which selects ONE row of SUBSTITUTIONS.tsv. That row supplies the shipping arm's
    name, sha and options, copied now from round.toml's `[[arm]]` blocks: SHIP-CAP → Q0 (DECL:1045); SHIP-QP and SHIP-Qm<X>
    → that arm.
  - (2) the landing sha of D-2.5: case 1, the shipping commit plus the D-9.3 test-only commit if any; case 2, the shipping
    commit rebased onto M′, only after I-27 rc 0 for all seven arms.
- `render_land.sh` refuses (rc 2) an unknown token, a malformed sha, an existing output, or any token left unsubstituted.
- **The round** (id `2026-12-qpd-land`):
  - Baseline QB, copied verbatim and planned in no leg. The kit requires an option-free baseline (`CONFIG-ARM`) to bind each
    arm's dump to the baseline's plus its options.
  - The shipping arm, and arm LAND (the landing sha, with the shipping arm's options).
  - The four member-0 corpora (760 cells per arm: 740 co-run and 20 exclusive per arm).
  - One identity leg LAND (a = shipping arm, b = LAND, members [0], `one_wall_confirmed = "diff"`, `min_compared = 1`) and
    the condition LAND-ID (`identity`).
  - `[wall] solo-confirm`, `[run] cache = false`, and the same lanes tree.
  - It is frozen by its own FREEZE.json (`legs/freeze_write.py`) before its first row.
- **`hvb check`** of six placeholder renders, one per token, is rc 0 for each (`land/hvb-check-placeholder.log`). The
  placeholder landing sha is the shipping sha itself, i.e. D-2.5 case 1 with no test-only commit. The template, the table
  and the six render lines are in that log.
- **Walls budget first (ruling C752-N4).** After the LAND leg and before anything below, `journal_read.py budget` reads the
  LAND round's journal (M-3). More than 60 qualifying re-runs on the LAND D-7 row, or a reader failure, is STOP 9: `land_check.py`,
  I-27 and CI do not run.
- **`legs/land_check.py` (I-20, owed)** reads ONLY `corun_nr.py`'s filtered LAND-ID verdict and its `.corun-nr.json` (M-2
  F3), and passes (rc 0) only if all of the following hold:
  - (a) the filtered LAND-ID verdict is rc 0. **What the kit's identity rule compares (corrected, ruling C752-N3):** walls
    first; results exact outside `cell_id`, `wall_s`, `options_label`, `options_digest`; measures by R-MEASURE; per-corpus
    compared ≥ 1; and counters exact **except every counter either arm declares as an extra**, which the comparator drops
    before comparing (`compare/identity.py:272-274`). Both LAND arms declare the 14 `qpd.*` counters as extras
    (`land/round.toml.in:28`, `:36`), so (a) alone does NOT compare them; (d) does.
  - (b) the shipping arm's LAND-round member-0 rows equal its member-0 rows of round 2026-12-qpd-x (the final records of EA
    and EAN), compared by `land_check.py` itself on the final records: status and every counter exact, including the 14
    `qpd.*` extras; measures by R-MEASURE; residual-class columns by the calibrated near-ulp gate. Where either side's
    planned-tier outcome (Terms) is `wall`, both must be `wall`, else it is a difference; such cells are listed.
  - (c) the D-2.5 case-2 rule (`NO-OBJECT-PROOF`) is kept.
  - (d) **landing vs re-measured shipping, compared by `land_check.py` itself (ruling C752-N3):** for every pair that is
    BOTH-REACHED in the filtered LAND population, the LAND arm's row equals the shipping arm's row exactly on status and on
    every counter column of either side, **including all 14 `qpd.*` extra counters**; measures by R-MEASURE;
    residual-class columns by the calibrated near-ulp gate. A column present on one side only is a difference.
  - Rehearsal (before LAND's first row): a planted difference in one `qpd.*` counter between the two LAND arms, which the kit's
    LAND-ID passes, must make `land_check.py` rc 1; a planted difference between the shipping arm's LAND row and its decision
    row in one `qpd.*` counter must make it rc 1 under (b); plus mutation case (m3) of M-2.

  Otherwise rc 1: nothing ships (STOP 12).
- **Condition of acceptance (ruling C751-5).** `land_check.py` (b) asserts EXACT equality of every counter and status between
  the shipping arm's LAND rows and its decision rows; residual-class columns go by the calibrated near-ulp gate (CLAUDE.md §7,
  R-MEASURE). Any mismatch is a STOP (STOP 12).
- Disclosed: the shipping arm is re-measured in LAND (760 extra rows). The kit refuses non-baseline hits measured before a
  frozen round's freeze, so (b) ties the re-measured rows to the decision rows. That is stricter than the frozen comparison.
- I-27 and CI run as declared, after the walls budget and `land_check.py`. No row of the LAND round exists before the token, and nothing runs after a SETTLER token
  (DECL:1720-1721).

## M-16 The D-14 QB pilot: exact configuration (review S2)

Carries out D-14 (DECL:1741-1742). `pilot/round.toml` (committed; `hvb check` rc 0, `pilot/hvb-check.log`):
- Round `2026-12-qpd-pilot`; arm QB (f02e11035, corpus-lane build); corpora train-238@1, cap-238-1@1 and cap-238-01@1 at
  members x101..x102.
- The three spike-touched TRAIN/CAP cells are excluded, as in round.toml. One leg, PILOT2: 1,428 cells, all co-run, planned
  wall 300 s (the corpora's `wall_cap_s`). Solo-confirm walls.
- **`[run] cache = false`**: no lookup and no ingest (`run/leg.py:482`, `:825`). No pilot row can satisfy a G6, STAB, NUL or
  COMP lookup, and G6 re-measures x101 and x102 itself.
- **Output** (informational, never quoted; CLAUDE.md §7):
  - from the leg's journal, T_corun = Σ (end_utc − start_utc) over co-run slices, and T_excl the same over exclusive slices;
  - G6 estimate = (T_corun, T_excl) × 41/2;
  - written to `pilot/ESTIMATE.txt` with the journal's sha256.
- Steps: `hvb build` (idempotent; must name build 3eabb21723212e26), `hvb mode`, then `hvb run --leg PILOT2`, in its own
  store. No reader, condition or decision reads it. It may run any time before G6.

## M-17 Order (replaces D-14 steps 5-17 for what remains; DECL:1700-1717)

1. The settler freezes this file.
2. `hvb build` (idempotent) in the store; BINARIES.json byte-equal to the old store's (M-1), else STOP.
3. `hvb mode` in the store. Commit `legs/MODE.sha256`. `mode_ea_check.py` rc 0. P4 (A-2) and P13 (M-6) go into
   PREMISES-RESOLVED.
4. Re-record and re-commit the six precondition records (M-8). Re-run `hvb rehearse` and commit its record.
5. The P18C observation (A-3 (iii)): P18-corpus into PREMISES-RESOLVED. P14 branch (k) into PREMISES-RESOLVED (A-4).
6. The owed instruments of M-14 that steps 7-9 need, committed and rehearsed.
7. The pilot (M-16), any time before step 9.
8. FREEZE.json by `legs/freeze_write.py`, committed (M-7).
9. H5 and H5R, then RUNNER-NLP5 rc 0 (M-5). The LANE-NLP5 cross-lane check, recorded (A-6); false → the round stops (PRE
   false). Then G6: kit TRAIN/CAP plus I-25 NLP5 on the corpus-lane build, the view, `g6_input_check.py`, power.py,
   `gate-QPD/G6.md`, `hvb bind K`.
10. ER, ERN, ERT, ERP, CERT-QB; `hvb read` V2-QB and its `corun_nr.py` pass-through (byte-equal, M-2 F1); false = STOP
    (M-10).
11. EA, EAN, EAT, PILOT, CERT (QPD arms).
12. N-CAP (owed instruments, reach diag builds), then N0/N1.
13. N-R.
14. Q.
15. NUL, STAB.
16. COMP-QP.
17. EP.
18. Readers (with M-2's walls check), `corun_nr.py` (the filtered artifacts, M-2 F1/F2; N-CAP's record is taken from
    `NCAP-POP.json` at step 12, which therefore runs `corun_nr.py` on EA/EAN first), `srank_xcheck.py`, the budget reader
    (M-3), decide on the `filtered/` verdict files only.
19. After `SHIP-*` only: M-15 in this order: render, freeze, the LAND leg, the walls budget on LAND (`journal_read.py
    budget`, > 60 = STOP 9), `corun_nr.py` on LAND-ID (F3), `land_check.py`, I-27 where D-2.5 case 2 applies, then CI.

GEN is STOPPED (M-13).

## M-18 The round.toml edit (one edit relative to bc21c4052)

One batched edit, committed in the same commit as this file:
- **Header block.** It names this file, lists what the edit does, and says it is not "mechanics only".
- **`[round] id`** `2026-12-qpd` → `2026-12-qpd-x` (M-1).
- **`[[precondition]] LANE-NLP5`** (kind external, `legs/nlp5_lane_check.py`, nonvac compared_cells) added (A-6).
- **Legs ER, ERN, ERT, ERP and CERT-QB** added before EA; CERT-QB `of_legs = ["ER", "ERN", "ERT", "ERP"]` (M-10).
- **CERT.** `arms` = the six QPD arms; `of_legs = ["EA", "EAN", "EAT", "PILOT"]` (M-10).
- **G6.** Corpora drop `qpd-stabe-nlp@1`; its role names the corpus-lane build (M-5).
- **H5 and H5R.** H5's role and H5R's producer comment name the runner check and the corpus-lane build (M-5, S3).
- **V2-QB** reads CERT-QB (M-10).
- **The `[[condition]] LANE-NLP5`** (`row_identity` H5R/H5) is renamed **RUNNER-NLP5**, its params unchanged (M-5).

Byte-identical to bc21c4052: arms, corpora, members, the exclude list, the binding, the other eight preconditions, every
other leg, every other condition's test and params, and the whole decision block, including the FWER terms. Checked with
`diff` of the decision section: identical.
- `hvb check` rc 0 (`legs/interp/hvb-check-exec.log`): decision 21 inputs, 11 rows, FWER bound 0.05 (unchanged).
  `hvb render` regenerated `round-render.md`. Both run from KIT with the pinned interpreter.
- before (bc21c4052): config_sha256 `0294e4347a2cfec3e900cb50b9438ead84599d772a3d86815071adb3c1742921`, raw
  `e945bf44c509d9299f73a75795b372298f1070cbec0c8f6bcfc0ec279a24e5d1`
- after: config_sha256 `b95e1df754568e36ed78a0925ae6f64d74b062f215d8c6ec99fe27904b1ed3ed`, raw
  `4d0f6adbb0fc06f29d0369278dcff28b70c849415cef473ce4b455bc47a314b3`
- (r1's intermediate edit, 0b5bc806…, is superseded and never governed anything.)

---

## Review response (Codex review of r1, 2026-12-03, as ruled by the settler)

| id | finding | resolved in |
|---|---|---|
| B1 | both-arm co-run walls became admissible through solo results | M-2: frozen classes from the journal; non-empty case by the owed filter `legs/corun_nr.py` (C751-1); M-14 row. Re-review: co-run wall = POOL-phase wall only, pool-error→solo-wall→exclusive classified (Terms, A-7, M-2, M-3; C752-N1); filtered artifacts F1/F2/F3 are the sole inputs of decide, N-CAP and LAND, with self-checks and mutation cases m1-m6 (M-2; C752-N2) |
| B2 | 60-cap per (arm, leg); both-arm re-runs counted | M-3: one cap per declared leg over the frozen re-run set; CORUN-NR re-runs logged, not counted (supersedes C748-3). Re-review: LAND's cap enforced by a fail-closed budget read after LAND, before `land_check.py`/I-27/CI (M-3, M-15, M-17 step 19; C752-N4) |
| B3 | QB's STAB/NUL NLP5 rows are not its G6 rows | A-5 (substantive amendment, disclosed) |
| B4 | certificates omitted the @t rows | M-10; round.toml CERT-QB and CERT `of_legs` (M-18) |
| B5 | X-11 waived STOP 13 | A-1 (substantive amendment of the base-move rule; both commits verified CLAUDE.md-only) |
| B6 | P4's STOP timing changed | A-2 (amendment; five stage-2 legs disclosed; P4 by `hvb mode` before any further leg; records re-committed, M-8) |
| B7 | NLP5-LANE was undeclared | A-6 (LANE-NLP5 keeps its id, now a recorded precondition; decision table unchanged); M-5 (RUNNER-NLP5 preflight) |
| B8 | P18 observation replaced by structural argument | A-3 (amendment: (i) i19 observation, (ii) rehearsal faults, (iii) real corpus-lane reproduced wall; no corpus normal-wall replacing row, disclosed) |
| B9 | no FREEZE writer; absence not fail-closed | M-7 (writer + preflight refusal); M-14 rows |
| B10 | records cannot be re-recorded in the old store | M-1 (fresh store `2026-12-qpd-x`, kit-verified), M-8 |
| B11 | LAND round selectable after results | M-15 (template, substitution table, renderer committed; six `hvb check` rc 0). Re-review: the false "exact outside only…" claim corrected (the kit drops declared extras); `land_check.py` compares status and every counter incl. the 14 `qpd.*` itself, (b) and (d) (C752-N3); LAND-ID read through the filter (F3, C752-N2); walls budget (C752-N4) |
| B12 | P14 branch (k) turned a STOP into RESOLVED | A-4 (amendment, disclosed as replacing frozen mixed → STOP) |
| S1 | MODE called dump-only | M-6 (probe solves disclosed: the cell, the arms, names only) |
| S2 | pilot config not committed | M-16; `pilot/round.toml` (`hvb check` rc 0, `pilot/hvb-check.log`) |
| S3 | stale lane comments, "pending ruling" | M-5; round.toml header, H5R comment, G6 role (M-18) |
| N1 | provenance header "from the child environment" | A-4 (header written by the kit; independently consistent with the closed child env) |

## Settler rulings applied

- **C748-1** (NLP5 lane, option (a)): M-5 and A-6. G6's NLP5 and H5R run through I-25 on QB's corpus-lane build; F3's i19
  fallback is withdrawn.
- **C748-2** (N-R pdiv cells, option (a)): A-8.
- **C748-3** (both-arm re-runs count toward 60): **superseded** by the ruling on B2 (M-3).
- **C748-4** (co-run errors): A-7.
- **Rulings on the review of r1** (2026-12-03): B1-B12, S1-S3 and N1, as mapped above. The amendment/mechanics restructure
  and the blindness standard are in the header.

## Rulings on the open items of r2 (C751, 2026-12-03)

1. B1 non-empty case: option (b), the filter `legs/corun_nr.py` (M-2, M-14); kit rider for a co-run wall class.
2. B8 (ii): accepted with the disclosure (A-3); kit rider for a "reached exclusive re-run replaces a co-run wall" fault.
3. B2 granularity: one cap per D-7 row; D-8 governs over D-14's per-arm listing (M-3).
4. A-1 path list gains `dep/` and `.gitmodules`; re-verified against origin/m8 (A-1).
5. LAND re-measurement accepted, conditional on exact counter/status equality in `land_check.py` (M-15).

## Rulings on the re-review (C752, 2026-12-03)

The Codex scoped re-review of r2 (2026-12-03) left five blockers; the settler ruled each, and r3 folds them.

| ruling | what | where |
|---|---|---|
| N1 | "co-run wall" = the POOL-phase wall transition only (`store/journal.py:149`), told from the solo wall (`:153`) by the Attempt's `phase`; pool-error→solo-wall→exclusive is not a co-run wall, never forces NOT-REACHED, its exclusive result governs and counts toward the cap | Terms; A-7; M-2 (outcome rule, `corun_nr.py`, mutation cases m4, m5); M-3 |
| N2 | the filtered artifacts are the sole inputs of decide, the certificate reads and the LAND checks: F1 standard conditions, F2 `NCAP-POP.json` → N-CAP's ExternalResult, F3 LAND-ID; mechanism = decide's own validation functions (no kit change; kit-internal sentinels used, disclosed); mutation cases m1-m3, m6 | M-2 (contract); M-14; M-15; M-17 steps 10, 12, 18, 19 |
| N3 | `land_check.py` itself compares landing vs re-measured shipping exactly on status and every counter incl. the 14 `qpd.*` extras, besides shipping vs decision rows; the "exact outside only…" claim corrected | M-15 (a), (b), (d); M-14 |
| N4 | fail-closed walls-budget read after LAND, before `land_check.py`/I-27/CI; > 60 on the LAND D-7 row = STOP 9 | M-3; M-15; M-17 step 19 |
| N5 | H0/P are the cross-lane controls; X1/X2 cross-lane equivalence untested (same corpus-lane binary), disclosed; "detects any cross-lane difference" removed; blindness re-argued; no build added | A-8 |

No item is open.

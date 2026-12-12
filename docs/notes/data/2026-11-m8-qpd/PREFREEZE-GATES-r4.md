# PREFREEZE-GATES r4: R re-pointed to QB; G1 re-read at QB; G6 population and input checks

> **Status: FROZEN 2026-11-30 at stage 1 (bars and instrument specs); stage-2 instruments per D-3. Review chain: Codex REWORK, FREEZE-WITH-RIDERS, settler verification.** Frozen together with `DECLARATION-QPD.md` (this directory) by one settler
> commit (DECLARATION-QPD section D-3, stage 1). No G1-B or G6 row may be produced before that commit.

Follows `PREFREEZE-GATES.md` (qpd 846377366, blob 460f0ffcb7a876acc009b3ee6de1048a62e1533b), `-r2` (blob
274c007eb78cababca9fa6cc30f2f3e97f997a35) and `-r3` (blob 0e5ea655575e5ee0736e5716ba71504a5194a3a3). They stay in force
except as stated here. Those three files, `readings/stabe-cells.txt` (blob ec8bc88eae015e4de7c1fde27d6ddf9118a8a877),
`readings/G1.txt` (blob 26ec7befd25ec9613ad610305eda051e605b79bd) and `tools/` (power.py blob
335aa1d63add98ca138957ec127d8bd710c236ce, band.py, calib_extra.py, g1_control.py, runcells2.py blob
64f99796bdab704178b6ede4c95ff4853957a666, tasks_pdiv26.tsv blob d214416a660b71e1d1bdba2c3277adfcf6f9a220,
tasks_nlp5_x.tsv blob a2508b8b33e49794fd80dc313c1f8006665776a3) live on branch `qpd` at 846377366. They are imported
into this directory byte for byte, and the blob shas checked, as part of the stage-1 freeze commit. **No G6 row exists.
No G1 row has been taken at QB.** Written 2026-11-30, after the QPC verdict (QPC-C1 shipped alone, m8 191b6d310) and the
polish fix (m8 f02e11035). Premise tags as in the header of DECLARATION-QPD.

## r4-0 The G4 population: what was run, and what governs

`PREFREEZE-GATES.md` section G4.1 describes NLP-46 as "46 problems × {default, sqp-qn}", which reads as 92 cells. That
wording is wrong. The facts, from the record on branch `qpd`:
- **G4 itself was never run. Its row count is 0.** G3 failed its bar 7 and CANON was dropped (`readings/G3.txt`,
  ae3fd1866), so C3-CANON (G4) had nothing to project and was closed without a reading (r4-1 below: moot or closed,
  C603, C608).
- The G4.1 cell set as actually executed is the member-0 task list `tools/tasks_m0.tsv` (afa9c14f2): **760 tasks =
  714 TRAIN/CAP cells + 46 NLP-46 cells (23 problems × {default, sqp-qn})**. G5 ran "the G4.1 cells" on it
  (`readings/G5.txt`, 5622af325, diagnostic branch `qpd-dep`, never pushed): 760 tasks, 753 read, 7 NLP-46 cells
  wall-truncated and reported as timeouts.
- NLP-46 is therefore 46 cells, as DECLARATION-QPD D-4 freezes it.

**The erroneous "46 problems × {default, sqp-qn}" wording neither governs this round nor contributes evidence to it.**
No G4 reading exists to contribute; G5's reading is not an input to any bar of DECLARATION-QPD; and wherever an NLP-46
count enters this round, DECLARATION-QPD D-4 (46 cells) governs. The earlier file stays unedited, as a frozen file
must; this paragraph is the correction.

## r4-1 R is QB (ruling C620 R-1, R-3)

Every gate reading still to be taken (G1-B below, G6) uses **R := QB**, the base arm of DECLARATION-QPD section D-2:
origin/m8 at the arm-pin event (f02e11035 expected), with the QPD commits absent. Its pin rule is D-2's. f0ba4e101 (QPC's
frozen head, which carries C2) is kept only as the record of the gate readings already taken (G1, G3 and G5; no G4
reading exists, r4-0). Those readings are not re-taken. Their marking (GATE- or PATH-DEPENDENT) is unchanged. G2, G3, G4 and G5 are moot or closed (C603, C608).

## r4-2 G1-B: the calibration re-read at QB (ruling C620 R-2, extended)

**Why.** C620 R-2 makes the constants stand if the G1 readings at the two ends of the bracket stand: m8 (the provisional
pdiv reading at 99712ec32) and the QPC head (G1 r6 at f0ba4e101). Both stood [offline, G1.txt under r3]. QB also carries
the polish fix (f02e11035), which neither end of the bracket carries. The polish fix's corpus reach was measured on
TRAIN-238 member 0 only (0 stale-face entries, C660) [offline]. Its reach on the 26 pdiv cells is not measured. So the
bracket does not cover QB.

**Rule.**
1. Run: `tools/tasks_pdiv26.tsv` (104 rows) on QB + the pdiv diagnostic commits (a70c79e34, 1b3b5e06d, c3b4b8f1d,
   964ea80ec, 10f0b4699, fd8fb73f7, cherry-picked onto a local branch made from QB; never pushed), i19 harness 56fa03f,
   `tools/runcells2.py` through `legs/runcells_qpd.sh` (DECLARATION-QPD I-25), diagnostic lines on, as in G1.1, under
   the closed environment profiles of DECLARATION-QPD D-2.4.1 (`PDIV-DIAG` for H0 and P, `PDIV-DIAG-SEED-1` and `-2`
   for X1 and X2; nothing else is accepted, and the selected profile is recorded in `RUN.prov`). Run
   `g1b`. That binary is the diagnostic binary `QB+pdiv6` of DECLARATION-QPD D-2.4: it is recorded by its own `diag`
   line (base QB, the six patches in this order, derived tree, binary hash, flags, permitted diagnostic columns), its
   rows are pinned to that record, and it is never stamped as QB.
2. Control (else VOID, which is a STOP; this is D-2.4's pdiv reproduction control): the G1.2 comparison with the r3
   three-key exclusion, run `g1b` against QB's
   non-diagnostic i19 lane (run `g1bR`, H0 and P rows, profile `PROD-R`) and against the diagnostic build with only
   `HVEN_PDIV_X0_SEED` set (run `g1bS`, X1 and X2 rows, profiles `PDIV-SEEDONLY-1` and `-2`: the two logging variables
   empty, the seed set). The three excluded keys are the closed `diag_columns` of DECLARATION-QPD D-2.4.1.
3. Readers `tools/band.py` and `tools/calib_extra.py` (qpd 846377366 blobs). Then the G1.4 stand rule against the
   frozen constants: κ_H 3.16e-4, η 1.78e-6, δ_m 3.16e-4·otol. Also η_d 1.78e-6 and τ_d 1e-20 must equal the
   calib_extra rule picks, or lie one grid step from them.
4. **Bar.** Every constant stands. A constant that does not stand is a **STOP**. It is never re-derived inside this
   round. The constants are compiled into the QPD head, so a new value is a design amendment and a successor round.
5. R1b's G1.5 share (≥ 0.5% of drops) is re-read and reported. Below 0.5% is a STOP for a settler ruling on R1b.
6. Instrument: `legs/g1b_read.py` (DECLARATION-QPD D-6, I-19). It wraps the three committed tools and applies items 2-5
   and the reader rules of DECLARATION-QPD D-6.1. A wall in any of the three runs is handled by D-8 (I-21). Marking:
   PATH-DEPENDENT.

## r4-3 G6 at QB

G6 stands as written in PREFREEZE-GATES.md section G6, with these changes. All of them are made before any G6 row.

1. **Arm.** G6.1's "R's ens lane" is QB's lane (DECLARATION-QPD D-2), on the harness of D-2. Rows are named
   `QB@x<seed>`, x101..x141. `tools/power.py` hard-codes `R@x%d` (line 31). It is NOT edited. Instead, the stage-2
   wrapper `legs/g6_run.sh` presents QB's rows under the name power.py reads: a read-only symlinked view root whose arm
   directories `R@x<seed>` resolve to the store's `QB@x<seed>`. The view is built by the wrapper, and checked by
   `legs/g6_input_check.py` before power.py runs.
2. **Population: the five spike-touched cells are excluded** (ruling C638: spike cells are excluded from every gate bar).
   The cells are TRAIN-238 CRESC100 default, TRAIN-238 CRESC50 sqp-qn, CAP-238-01 DEMBO7 sqp-qn, NLP-46 BRITGAS default
   and NLP-46 STEENBRE default. Their five lines are OMITTED from a derived list `readings/stabe-cells-r4.txt` (714
   lines), written by the committed script `legs/stabe_r4.py` from stabe-cells.txt (719 lines). The lines are omitted,
   not relabelled. Reason: power.py treats every list line whose first token is not `STAB-E` as COMPLEMENT (power.py
   lines 135-138), so a relabelled line would move a spike cell into the complement. The other cells of those five
   names stay in the population. QB's rows for the five cells are still produced and reported. power.py no longer
   requires them, because its `load_rows` checks list cells only (lines 49-52). So `g6_input_check.py` requires them
   instead: 41 rows each, item 4.
3. **Walls.** power.py maps a row without `CELL_END` (runcells2) or with `ended` false (store) to class F (lines 15-17).
   G6 has one arm only, so "NOT-REACHED" (a wall on every arm of a comparison) cannot arise. Every QB `dnf_wall` row
   among the G6 rows is re-run alone, `box-lane --exclusive`, under the same wall, by `legs/wall_rerun.sh`
   (DECLARATION-QPD D-8), into the re-run store and mapping file of DECLARATION-QPD D-5.1 (P18, resolved by observation
   before G6's stage-2 commit; unresolved is a STOP). If the re-run reaches a status, that solo row replaces the co-run
   row: `g6_run.sh` builds the view's arm files as derived copies with the mapped rows substituted (sha256 of each
   derived file recorded); the co-run store is never edited, and both rows are kept in the record. If it walls again, the row stays and is class F: it is QB's own outcome under the declared wall, as
   power.py reads it. `g6_input_check.py` refuses (rc 2) a view with any `dnf_wall` row that lacks a solo re-run record.
4. **Input check (before power.py; any rc other than 0 is a STOP).** `legs/g6_input_check.py` applies the store rules
   of DECLARATION-QPD D-6.1 (R-SELF, R-NAMES, R-ROOT, R-PIN against QB's BINARIES line, R-PROV, R-SCHEMA against
   `COLUMNS-QB-*.txt`, R-COUNT 714 TRAIN/CAP cells × 41 seeds, R-ERR). Then the five NLP-46 pdiv cells × 41 `.row` files:
   every file holds `CELL_END`, `threw=0` and a status other than `error`, and carries QB's pin. Then the wall rule of
   item 3. Then `stabe-cells-r4.txt`: exactly 714 lines, equal to stabe-cells.txt minus exactly the five item-2 lines;
   its sha256 must equal the one committed with `stabe_r4.py`'s rehearsal.
5. **Decision.** Unchanged (G6.7). G6's improvement power is computed at α = 0.05 (G6.4), which is the level of QP's
   G-STAB-I test in DECLARATION-QPD D-9.3/D-9.8; no power is computed for the leave-one-out arms' second-stage level
   0.0125. The rule: K is the smallest grid value with min over (a), (b), (c) of the improvement power
   ≥ 0.8. At that K, the complement power under (d) must be ≥ 0.8. Otherwise K is raised. If either fails at K = 41,
   the stability claim is EXPLORATORY and no improvement-gated ship is possible (DECLARATION-QPD D-9.3 then reaches
   rule 4 only). Also reported, as G6.7 lists: the held-out improvement power and the null rejection rate at K. The
   reading, K, and power.py's full output go to `gate-QPD/G6.md`, committed before any arm's STAB-E row. **They never go
   into DECLARATION-QPD.** K is a mechanical output of a frozen rule. It is not a placeholder filled from a row.
6. **Marking.** PATH-DEPENDENT. The QPC-S re-check of G6.8 does not apply: QPC-S has not landed, and QB is the landing
   base (DECLARATION-QPD D-2). If QPC-S lands first, D-2's pin rule applies, and nothing of r4 has run.

## r4-4 Order

Stage-1 freeze (this file and DECLARATION-QPD) → arms pinned (D-2) → stage 2 for G1-B → G1-B → stage 2 for G6 →
QB's G6 rows (co-run, D-11) → wall re-runs → `g6_input_check.py` → power.py → `gate-QPD/G6.md` committed → the
declaration's corpus legs.

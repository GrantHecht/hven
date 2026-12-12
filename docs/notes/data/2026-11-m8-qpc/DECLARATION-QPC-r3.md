# DECLARATION-QPC-r3 -- successor to DECLARATION-QPC-r2, answering the 2026-11-27 N2 STOP (QPC, 11 differences)

> Successor to DECLARATION-QPC-r2 (committed c785362d0), committed before any row it governs, by settler ruling (the r3 rules (a)-(e)
> below are the settler's, binding). **Everything in DECLARATION-QPC and DECLARATION-QPC-r2 stands except the items below.** r2 stays
> frozen; its N2 record files stay (`gate-QPC/N2/N2-QPC.txt` = the r2 run; the run-1 file is restored to `gate-QPC/N2/run1/` from
> commit ca37fe42b; the read-only diagnosis outputs are copied to `gate-QPC/N2/r2/`). NO criterion, bar, ship rule (section 5), corpus,
> cell list, binary, arm, freeze file or mover rule changes. The member-0 development rows (the r2 DEV store) are valid and are kept.
>
> Premise tags below: **[offline]** = read from the r2 DEV store / diagnosis, no production run yet; **[production]** = a row or leg
> that exists as a governed result. Every numeric premise is tagged; nothing here is a production premise except where stated.

## What the STOP was

N2 QPC (r2 comparer `legs/n2_qpc.py`) stopped with 11 differences [offline: `.scratch/n2diag/N2-QPC-C1.txt`, `N2-QPC-C2.txt` and the
r2 file]:

* **10 cells where both H0 and the arm are `dnf_wall` (300 s cap) and neither side has a counters row**: BIGBANK sqp-qn, MSS2 default,
  MSS3 default and sqp-qn, READING8 default and sqp-qn, TAX213322 default and sqp-qn, TAX53322 default and sqp-qn. `n2_qpc.py` lines 47-50
  turn a missing arm counters row into a DIFF. That contradicts the harness's own rule (A10, `tu/i19_run.py` `load_arm_data`, lines
  577-588: a `dnf_wall` row has no counters row; it is NOT-REACHED, "no side column is read or zero-filled").
* **1 cell, NLP-46 YORKNET sqp-qn**: H0 = `error`/`numerical_error` at 113.2 s; QPC and QPC-C2 are `dnf_wall` at 300 s, in both the
  co-run tier (row flagged_for_solo by the harness and superseded) and the exclusive re-run; QPC-C1 is identical to H0 [offline, DEV
  store: H0 row `exclusive-f8904901`, QPC `corun-62b0156f` (superseded) + `exclusive-2e8f09a6`].

## r3-1 The comparer: `legs/n2_qpc_r3.py` (new; `legs/n2_qpc.py` stays frozen)

Per cell, H0 against the arm's member-0 rows, in this order:

(a) **Both sides `dnf_wall` and no counters row on either side -> NOT-REACHED.** Outcome and status are compared (they must agree);
the cell is listed on a NOT-REACHED line, not as a DIFF; nothing is zero-filled. **A counters row present on one side only remains a DIFF**
(also if both are `dnf_wall`).

(b) **One side `dnf_wall`, the other reached (either direction) -> WALL CANDIDATE**, only with this corroboration, read raw from the
leg directories of the walled side: the harness's co-run row for the cell is `flagged_for_solo` in its header and named in that leg's
`superseded.txt` with outcome `dnf_wall`, AND a non-superseded exclusive-tier row for the cell has outcome `dnf_wall`. Without the
corroboration the cell is a DIFF. Then **one declared counter-reading diagnostic per affected arm**: that single cell solo under
`~/.local/bin/box-lane --exclusive`, **wall raised to 1200 s** (`--budget-wall-s 1200.0`; argv otherwise the one `i19_run.plan_legs`
builds; script `legs/n2_r3_diag.sh`, reader `legs/n2_r3_diag_read.py`), reading the two QPC counters (`converged_refinement_arms`,
`certificate_gate_refusals`). Verdicts, **declared here before the diagnostic runs**:

* either counter > 0 -> **MOVER**, listed with both counters (a declared mover, as in DECLARATION-QPC section 6);
* still `dnf_wall` at 1200 s -> **MOVER, counters unobservable** (no counters row exists; nothing is zero-filled; disclosed in every
  report that lists the cell; never silently exempt);
* reached, both counters 0, and the row differs from H0 (the harness's `compare_arm_rows`, with `budget_wall_s` added to the allowed
  differing columns because the diagnostic's own cap is 1200 by declaration) -> **STOP**;
* reached, both counters 0, and the row agrees with H0 -> **IDENTICAL**: the original 300 s wall was a wall artifact, the cell is not a
  mover (this case completes the ruling's table; it is the only one the settler's text left implicit and it is declared here, now).

The N2 driver passes an arm with wall candidates only if that arm's `gate-QPC/N2/r3/diag/<arm>.verdict` exists and reads MOVER,
MOVER-COUNTERS-UNOBSERVABLE or IDENTICAL.

(c) Rule 4 of the comparer is the r2 rule unchanged: an arm side row lacking the QPC counters is a DIFF; either counter > 0 is a declared
mover; otherwise the harness's `compare_arm_rows` (counters and statuses exact, measure columns by the near-ulp gate; `wall_s` and
`options_digest` excepted; the only arm-only side columns the two QPC counters). Cells on one side only, an incomplete corpus: DIFF. An
empty or missing arm store FAILS CLOSED (rc 2). rc 0 iff no DIFF.

## r3-2 Runner glue (recorded in `gate-QPC/DEVIATIONS.md` item 14)

`driverX.sh` N2 block: runs `n2_qpc_r3.py`; prints **every** output line of the comparer (the `tail -3` is gone; the NOT-REACHED
per-cell lines go to the evidence file only, the rest to the log); writes to `gate-QPC/N2/r3/` (r2's N2 files are never overwritten);
checks the diagnostic verdict. `env.sh` `gcommit`: pushes only when `QPC_NO_PUSH` is unset (this round does not push).

## r3-3 Rehearsal (required before this file is frozen; process rule C622)

`legs/n2_qpc_r3.py` was run read-only on the r2 DEV store for QPC, QPC-C1, QPC-C2, and on synthetic bad/edge stores built as
copies (`legs/n2_qpc_r3_rehearsal.py`): both sides dnf_wall; both dnf_wall with a counters row on one side; arm-only dnf_wall
(corroborated and not); H0-only dnf_wall (corroborated and not); counters rows lacking the QPC columns; both dnf_wall with a status
disagreement; empty and missing arm store; a cell missing on the arm side. Expected on the real rows [offline premise, from the
diagnosis]: QPC = 10 NOT-REACHED / 1 wall candidate / 40 movers / 0 other; QPC-C1 = 10 / 0 / 2 / 0; QPC-C2 = 10 / 1 / 40 / 0. The diagnostic reader was rehearsed the same way (`legs/n2_r3_diag_read_rehearsal.py`: still walled; reached identical; counter > 0; reached
and differing; a blank/absent counter; an empty directory). The rehearsal found one gap in the scripts (a blank counter cell crashed the
int conversion instead of failing closed); both scripts now treat a blank or absent counter as missing (never 0) and every rehearsal was
re-run on the fixed scripts. Any other result STOPS and the rule is not adjusted to fit. The result is in `gate-QPC/N2/r3/rehearsal/` (committed separately, before the
diagnostic).

## r3-4 Disclosures

* **The rule was written after these rows were seen.** The 11 differences are the rows that motivated it. The defence is not that
  the rule is neutral to them: it is that (a) is derived mechanically from the harness's own A10 rule (a `dnf_wall` row has no counters
  row and is NOT-REACHED, never zero-filled) and from this declaration's own section 6 co-run protocol (a co-run `dnf_wall` or `error`
  row is discarded and re-run solo; wall-dependent statuses are not scheduling-invariant), not from anything particular to these cells.
* **YORKNET is resolved by reading counters, not by exemption.** If the diagnostic cannot read them (still walled at 1200 s), the cell is
  reported as "mover, counters unobservable"; if it reads zero counters and still differs, the round STOPS.
* Neither side of a NOT-REACHED pair is ever claimed "equal" in the work sense: they share an outcome only (cap reached at 300 s), and no
  solver status or counter is attributed to either.
* The diagnostic's 1200 s is a declared deviation from the 300 s cap of every other cell; its row is a diagnostic, not an N2 member row,
  and is never written into a store.
* Time estimate for the diagnostic: two cells, at most 2 x 1200 s [offline estimate; an upper bound].

## r3-5 Order

Commit this file, the comparer, the diagnostic scripts, the rehearsal script and the glue -> rehearsal evidence commit -> YORKNET
diagnostic (QPC, QPC-C2; one exclusive acquisition) -> diagnostic evidence commit -> N2 under r3 x3 -> P-GATES -> E-A x3 and what
follows, exactly as r2 section r2-6 and DECLARATION-QPC section 6 declare them, through the existing drivers/glue adapted only as r3-2.

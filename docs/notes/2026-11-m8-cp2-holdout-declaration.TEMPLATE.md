# CP-2 HOLDOUT DECLARATION -- TEMPLATE (UNFILLED; NOT APPROVED; NOT A DECLARATION)

This file is a template. It is not a declaration until every `<<UNFILLED: ...>>` field is replaced,
it is committed, and the owner has approved it (G-HOLDOUT, a per-declaration approval; brief Q3).
It must be copied to `docs/notes/2026-11-m8-cp2-holdout-declaration.md` and filled there; this
template stays as is. No HOLDOUT cell has been built, decoded, run or read for this template.

Authority: brief §2 CP-2, §3 exit criterion 10, §0 TRAIN/HOLDOUT, CP-3 (CP-3 reuses these rows; no
second HOLDOUT run). Comparison rule: `docs/notes/2026-11-m8-cp1-accuracy-rule.md` (`cp1-v3`),
section 10. Revised for `cp1-v3` on 2026-12-11: the 60-problem HOLDOUT (owner decision D1), the
reading relabelled "the M8 solver changes generalize" (D11), TRAIN first then HOLDOUT (D10), fully
serialized timing (D15), and the harness's approved-run header fields. Amended the same day for the
milestone split: the HOLDOUT is read in **M8.5**, against the **M8.5 freeze commit (tag `v0.2.1`)**; the
reading's label stays "the M8 solver changes generalize".

## 1. Machine-checked header (the harness's approved-run path and the CP-3 generator read these lines)

The harness reads this file **only from git** (`git cat-file`), never from a working tree, at the
commit named on its command line. Two commits are involved: the BODY commit, which contains the
filled file with `declaration.status: COMMITTED`, `declaration.commit: PENDING` and
`approval.status: PENDING`; and the APPROVAL
commit, a descendant of the body commit, which changes only the `declaration.commit` and `approval.*`
lines (to the body commit's sha and to `APPROVED`, by, date). The harness runs only against the
approval commit, refuses if the file at the approval commit differs from the file at the body commit
in any other line, and refuses if `approval.status` is not `APPROVED` in the committed bytes.

```
declaration.id:            cp2-holdout-read
declaration.status:        <<UNFILLED: COMMITTED>>
declaration.commit:        <<UNFILLED: PENDING in the body commit; the body commit's 40-hex sha in the approval commit>>
declaration.path:          docs/notes/2026-11-m8-cp2-holdout-declaration.md
approval.status:           <<UNFILLED: PENDING in the body commit; APPROVED or REFUSED in the approval commit>>
approval.by:               <<UNFILLED: owner>>
approval.date_utc:         <<UNFILLED: YYYY-MM-DD>>
approval.scope:            this declaration only; not a pre-authorization (brief Q3)
accuracy_rule:             cp1-v3
run.count_authorized:      1
freeze.hven_commit:        <<UNFILLED: 40-hex sha of the M8.5 freeze commit (tag v0.2.1)>>
older_pin.hven_commit:     <<UNFILLED: 40-hex sha of the TU-1 declaration's pin (0ee37c2c...)>>
harness.commit:            <<UNFILLED: 40-hex hven-bench sha the campaign runs from>>
cells.count:               360
cells.list_path:           <<UNFILLED: path of the cell list in the harness repository at harness.commit>>
cells.list_sha256:         <<UNFILLED: sha256 of the cell list of section 2b, as committed>>
```

A file with any `<<UNFILLED` left, or `approval.status` other than `APPROVED` in the approval commit,
is refused by every script that could read or run a HOLDOUT cell. Before the owner opens the
harness's real-cell guard, every real HOLDOUT cell is refused even with an approved declaration.

## 2. What is read, and at which pin

| field | value |
|---|---|
| hven pin (the M8.5 freeze, tag `v0.2.1`) | <<UNFILLED: sha, from the M8.5 freeze declaration; equals `freeze.hven_commit`>> |
| M8.5 freeze declaration | <<UNFILLED: path + sha256>> |
| harness commit and pin file | <<UNFILLED: hven-bench sha (equals `harness.commit`); cmake/hven_pin.cmake sha256>> |
| toolchain / host / date | <<UNFILLED: stamp, CLAUDE.md §7>> |
| comparison lanes | hven-ipm, hven-sqp, ipopt, snopt (all four, at the freeze pin) |
| older-pin arm | hven-ipm and hven-sqp at `older_pin.hven_commit` (the shipped defaults at the TU-1 declaration's pin: post-PF, post-AP-2, pre-TU-2): <<UNFILLED: the arm's options digests>> |
| options labels | <<UNFILLED: the lane options as frozen by TU-4, per lane; options-dump digests>> |
| budgets | the `cp1-v3` section 6 wall ceilings (HS 600 s, CUTEst-NLP 300 s, small-dense 300 s); iteration ceilings as frozen; must equal the TRAIN campaign's: <<UNFILLED: resolved values per lane>> |
| MKL | `MKL_NUM_THREADS=1`, `OMP_NUM_THREADS=1`; serial, one solve alone on the machine (`cp1-v3` section 6) |
| sets | HS-27 HOLDOUT (6), CUTEst-NLP-35 HOLDOUT (12), CUTEst-small-dense v1 HOLDOUT (42): 60 problems, as assigned by the split pin at <<UNFILLED: sha256 of each set pin and of the split pin>> |
| small-dense HOLDOUT decode | <<UNFILLED: the fetch and decode command for the 42 small-dense HOLDOUT SIFs, run inside the campaign under this declaration, and the decoded-store digest>> |

### 2b. The cell list

<<UNFILLED: the path, in the harness repository at `harness.commit`, of the cell list generated from
the split pin (never typed by hand), one `<set>/<problem>/<lane>/<label>` cell id per line: 60 problems x
4 comparison lanes = 240 comparison cells, plus 60 problems x 2 older-pin lanes = 120 older-pin cells; 360
cells. Its path is `cells.list_path` and its sha256 `cells.list_sha256`.>>

## 3. One-time terms

- The HOLDOUT is read ONCE. A failed, killed or partial run is not retaken silently: it is reported,
  and any second read is a new declaration with a new owner approval (brief Q3). The harness records
  the consumption of this declaration and refuses a second campaign under it.
- Nothing is re-tuned, re-labelled or re-defaulted on what this read shows. Either verdict is reported.
- The rows are committed as frozen evidence beside their provenance stamp; CP-3 reuses them and takes
  no second HOLDOUT run.
- The run takes the box lock and runs serially (`cp1-v3` section 6). Owner of the run: <<UNFILLED>>.
- Deviations (a lane unavailable, a cell not runnable) are listed in the report as named gaps; an
  absent value is `UNOBSERVED`, never filled.

## 4. The pre-registered reading: "the M8 solver changes generalize" (do not edit on filling)

TU-2 adopted no default (no tuned default exists), so the reading tests M8's solver changes since the
TU-1 declaration's pin, all chosen on TRAIN (owner decision D11). The conditions are the brief's,
unchanged. For each hven engine, the M8 solver changes **generalize** if, on HOLDOUT, BOTH hold:

1. the engine at the M8.5 freeze commit (tag `v0.2.1`) does not lose a cell that the same engine at the older pin solves; and
2. it does not worsen the HOLDOUT shifted geometric mean of the primary counter by more than 10 %.

Otherwise they do not generalize. Either way the result is reported and nothing is re-tuned on it.
This is a same-engine comparison: its metric is a counter, not run time (`cp1-v3` section 5).

Fixed by this declaration before any row exists (fill, do not change after approval):

| parameter | value |
|---|---|
| primary counter | <<UNFILLED: one counter per engine (e.g. iterations; factorizations), per the TU-1 declaration; not run time>> |
| shift | <<UNFILLED: declared shift of the primary counter>> |
| counter DNF penalty | <<UNFILLED: ONE absolute value per counter, declared here; never the largest budget among arms>> |
| "solves a cell" | `outcome == optimal` under each arm's own natural tolerance (`cp1-v3` reading A); reading B is printed beside it |
| comparison | freeze-pin arm vs older-pin arm, same engine, same cells; ratio = freeze SGM / older SGM; worsens if ratio > 1.10 |
| engines the reading applies to | hven-ipm and hven-sqp, one verdict each |
| scope | the whole configuration at each pin, one verdict per engine (per-change readings would need reads that are not authorised) |

## 4b. Items fixed before the read (decision memo 2026-11-24, ruling C528; amended for `cp1-v3`)

G-HOLDOUT is signed only with all of these filled. They are fixed before any HOLDOUT row exists.

1. **Prior rulings, cited by version.** The comparison rule id (`cp1-v3`), the metric split, the
   classes (the TU-1 family table), the run-time protocol (serial, median of 3 on solved cells), the
   shifts (0.1 s headline; 1 s and 10 s sensitivity), and the 600 s penalty: <<UNFILLED: each cited as
   rule id + the sha of the file that holds it>>.
2. **Cell count, including the older-pin arm.** Sixty problems x four comparison lanes = 240 cells,
   plus the older-pin arm on BOTH hven engines (60 x 2 = 120 cells): **360 cells** in all. The reading
   of section 4 needs the older-pin arm; it is part of the read and is counted in it.
3. **One uniform declared penalty.** Every failed comparison cell is charged 600 s (`cp1-v3` section
   5); for the counter reading of section 4, the value in the table above. Never "the maximum budget
   over configs".
4. **TRAIN first, then one HOLDOUT campaign.** The TRAIN campaign at the freeze pin is complete,
   checked by the generator in dry-run mode, and committed before this campaign starts: <<UNFILLED:
   the TRAIN rows' commit and store-manifest sha256>>. "One run" means ONE CAMPAIGN for the HOLDOUT:
   all 360 cells, under one freeze pin (plus the older pin for its arm), one harness commit, one set of
   wall ceilings and one box, started and completed as a single declared unit, serially. The campaign
   is: <<UNFILLED: runner command (with the approved-run arguments), cell order, repetitions (median
   of 3 on solved comparison cells), and the box lane protocol>>.
5. **Abort protocol.** An infrastructure failure before any result row has been viewed (the box dies, a
   process is killed by the host, a disk fills) is not a read, and the campaign may restart from its
   first cell once, recorded in the consumption record. Anything else is a read: once a single result
   row has been viewed by anyone, the campaign cannot be restarted or repeated under this declaration.
   The viewing log is: <<UNFILLED: who may open the output directory, and how a first view is
   recorded>>.
6. **Leakage disclosure.** The artifact states, beside the held-out numbers: the hash split puts
   sibling problems on both sides (STEENBRF against STEENBR*, TAXR* against TAX*, ACOP* variants,
   ZAMB2-n, READING7, DALLASL, NET2, and the small-dense siblings as its pin lists them); the HS models
   are copied from hven's own test battery, so the six HS HOLDOUT problems are ones hven was developed
   against; M7 and M8 targeted TRAIN cells by name while the competitors run at defaults. HOLDOUT is a
   held-out set of instances, not independent instances. <<UNFILLED: any further leakage the declarer
   knows of>>
7. **Clean state.** The harness tree is clean, the comparison lanes are built at one sha (the freeze
   pin) and the older-pin arm at `older_pin.hven_commit`, each lane binary's sha256 recorded, and
   `allow_mixed_pins` is false in the store manifest except for the declared older-pin arm. The CP-3
   generator in FINAL mode refuses a dirty harness, an undeclared mixed-pin store, and a declaration not
   committed at its stated sha.
8. **Scope of the verdict.** One verdict per hven engine, on the whole configuration.
9. **Consequence.** If the verdict is "does not generalize": the frozen defaults ship, the verdict is
   printed in the comparison artifact, no generalization claim is made, and nothing is re-tuned
   (`cp1-v3` section 10). If it is "generalizes", the artifact says so under item 8's scope.

## 5. Outcome table (filled by the verdict script after the read, not by hand)

| engine | cells lost vs older pin | cells gained | SGM older | SGM freeze | ratio | verdict |
|---|---|---|---|---|---|---|
| hven-ipm | | | | | | |
| hven-sqp | | | | | | |

## 6. Sign-off

```
declared_by:      <<UNFILLED>>
reviewed_by:      <<UNFILLED>>
owner_approval:   <<UNFILLED: quote or ledger line reference>>
```

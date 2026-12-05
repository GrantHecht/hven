# RESULTS-QPC -- E-A ensemble, certificate leg (r4), readers and the DECLARATION-QPC section 5.3 decision

Source: the committed reader outputs (`gate-QPC/reads/`) and the harness store rows they were read from (`hven-bench-qpc/.scratch/qpc-store`, read-only; the store itself is
outside this repository). Certificate counts are cited from the committed `gate-QPC/reads/certs-QPC.log`, `certs-QPC-C1.log`, `certs-QPC-C2.log` (214 `CERT ... -> STATIONARY` entries each,
0 NOT STATIONARY); they were first quoted from the external `certificates.csv`, which is not a committed artifact. Declarations in force: DECLARATION-QPC, -r2, -r3, -r4, and
`gate-QPC/DEVIATIONS.md` item 16 (the audit-correction reader). Harness frozen at e806548; E-A and pilot rows untouched. **Superseded in part by the section "Audit corrections (r4 reader)" at the end; the
history of the original text is in git (634f5ea60).**

## Disclosure: run 1 and r4

Run 1 of the certificate leg STOPPED (rc 1, all three arms, 2026-11-29) on a harness fault, not on a certificate: `i19_run.py dump_point` wraps `box-lane --` in a 360 s
`subprocess` timeout, so lane-queue waiting counted against it, and the uncaught `TimeoutExpired` ended the leg; the driver mislabelled it "a false certificate". No certificate
was false in run 1. DECLARATION-QPC-r4 replaced ONLY the certificate leg (one lane acquisition per arm, a pass-through shim so the harness's timeout covers the solve only,
`CERT-NOT-READ` fail-closed labelling); the E-A members, pilots, readers and decision rule are exactly those declared. The four-case rehearsal (forced timeout,
planted NOT STATIONARY point, missing point file, 1181 s queue wait) is in `gate-QPC/rehearsal-r4/`; run-1 STOP logs in `gate-QPC/certs-run1/`; its 333 partial point files were
moved aside (`.scratch/qpcrun/certs-run1-partial/`), the real run started from cell 0 on all 214 cells per arm.

## Certificate counts (V2)

| arm | cells read | STATIONARY | NOT STATIONARY | not read | reproduced |
|---|---|---|---|---|---|
| QPC | 214 | 214 | 0 | 0 | 214 |
| QPC-C1 | 214 | 214 | 0 | 0 | 214 |
| QPC-C2 | 214 | 214 | 0 | 0 | 214 |

`V2_no_false_certificates = True` on every reader run (TRAIN and NLP-46) for all three arms.

## Reader and extra-reader results (each arm scored against R alone, section 5.2)

| condition | QPC | QPC-C1 | QPC-C2 |
|---|---|---|---|
| S1 robust loss, reader (TRAIN / NLP-46) | 1 (CAP-238-01 MATRIX2 sqp-qn) / 0 | 0 / 0 | 1 (MATRIX2) / 1 (NET3 default) |
| S1 robust loss, optimal+acceptable (qm) | 2 (MSS1 sqp-qn on TRAIN-238 and CAP-238-1) / 0 | 0 / 0 | 2 (MSS1) / 1 (NET3) |
| S2 pooled cost, no "-" family or pool (TRAIN / NLP-46) | ok / ok; median geomean LA 0.9752, 1.0196 | ok / ok; 1.0000, 1.0000 | ok / ok; 0.9752, 1.0000 |
| R1 tail guard | ok | ok | ok |
| sigma_p (pinned reader; superseded by the r4 reader, see Audit corrections) | ok | ok | NLP-46 FAILS |
| V-STAB (distinct names, both directions) | pass | pass | pass |
| V2 | pass | pass | pass |
| C1 / C2 exercised on stable-solved cells (power) | 0 / 12 (TRAIN), 0 / 0 (NLP-46) | 0 / 0 | 0 / 12, 0 / 0 |

The reader's own `Pass` line is False for all three arms. For QPC-C1 the only false condition is `cost_plus` (no net-win claim is made; section 5.2 says that line is not the verdict). It is NOT so for QPC and
QPC-C2: there `no_robust_loss` is also False (QPC: TRAIN/CAP; QPC-C2: both corpora), and for QPC-C2 `sigma_p` is also False on NLP-46 (nlp-x, sum p 15.333 against 16.000, below the 0.5 slack).
QM geomean (reported): QPC 0.9859 / 1.0137, QPC-C1 1.0000 / 1.0000, QPC-C2 0.9859 / 1.0000 (TRAIN / NLP-46). Refine-step deltas: `reads/qm-*.txt`. The `qm` extra reader exits 1 when it
lists optimal+acceptable robust losses (QPC TRAIN; QPC-C2 TRAIN and NLP-46); that is its result, not a fault. Earlier-leg figures (not re-run here): N0 differences 0 on all
arms (movers QPC 1, QPC-C1 1, QPC-C2 0), SENS-Q V-HONEST exceptions 0 on all arms (`gate-QPC/N0-*.log`, `Q-*.log`).

## NOT-REACHED (dnf_wall) cells, never counted

NLP-46, both H0 and the arms `dnf_wall` at the 300 s cap, no counters row on either side (r3-1a): BIGBANK sqp-qn; MSS2 default; MSS3 default and sqp-qn; READING8 default
and sqp-qn; TAX213322 default and sqp-qn; TAX53322 default and sqp-qn (10 cells; NOT-REACHED=10 in every NLP-46 reader class line). No certificate candidate is a `dnf_wall` row.

## Cost flag: YORKNET sqp-qn (informational, CLAUDE.md section 7)

NLP-46 YORKNET sqp-qn: H0 ends `numerical_error` at about 113 s; QPC and QPC-C2 end `numerical_error` at about 689 s, about 6x H0's wall time for the same failure status
(`certificate_gate_refusals = 22` on both, `gate-QPC/N2/r3/diag/`; the 300 s runs of the member rows were `dnf_wall`). QPC-C1 matches H0. Wall time is informational only; the cell is a
declared mover under r3. The reader shows YORKNET as GAINED (p 0 to 1/3, STATUS-UNSTABLE) for QPC and QPC-C2.

## Decision (section 5.3, in order)

1. QPC passes? NO. S1 fails: a robust loss on the reader (CAP-238-01 MATRIX2 sqp-qn, p 1 -> 1/2 on TRAIN/CAP) and two on the optimal+acceptable reading (MSS1 sqp-qn). The rule allows none.
2. Exactly one of QPC-C1, QPC-C2 passes? QPC-C2 fails S1 (MATRIX2; NET3 default on NLP-46; MSS1) and sigma_p on NLP-46. QPC-C1 passes every condition read from the E-A readers
   (S1 robust-loss on both readings, S2, R1, V-STAB, V2; its S1 per-family sigma on both readings was NOT evidenced by this original read and is supplied in the Audit corrections section) and the
   earlier-leg bars cited above. **Exactly one passes: VERDICT = QPC-C1 ships alone** (stands after the audit correction) (the shipping commit is the revert of the C2
   component, section 2). QPC and QPC-C2 do not ship.

Caveat stated plainly: QPC-C1 was exercised on 0 stable-solved cells of the ensemble (power table) and its stability classes are unchanged from R's (every class transition is R = arm, `reads/vstab-QPC-C1-{TRAIN,NLP46}.txt`; the rows themselves are NOT all identical, see the refine-counter differences below), so its pass
is a no-harm result on this ensemble, not evidence of benefit (stated exactly: the power read counted exercised cells on member 0 only, DECLARATION-QPC P-POWER, and `reads/qm-QPC-C1-TRAIN.txt` shows
non-zero C1 differences in the summed refine counters on TRAIN seed 5 (eqp_refine_steps +886, border_refine_steps +33, eqp_refine_iters -11); the pooled QM geomean is 1.0000 in every seed and the
reader found no cost, class or robust-loss difference; what was measured is therefore "no outcome or cost difference on the ensemble cells", not "C1 never executed"); its case rests on SENS-Q (A1/A4, V-HONEST 0 exceptions), as section 5.2 says. I did not re-derive the A1-A4, V-QP and
mutation bars here; they are in the earlier legs' own committed evidence.

## V-PDIV (leg D, reported only)

`maybe_launch_D` launched `driverD.sh` (pid 1136645) when QPC-C2's driver finished, per its declared terms; its output goes to `gate-QPC/D/` and `.scratch/qpcrun/logs/driverD.log` and is
not part of this verdict.

## Audit corrections (r4 reader)

An independent audit of the text above (634f5ea60) was accepted by the settler. Declared before any computation in `gate-QPC/DEVIATIONS.md` item 16 (commit 683508c44); reader `legs/qpc_sigma_r4.py`;
outputs `gate-QPC/reads/sigma-r4-*` (corrected), `sigma-r4-AA-*` (exclusion off), `sigma-r4-AA-result.txt`, `sigma-r4-rehearsal.txt`; runner `legs/qpc_sigma_r4_run.sh`. The pinned harness is not modified.

**Findings and what changed.**
1. *Missing evidence.* S1 requires per-family sum p_H >= sum p_R - 0.5 on BOTH the strict and the optimal+acceptable readings. The committed `qm` reader printed only acceptable robust-loss counts, so QPC-C1's
   acceptable-reading sigma was unevidenced (the original verdict called S1 "both readings" passed on the strength of the robust-loss counts alone). Now computed for all three arms (table below).
2. *r4 violation.* The pinned reader's sigma iterates over all cell ids and gives an absent/not-ended record p = 0, so the 10 NOT-REACHED (`dnf_wall`) NLP-46 cells sat in the sigma population (23 cells per
   NLP-46 family instead of 18). r4-4 says such rows are never counted and never zero-filled. The r4 reader excludes them by name (`reads/not-reached-NLP46.txt`) from BOTH the H0 and the arm side.
   Effect measured: none on any number. Each excluded cell has p = 0 on both sides (not-ended in every member of H0 and of the arm), so every sum is unchanged; only the cell counts move (NLP-46 families 23 -> 18).
   The NLP-46 cells that some members did not reach but others did (3 cells, listed in the `partial_not_excluded` field of `sigma-r4-<arm>-NLP46.json`) are not NOT-REACHED and stay in the population.
3. *Overstatements fixed in the text above:* the "Source: committed artifacts only" line (certificate counts now cited from the committed `certs-*.log`); the "Reader Pass is false only because cost_plus=False" sentence
   (true only for QPC-C1); the no-harm basis of the QPC-C1 caveat (power read is member-0 only; non-zero C1 refine-counter differences on TRAIN seed 5 are in `qm-QPC-C1-TRAIN.txt`); and the claim that QPC-C1
   "passes all conditions" (now: every condition read, with the sigma condition evidenced here).

**A/A control.** With the exclusion off the r4 reader's strict sigma reproduces the pinned reader's committed `sigma_p` EXACTLY for every arm, family and corpus: 30 family rows (3 arms x (8 TRAIN/CAP + 2 NLP-46)),
cells, sum_p_base, sum_p_arm and ok all equal, 0 mismatches (`sigma-r4-AA-result.txt`).
**Rehearsal (fail-closed).** Nine cases on a throwaway symlink store (`sigma-r4-rehearsal.txt`): the control prints a table (rc 0); a listed name absent from the store, an incomplete list (a derived NOT-REACHED
cell unlisted), a listed cell that was reached, an empty list, a malformed list, a store without the arm, a store missing an arm member and a store missing a baseline member each exit nonzero with a STOP and no table.

**Corrected sigma (exclusion on; margin = sum p_H - sum p_R + 0.5, pass iff margin >= 0).** Full per-family rows in `sigma-r4-<arm>-<corpus>.txt`. Every row passes except two: QPC-C2 on NLP-46 nlp-x, once on the strict reading (`sigma-r4-QPC-C2-NLP46.txt` line 4) and once on the optimal+acceptable reading (line 5).

| arm | corpus | reading | worst family (smallest margin) | sum p_H / sum p_R | margin | result |
|---|---|---|---|---|---|---|
| QPC | TRAIN/CAP (8 families) | strict | cap01-q | 100.500 / 100.833 | +0.167 | pass |
| QPC | TRAIN/CAP | optimal+acceptable | cap1-q, sd-q | 102.500 / 102.667 (cap1-q); 81.000 / 81.167 (sd-q) | +0.333 | pass |
| QPC | NLP-46 (nlp-q, nlp-x) | strict | nlp-x | 15.667 / 16.000 | +0.167 | pass |
| QPC | NLP-46 | optimal+acceptable | nlp-x | 15.667 / 16.000 | +0.167 | pass |
| QPC-C1 | TRAIN/CAP | strict | all 8 families | sum p_H = sum p_R in every family | +0.500 | pass |
| QPC-C1 | TRAIN/CAP | optimal+acceptable | all 8 families | equal in every family | +0.500 | pass |
| QPC-C1 | NLP-46 | strict | both | 6.000 / 6.000 (nlp-q); 16.000 / 16.000 (nlp-x) | +0.500 | pass |
| QPC-C1 | NLP-46 | optimal+acceptable | both | 7.333 / 7.333 (nlp-q); 16.000 / 16.000 (nlp-x) | +0.500 | pass |
| QPC-C2 | TRAIN/CAP | strict | cap01-q | 100.667 / 100.833 | +0.333 | pass |
| QPC-C2 | TRAIN/CAP | optimal+acceptable | cap1-q, sd-q | 102.500 / 102.667; 81.000 / 81.167 | +0.333 | pass |
| QPC-C2 | NLP-46 | strict | nlp-x | 15.333 / 16.000 | -0.167 | **FAIL** |
| QPC-C2 | NLP-46 | optimal+acceptable | nlp-x | 15.333 / 16.000 | -0.167 | **FAIL** |

The robust-loss reads stand unchanged: they are per-cell, and a NOT-REACHED cell has p_R = 0 so it can never be one. QPC-C2's NLP-46 sigma failure does NOT disappear under the exclusion (the excluded cells
contribute 0 to both sums), so QPC-C2 stays failed on sigma_p as well as on S1 (MATRIX2, NET3 default, MSS1).

**Final verdict, DECLARATION-QPC section 5.3 applied mechanically to the corrected reads.**

| condition | QPC | QPC-C1 | QPC-C2 | evidence |
|---|---|---|---|---|
| S1 robust loss, reader | FAIL (CAP-238-01 MATRIX2 sqp-qn) | pass | FAIL (MATRIX2; NET3 default) | `read-<arm>-{TRAIN,NLP46}.json` `robust_losses` |
| S1 robust loss, optimal+acceptable | FAIL (MSS1 sqp-qn, two corpora) | pass | FAIL (MSS1; NET3) | `qm-<arm>-{TRAIN,NLP46}.txt` |
| S1 per-family sigma, strict | pass | pass | FAIL (NLP-46 nlp-x) | `sigma-r4-<arm>-*.txt` |
| S1 per-family sigma, optimal+acceptable | pass | pass | FAIL (NLP-46 nlp-x) | `sigma-r4-<arm>-*.txt` |
| S2 cost, S3 (not claimed), R1 tail | pass | pass | pass | `read-<arm>-*.json` (`no_family_minus`, `no_pooled_minus`, `tail_guard`) |
| V-STAB | pass | pass | pass | `vstab-<arm>-*.txt` |
| V2 (214 STATIONARY, 0 NOT STATIONARY) | pass | pass | pass | `certs-<arm>.log` |
| A1-A4, V-QP, mutations, N0-N3 | as cited in the original text (not re-derived here) | | | earlier legs' committed evidence |
| **Arm passes 5.2?** | **NO** | **YES** | **NO** | |

Section 5.3: (1) QPC passes? NO. (2) Exactly one of QPC-C1, QPC-C2 passes? YES, QPC-C1 only. **VERDICT: QPC-C1 ships alone** (the shipping commit is the revert of the C2 component, section 2); QPC and QPC-C2 do
not ship. The audit correction changes the evidence behind the QPC-C1 pass (the acceptable-reading sigma is now measured, and the NOT-REACHED cells no longer sit in the sigma population) but not the verdict.
The no-harm caveat above stands as restated: this is a no-outcome-difference result on the ensemble; QPC-C1's case rests on SENS-Q.

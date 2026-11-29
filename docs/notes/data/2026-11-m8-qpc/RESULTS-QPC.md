# RESULTS-QPC -- E-A ensemble, certificate leg (r4), readers and the DECLARATION-QPC section 5.3 decision

Source: committed artifacts only. Declarations in force: DECLARATION-QPC, -r2, -r3, -r4. Reader/extra outputs: `gate-QPC/reads/`. Certificates: harness store
`hven-bench-qpc/.scratch/qpc-store/certificates.csv` (counts below from it). Harness frozen at e806548; E-A and pilot rows untouched.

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
| sigma_p | ok | ok | NLP-46 FAILS |
| V-STAB (distinct names, both directions) | pass | pass | pass |
| V2 | pass | pass | pass |
| C1 / C2 exercised on stable-solved cells (power) | 0 / 12 (TRAIN), 0 / 0 (NLP-46) | 0 / 0 | 0 / 12, 0 / 0 |

The reader's own `Pass` line is False for all three arms only because `cost_plus` is False (no net-win claim is made; section 5.2 says that line is not the verdict).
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
   (S1 both readings, S2, R1, V-STAB, V2) and the earlier-leg bars cited above. **Exactly one passes: VERDICT = QPC-C1 ships alone** (the shipping commit is the revert of the C2
   component, section 2). QPC and QPC-C2 do not ship.

Caveat stated plainly: QPC-C1 was exercised on 0 stable-solved cells of the ensemble (power table) and its ensemble rows are identical to R's (every class transition R = arm), so its pass
is a no-harm result on this ensemble, not evidence of benefit; its case rests on SENS-Q (A1/A4, V-HONEST 0 exceptions), as section 5.2 says. I did not re-derive the A1-A4, V-QP and
mutation bars here; they are in the earlier legs' own committed evidence.

## V-PDIV (leg D, reported only)

`maybe_launch_D` launched `driverD.sh` (pid 1136645) when QPC-C2's driver finished, per its declared terms; its output goes to `gate-QPC/D/` and `.scratch/qpcrun/logs/driverD.log` and is
not part of this verdict.

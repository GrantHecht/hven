# DECLARATION-QPC-r4 -- successor to DECLARATION-QPC-r3, certificate-leg terms (the 2026-11-29 certificate-leg STOP)

> Committed before any rehearsal or re-run it governs. **Everything in DECLARATION-QPC, -r2 and -r3 stands except the items below.** r1-r3, P-GATES.md,
> BINARIES.txt, the FREEZE files, the H0 certificates, every E-A and pilot row and the harness checkout (frozen at e806548) are untouched. No criterion, bar,
> ship rule, corpus, cell list, binary, arm or mover rule changes. This declaration adds terms for the E-A certificate leg (V2) only.

## What the STOP was

All three E-A legs (QPC, QPC-C1, QPC-C2) finished rc 0 on every member. The certificate legs then stopped (`STOP.txt`, 2026-11-29 00:58 and 05:02) with rc 1.
No certificate was found false. Diagnosis (`.scratch/diag-certs/`):

* `tu/i19_run.py` `dump_point` (lines 682-683) wraps `box-lane --` in `subprocess.run(timeout = wall_cap + 60 = 360 s)`, so time spent waiting in the lane
  queue counts against that timeout. The raised `TimeoutExpired` is uncaught (the `certs` command, line 784) and exits rc 1.
* `driverEA.sh` labelled any nonzero rc "a false certificate under an arm member STOPS". That label was unreachable for arm members: a false certificate under an
  arm is recorded in `certificates.csv` and FAILS the arm through reader V2; the harness's own false-certificate STOP (exit 3) fires only for H0.
* `certificates.csv` is written once, at the end of the loop, so a failed leg leaves no record and a re-run starts from cell 0 (214 cells per arm).

## r4-1 One box-lane acquisition per arm's certificate leg

The driver wraps the whole `i19_run.py certs ...` invocation of an arm in a single `~/.local/bin/box-lane --` (normal lane, not exclusive). The leg's wall-clock is
informational (CLAUDE.md section 7); certificates are classifications, not timings.

## r4-2 Pass-through shim inside the wrap

Inside that wrap, `PATH` starts with `gate-QPC/chain/shim/`, containing an executable `box-lane` that only drops a leading `--` and runs `exec "$@"`. The harness
calls the bare name `box-lane` (`dump_point`, default `box_lane="box-lane"`), so it resolves to the shim: the harness's 360 s timeout then covers the solve only,
never a queue wait. **The harness is not changed.** The solves run with the same argv, `MKL_NUM_THREADS=1 OMP_NUM_THREADS=1` and working directory as before; the
real lane contributes the taskset CPU pinning (the shim execs inside it, so the pinning is inherited).

## r4-3 Fail-closed labelling

* Any timeout, crash, or missing point file in the leg STOPS the driver with the label `CERT-NOT-READ <detail>` (the harness's traceback names the cell; the log path
  is printed). **V2 is never assumed true and the leg is never called a false certificate.**
* rc mapping in the driver: rc 3 prints the harness STOP text (`STOP: ...` line of the log); any other nonzero rc prints `CERT-NOT-READ harness-crash rc=<rc>` with the
  last log line and the log path; rc 0 continues. A false certificate under an arm member (NOT STATIONARY) exits 0 and fails that arm through reader V2.
* `certificates.csv` is written only at the end of a successful loop; a STOP therefore leaves it unchanged and the next attempt re-reads from cell 0. The partial
  point files of a failed attempt are moved aside, never deleted, before a re-run.

## r4-4 dnf_wall rows (carried from r3)

A wall-capped (`dnf_wall`) row has no counters row and is NOT-REACHED: it is listed by cell name in RESULTS, never counted, never zero-filled. Certificate candidates
are rows with outcome `infeasible` and `sqp_infeasibility_certified = 1`, which a `dnf_wall` row never is.

## r4-5 Order

Commit this file and DEVIATIONS item 15 -> commit the driver glue (`chain/cert_leg.sh`, `chain/shim/box-lane`, `driverEA.sh`) -> rehearsal on a throwaway store copy
(`.scratch/qpcrun/rehearsal-r4/`, rows discarded): (a) forced timeout -> CERT-NOT-READ, (b) fake NOT STATIONARY point under a non-H0 arm -> leg rc 0 and reader V2 FAILS
the arm, (c) missing point file -> fail-closed, (d) queue wait longer than 360 s -> no timeout -> rehearsal evidence commit -> real certificate legs, QPC then QPC-C1
then QPC-C2, via the driver's own continuation (readers and decision rule as declared) -> RESULTS-QPC.md. The wall cost of YORKNET sqp-qn (QPC and QPC-C2 reach
numerical_error at about 689 s against H0's 113 s) is stated in RESULTS as informational.

#!/usr/bin/env bash
# Runs legs/qpc_sigma_r4.py on all three arms x both corpora: corrected (exclusion) outputs and the A/A (--no-exclude) controls.
set -uo pipefail
W=/home/ghecht/Projects/hven/.claude/worktrees/qpc; G=$W/docs/notes/data/2026-11-m8-qpc; HB=/home/ghecht/Projects/hven-bench-qpc
PY=$HB/.scratch/venv/bin/python; STORE=$HB/.scratch/qpc-store; R=$G/gate-QPC/reads; NR=$R/not-reached-NLP46.txt
for A in QPC QPC-C1 QPC-C2; do for f in TRAIN NLP46; do
  $PY $G/legs/qpc_sigma_r4.py $HB $STORE $G/BINARIES.txt $G/cells/FREEZE-$f.json $A --not-reached $NR --json $R/sigma-r4-$A-$f.json > $R/sigma-r4-$A-$f.txt 2>&1 || { echo "FAIL $A $f"; exit 1; }
  $PY $G/legs/qpc_sigma_r4.py $HB $STORE $G/BINARIES.txt $G/cells/FREEZE-$f.json $A --not-reached $NR --no-exclude --json $R/sigma-r4-AA-$A-$f.json > $R/sigma-r4-AA-$A-$f.txt 2>&1 || { echo "FAIL AA $A $f"; exit 1; }
done; done
$PY $G/legs/qpc_sigma_r4_aa.py $R > $R/sigma-r4-AA-result.txt; rc=$?; cat $R/sigma-r4-AA-result.txt; exit $rc

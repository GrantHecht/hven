#!/usr/bin/env bash
# G1-B leg driver (stage-2 commit ba62a0e01): preflight, then I-25 g1b, g1bR, g1bS; stops at the first non-zero rc.
set -u
export HVB_DATA=/home/ghecht/hvb-data TMPDIR=/home/ghecht/hvb-data/tmp/G1-B
R=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl/docs/notes/data/2026-11-m8-qpd
OUT=/home/ghecht/Projects/hven-bench-qpdr-i19/.scratch/qpd-runs/G1-B
LOG=/home/ghecht/Projects/hven-bench-qpdr-i19/.scratch/qpd-runs/G1-B-box-lane.log
ST=$TMPDIR/g1b-leg.status; : > "$ST"
cd "$R" || exit 9
[ "$(git rev-parse HEAD)" = "$(git rev-parse ba62a0e01)" ] && git diff --quiet HEAD -- . || { echo "TREE not at ba62a0e01 or dirty" >> "$ST"; exit 9; }
box-lane -- setsid -w bash legs/preflight_leg.sh G1-B > "$TMPDIR/preflight-G1-B.log" 2>&1; rc=$?
echo "PREFLIGHT rc=$rc $(date -Is)" >> "$ST"; [ $rc = 0 ] || exit 1
[ -e "$OUT" ] && { echo "OUT exists" >> "$ST"; exit 9; }
for spec in "g1b QB+pdiv6 $R/tools/tasks_pdiv26.tsv" "g1bR QB $R/legs/g1b/tasks_g1bR.tsv" "g1bS QB+pdiv6 $R/legs/g1b/tasks_g1bS.tsv"; do
  set -- $spec
  echo "START $1 $(date -Is)" >> "$ST"
  box-lane -- setsid -w bash legs/runcells_qpd.sh --leg G1-B --run "$1" --binary "$2" --tasks "$3" --width 4 --out "$OUT" --box-lane-log "$LOG" >> "$LOG" 2>&1; rc=$?
  echo "RUN $1 rc=$rc $(date -Is)" >> "$ST"; [ $rc = 0 ] || exit 1
done
echo "DONE $(date -Is)" >> "$ST"

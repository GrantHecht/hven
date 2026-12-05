#!/usr/bin/env bash
# QPD-x M-17 step 9c (EXEC A-6, M-17 step 9): A-1 check -> preflight LANE-NLP5 -> I-25 LANE-NLP5 run lane-i19 (QB i19 build)
# -> I-25 LANE-NLP5 run lane-corpus (QB corpus build), each width 4 in its own lane hold (box-lane never nested), roster
# legs/lane_nlp5/tasks_lane_nlp5_h0.tsv verbatim, output $HVB_DATA/rows/2026-12-qpd-x/LANE-NLP5/<run> (box-lane log beside it)
# -> legs/nlp5_lane_check.py <i19 sub-run> <corpus sub-run> --out legs/lane_nlp5/LANE-NLP5.SOURCE.json.
# Stops at the first non-zero rc.  The precondition record is taken by hand after the check is read.
set -uo pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
D=/home/ghecht/hvb-data/tmp/qpd-x-lane-nlp5; export TMPDIR=$D/tmp; mkdir -p "$TMPDIR"
WT=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl; RD=$WT/docs/notes/data/2026-11-m8-qpd
KIT=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1; PY=$HVB_DATA/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
OUT=$HVB_DATA/rows/2026-12-qpd-x/LANE-NLP5; ROSTER=$RD/legs/lane_nlp5/tasks_lane_nlp5_h0.tsv; L=$D/step9c.log
SRC=$RD/legs/lane_nlp5/LANE-NLP5.SOURCE.json; CLOG=$RD/legs/lane_nlp5/LANE-NLP5.check.log
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
log() { echo "$*" >> "$L"; }
die() { log "RESULT step9c rc=1 $* $(now)"; echo 1 > "$D/rc"; exit 1; }
cd "$WT"
log "STEP9C start $(now) head=$(git rev-parse HEAD) kit=$KIT tree=$(cat $KIT/KIT-TREE)"
[ -z "$(git status --porcelain -- docs/notes/data/2026-11-m8-qpd)" ] || die "dirty round dir"
git fetch -q origin m8 || die "git fetch origin m8"
names=$(git diff --name-only f02e11035 origin/m8)
log "A-1 origin/m8=$(git rev-parse origin/m8) names: $(echo $names)"
bad=$(printf '%s\n' "$names" | grep -E '^(src|include|tests|cmake|bench|dep)/|(^|/)CMakeLists\.txt$|^\.gitmodules$' || true)
[ -z "$bad" ] || die "A-1: origin/m8 touches $bad (D-2.1 re-pin rule applies; STOP 13)"
bash "$RD/legs/preflight_leg.sh" LANE-NLP5 > "$D/preflight-LANE-NLP5.log" 2>&1; rc=$?
log "STEP preflight-LANE-NLP5 rc=$rc $(grep '^RESULT' "$D/preflight-LANE-NLP5.log")"; [ $rc = 0 ] || die "preflight-LANE-NLP5"
mkdir -p "$OUT"
for run in lane-i19 lane-corpus; do
  [ ! -e "$OUT/$run" ] || die "$OUT/$run exists"
  I25L=$OUT/i25-$run.log
  log "RUN-START $run $(now)"
  $BL -- setsid -w bash "$RD/legs/runcells_qpd.sh" --leg LANE-NLP5 --run $run --binary QB --tasks "$ROSTER" --width 4 \
      --out "$OUT/$run" --box-lane-log "$I25L" >> "$I25L" 2>&1; rc=$?
  log "RUN-END $run $(now) rc=$rc $(grep -E '^(BINARIES|DONE|RESULT)' "$I25L" | tr '\n' ' ')"
  [ $rc = 0 ] || die "I-25 $run rc=$rc"
done
[ ! -e "$SRC" ] || die "$SRC exists"
(cd "$TMPDIR" && env PYTHONPATH="$KIT" "$PY" "$RD/legs/nlp5_lane_check.py" "$OUT/lane-i19/PROD-R" "$OUT/lane-corpus/PROD-R" --out "$SRC") > "$CLOG" 2>&1; rc=$?
log "STEP nlp5_lane_check rc=$rc $(grep -E '^(LANE-NLP5|RESULT)' "$CLOG" | tr '\n' ' ')"
[ $rc = 0 ] || die "nlp5_lane_check rc=$rc"
log "RESULT step9c rc=0 $(now)"; echo 0 > "$D/rc"

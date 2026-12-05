#!/usr/bin/env bash
# QPD-x M-17 step 9d, rows part (EXEC M-17 step 9, M-2, M-3, M-4, M-5, A-7; DECL D-8; PREFREEZE-GATES-r4 r4-3):
#  A-1 check before the first row -> preflight G6 -> kit leg G6 (29,274 cells, QB) slice by slice as pilot/run_pilot.sh:
#  co-run slices each in one `box-lane --` lane hold until a co-run slice starts no attempt, then exclusive slices (the kit's
#  solo-confirm of pool walls) each in a `box-lane --exclusive` hold -> hvb verify / status (exception=0, harness_error=0,
#  rows summed over ERRCOUNT = 29274) -> I-25 leg G6 run nlp5 (tools/tasks_nlp5_x.tsv, 205 tasks, width 4, lane hold; output
#  $HVB_DATA/rows/2026-12-qpd-x/G6/nlp5, box-lane log beside it) -> every co-run wall re-run alone by I-21 (wall_rerun.sh, one
#  --exclusive hold, rerun root $HVB_DATA/rows/2026-12-qpd-x/G6/nlp5-rerun; > 18 walls = stop, a question: one hold would
#  exceed 90 min) -> journal_read.py budget (G6, + the MAPPING re-runs) and errors.
#  Stops (rc 1, RESULT step9d rc=1 <why>) at the first unexpected rc: hvb run rc other than 5 mid-leg / 0 at COMPLETE (rc 4 =
#  CELL-ERROR / TRIPWIRE / CERT-NOT-READ is a STOP: a final error is solo-reproduced, A-7), a KIT-BUG / Traceback / TRIPWIRE
#  line, an exclusive slice that starts no attempt while the leg is incomplete, > MAXS slices.  Holds are never nested.
#  The view / g6_input_check / gate / record / bind are NOT run here (first real use; run by hand after this).
set -uo pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
D=/home/ghecht/hvb-data/tmp/qpd-x-g6; export TMPDIR=$D/tmp; mkdir -p "$TMPDIR"
WT=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl; RD=$WT/docs/notes/data/2026-11-m8-qpd; RT=$RD/round.toml
KIT=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1; PY=$HVB_DATA/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
S=$HVB_DATA/stores/2026-12-qpd-x; OUT=$HVB_DATA/rows/2026-12-qpd-x/G6; L=$D/step9d.log; MAXS=60; MAXW=18
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
log() { echo "$*" >> "$L"; }
die() { log "RESULT step9d rc=1 $* $(now)"; echo 1 > "$D/rc"; exit 1; }
bad_lines() { grep -nE 'KIT-BUG|Traceback|TRIPWIRE' "$1"; }
cd "$WT"
log "STEP9D start $(now) head=$(git rev-parse HEAD) kit=$KIT tree=$(cat $KIT/KIT-TREE)"
[ -z "$(git status --porcelain -- docs/notes/data/2026-11-m8-qpd)" ] || die "dirty round dir"
# 0. A-1, repeated before the first row
git fetch -q origin m8 || die "git fetch origin m8"
names=$(git diff --name-only f02e11035 origin/m8)
log "A-1 origin/m8=$(git rev-parse origin/m8) names: $(echo $names)"
badp=$(printf '%s\n' "$names" | grep -E '^(src|include|tests|cmake|bench|dep)/|(^|/)CMakeLists\.txt$|^\.gitmodules$' || true)
[ -z "$badp" ] || die "A-1: origin/m8 touches $badp (D-2.1 re-pin rule applies; STOP 13)"
# 1. preflight G6
bash "$RD/legs/preflight_leg.sh" G6 > "$D/preflight-G6.log" 2>&1; rc=$?
log "STEP preflight-G6 rc=$rc $(grep -E '^(ok   RUNNER|SUMMARY|RESULT)' "$D/preflight-G6.log" | cut -c1-160 | tr '\n' ' ')"; [ $rc = 0 ] || die "preflight-G6"
# 2. kit leg G6, slice by slice
n=$(ls "$D"/slice-*.log 2>/dev/null | wc -l); phase=corun; leg_rc=x
while :; do
  n=$((n+1)); [ $n -le $MAXS ] || die "slices>$MAXS"
  f=$(printf '%s/slice-%03d-%s.log' "$D" $n $phase)
  if [ $phase = corun ]; then hold=(--); else hold=(--exclusive --); fi
  log "SLICE-START $n phase=$phase $(now)"
  $BL "${hold[@]}" setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb run --leg G6 "$RT" > "$f" 2>&1; rc=$?
  sl=$(grep -E '^SLICE ' "$f" | tail -1); att=$(echo "$sl" | sed -nE 's/.* attempts=([0-9]+).*/\1/p')
  log "SLICE-END $n phase=$phase $(now) rc=$rc [$sl] $(grep -E '^(RESULT|LEG|CELL-ERROR|CERT-NOT-READ|CACHE|UNFROZEN|FREEZE)' "$f" | tr '\n' ' ')"
  bad_lines "$f" >/dev/null && { bad_lines "$f" | head -5 >> "$L"; die "kit-bug/traceback/tripwire in $f"; }
  if grep -q '^LEG G6 COMPLETE' "$f"; then leg_rc=$rc; log "LEG G6 complete rc=$rc"; break; fi
  [ $rc = 5 ] || die "hvb run rc=$rc in $f (a STOP: rc 4 = a final error / tripwire / cert, A-7)"
  if [ "${att:-0}" = 0 ]; then
    if [ $phase = corun ]; then phase=exclusive; log "PHASE co-run tier drained -> exclusive"; else die "exclusive slice started no attempt, leg incomplete"; fi
  fi
done
env PYTHONPATH="$KIT" "$PY" -m hvb verify --leg G6 "$RT" > "$D/hvb-verify-G6.log" 2>&1; vrc=$?; echo "rc=$vrc" >> "$D/hvb-verify-G6.log"
log "STEP verify-G6 rc=$vrc $(grep -E '^RESULT' "$D/hvb-verify-G6.log" | tr '\n' ' ')"
env PYTHONPATH="$KIT" "$PY" -m hvb status --leg G6 --json "$RT" > "$D/hvb-status-G6.log" 2>&1; echo "rc=$?" >> "$D/hvb-status-G6.log"
log "STEP status $(grep -E '^LEG' "$D/hvb-status-G6.log")"
log "JOURNAL $S/legs/G6/cells.jsonl sha256=$(sha256sum < "$S/legs/G6/cells.jsonl" | cut -c1-64) lines=$(wc -l < "$S/legs/G6/cells.jsonl")"
[ "$leg_rc" = 0 ] && [ $vrc = 0 ] || die "G6 leg_rc=$leg_rc verify_rc=$vrc"
tot=$(sed -nE 's/^ERRCOUNT .* rows=([0-9]+) .*/\1/p' "$D/hvb-verify-G6.log" | paste -sd+ | bc)
exc=$(sed -nE 's/^ERRCOUNT .* exception=([0-9]+) .*/\1/p' "$D/hvb-verify-G6.log" | paste -sd+ | bc)
her=$(sed -nE 's/^ERRCOUNT .* harness_error=([0-9]+).*/\1/p' "$D/hvb-verify-G6.log" | paste -sd+ | bc)
log "ERRCOUNT-SUM rows=$tot exception=$exc harness_error=$her lines=$(grep -c '^ERRCOUNT' "$D/hvb-verify-G6.log")"
[ "$tot" = 29274 ] && [ "$exc" = 0 ] && [ "$her" = 0 ] || die "G6 rows=$tot (want 29274) exception=$exc harness_error=$her"
# 3. I-25 leg G6 run nlp5 (205 tasks)
[ ! -e "$OUT/nlp5" ] || die "$OUT/nlp5 exists"; mkdir -p "$OUT"
I25L=$OUT/i25-nlp5.log
log "I25-START nlp5 $(now)"
$BL -- setsid -w bash "$RD/legs/runcells_qpd.sh" --leg G6 --run nlp5 --binary QB --tasks "$RD/tools/tasks_nlp5_x.tsv" --width 4 \
    --out "$OUT/nlp5" --box-lane-log "$I25L" >> "$I25L" 2>&1; rc=$?
log "I25-END nlp5 $(now) rc=$rc $(grep -E '^(TASKS|DONE|RESULT)' "$I25L" | cut -c1-300 | tr '\n' ' ')"
[ $rc = 0 ] || die "I-25 G6 nlp5 rc=$rc"
SUB=$OUT/nlp5/PROD-R
nrow=$(ls "$SUB"/*.row | wc -l); log "I25 rows=$nrow"; [ "$nrow" = 205 ] || die "I-25 G6 nlp5 wrote $nrow .row files, not 205"
# 4. walls: every co-run wall (timeout record, no CELL_END) re-run alone by I-21
WF=$OUT/nlp5-walls.txt
sed -nE 's/^ *[0-9.]+s done (.+) rc=124$/\1/p' "$SUB/runcells2.log" | while read -r t; do grep -qx CELL_END "$SUB/$t.row" 2>/dev/null || echo "$t"; done | sort -u > "$WF"
nw=$(grep -c . "$WF"); log "NLP5-WALLS $nw $(paste -sd, "$WF")"
if [ "$nw" -gt 0 ]; then
  [ "$nw" -le $MAXW ] || die "NLP5 co-run walls $nw > $MAXW: one I-21 exclusive hold would exceed 90 min (wall_rerun.sh needs every wall in one call) -- a question"
  I21L=$OUT/i21-nlp5.log
  log "I21-START $(now)"
  $BL --exclusive -- setsid -w bash "$RD/legs/wall_rerun.sh" --leg G6 --corun "$SUB" --diffs "$WF" --rerun-root "$OUT/nlp5-rerun" \
      --box-lane-log "$I21L" >> "$I21L" 2>&1; rc=$?
  log "I21-END $(now) rc=$rc $(grep -E '^(G6-WALLS|DIFFS|MAPPED|CORUN|RESULT)' "$I21L" | tr '\n' ' ')"
  [ $rc = 0 ] || die "I-21 rc=$rc"
fi
# 5. budget (cap 60 over the kit re-runs + the MAPPING re-runs) and the replaced-error list
RR=(); [ -f "$OUT/nlp5-rerun/MAPPING.txt" ] && RR=(--rows-reruns "G6=$OUT/nlp5-rerun/MAPPING.txt")
(cd "$TMPDIR" && env PYTHONPATH="$KIT" "$PY" "$RD/legs/journal_read.py" budget "$RT" --legs G6 "${RR[@]}") > "$D/journal-budget-G6.log" 2>&1; rc=$?
log "STEP budget rc=$rc $(grep -E '^(BUDGET|RESULT|ROWS-RERUNS)' "$D/journal-budget-G6.log" | tr '\n' ' ')"
[ $rc = 0 ] || die "journal_read budget rc=$rc (rc 1 = BUDGET-EXCEEDED, STOP 9)"
(cd "$TMPDIR" && env PYTHONPATH="$KIT" "$PY" "$RD/legs/journal_read.py" errors "$RT" --legs G6) > "$D/journal-errors-G6.log" 2>&1; rc=$?
log "STEP errors rc=$rc $(grep -E '^RESULT' "$D/journal-errors-G6.log" | tr '\n' ' ')"
[ $rc = 0 ] || die "journal_read errors rc=$rc"
log "RESULT step9d rc=0 $(now)"; echo 0 > "$D/rc"

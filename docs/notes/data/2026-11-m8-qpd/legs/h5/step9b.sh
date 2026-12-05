#!/usr/bin/env bash
# QPD-x M-17 step 9 (first half, EXEC:793 as amended by ADD1 A-9): preflight H5 -> kit leg H5 (co-run slices in a lane hold,
# then exclusive slices in an --exclusive hold; DECL D-8 / EXEC M-2) -> hvb verify/status -> preflight H5R -> I-25 H5R (run h5r,
# width 4, lane hold; output $HVB_DATA/rows/2026-12-qpd-x/H5R, ADD1 A-9) -> runner_nlp5_check.py check (governed).
# Stops at the first non-zero rc (RESULT step9b rc=1 <step>).  Holds never nested.  Writes rc to $D/rc.
set -uo pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
D=/home/ghecht/hvb-data/tmp/qpd-x-h5; export TMPDIR=$D/tmp; mkdir -p "$TMPDIR"
WT=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl; RD=$WT/docs/notes/data/2026-11-m8-qpd; RT=$RD/round.toml
KIT=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1; PY=$HVB_DATA/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
S=$HVB_DATA/stores/2026-12-qpd-x; OUT=$HVB_DATA/rows/2026-12-qpd-x/H5R; L=$D/step9b.log; MAXS=40
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
log() { echo "$*" >> "$L"; }
die() { log "RESULT step9b rc=1 $* $(now)"; echo 1 > "$D/rc"; exit 1; }
bad_lines() { grep -nE 'KIT-BUG|Traceback|TRIPWIRE' "$1"; }
cd "$WT"
log "STEP9B start $(now) head=$(git rev-parse HEAD) kit=$KIT tree=$(cat $KIT/KIT-TREE)"
[ -z "$(git status --porcelain -- docs/notes/data/2026-11-m8-qpd)" ] || die "dirty round dir"
log "A-1 $(git diff --name-only f02e11035 origin/m8 | tr '\n' ' ')"
[ "$(git diff --name-only f02e11035 origin/m8)" = CLAUDE.md ] || die "A-1: origin/m8 touches more than CLAUDE.md"
# 1. preflight H5 (EXEC M-9; every leg's first act)
bash "$RD/legs/preflight_leg.sh" H5 > "$D/preflight-H5.log" 2>&1; rc=$?
log "STEP preflight-H5 rc=$rc $(grep '^RESULT' "$D/preflight-H5.log")"; [ $rc = 0 ] || die "preflight-H5"
# 2. hvb run --leg H5, slice by slice (as pilot/run_pilot.sh)
n=$(ls "$D"/slice-*.log 2>/dev/null | wc -l); phase=corun; leg_rc=x
while :; do
  n=$((n+1)); [ $n -le $MAXS ] || die "slices>$MAXS"
  f=$(printf '%s/slice-%03d-%s.log' "$D" $n $phase)
  if [ $phase = corun ]; then hold=(--); else hold=(--exclusive --); fi
  log "SLICE-START $n phase=$phase $(now)"
  $BL "${hold[@]}" setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb run --leg H5 "$RT" > "$f" 2>&1; rc=$?
  sl=$(grep -E '^SLICE ' "$f" | tail -1); att=$(echo "$sl" | sed -nE 's/.* attempts=([0-9]+).*/\1/p')
  log "SLICE-END $n phase=$phase $(now) rc=$rc [$sl] $(grep -E '^(RESULT|LEG|CELL-ERROR|CACHE|UNFROZEN|FREEZE)' "$f" | tr '\n' ' ')"
  bad_lines "$f" >/dev/null && { bad_lines "$f" | head -5 >> "$L"; die "kit-bug/traceback/tripwire in $f"; }
  if grep -q '^LEG H5 COMPLETE' "$f"; then leg_rc=$rc; log "LEG H5 complete rc=$rc"; break; fi
  case $rc in 5) : ;; 4) grep -q '^CELL-ERROR' "$f" || die "rc=4 without CELL-ERROR in $f" ;; *) die "hvb run rc=$rc in $f" ;; esac
  if [ "${att:-0}" = 0 ]; then
    if [ $phase = corun ]; then phase=exclusive; log "PHASE co-run tier drained -> exclusive"; else die "exclusive slice started no attempt, leg incomplete"; fi
  fi
done
env PYTHONPATH="$KIT" "$PY" -m hvb verify --leg H5 "$RT" > "$D/hvb-verify-H5.log" 2>&1; vrc=$?; echo "rc=$vrc" >> "$D/hvb-verify-H5.log"
log "STEP verify-H5 rc=$vrc $(grep -E '^(ERRCOUNT|RESULT)' "$D/hvb-verify-H5.log" | tr '\n' ' ')"
env PYTHONPATH="$KIT" "$PY" -m hvb status --leg H5 --json "$RT" > "$D/hvb-status-H5.log" 2>&1; echo "rc=$?" >> "$D/hvb-status-H5.log"
log "JOURNAL $S/legs/H5/cells.jsonl sha256=$(sha256sum < "$S/legs/H5/cells.jsonl" | cut -c1-64)"
[ "$leg_rc" = 0 ] && [ $vrc = 0 ] || die "H5 leg_rc=$leg_rc verify_rc=$vrc"
# 3. preflight H5R, then I-25 H5R (the five x101 lines of tools/tasks_nlp5_x.tsv, verbatim)
bash "$RD/legs/preflight_leg.sh" H5R > "$D/preflight-H5R.log" 2>&1; rc=$?
log "STEP preflight-H5R rc=$rc $(grep '^RESULT' "$D/preflight-H5R.log")"; [ $rc = 0 ] || die "preflight-H5R"
grep -P '__x101\t' "$RD/tools/tasks_nlp5_x.tsv" > "$D/tasks_h5r.tsv"
[ "$(grep -c . "$D/tasks_h5r.tsv")" = 5 ] || die "H5R roster is not 5 lines"
[ ! -e "$OUT" ] || die "$OUT exists"; mkdir -p "$(dirname "$OUT")"
I25L=$D/i25-H5R.log
$BL -- setsid -w bash "$RD/legs/runcells_qpd.sh" --leg H5R --run h5r --binary QB --tasks "$D/tasks_h5r.tsv" --width 4 --out "$OUT" \
    --box-lane-log "$I25L" >> "$I25L" 2>&1; rc=$?
log "STEP I-25-H5R rc=$rc $(grep -E '^(DONE|RESULT)' "$I25L" | tr '\n' ' ')"; [ $rc = 0 ] || die "I-25 H5R"
# 4. the runner check (ADD1 A-9), governed
mkdir -p "$RD/legs/runner"
(cd "$TMPDIR" && env PYTHONPATH="$KIT" "$PY" "$RD/legs/runner_nlp5_check.py" check --out "$RD/legs/runner/RUNNER-NLP5.SOURCE.json") \
    > "$RD/legs/runner/RUNNER-NLP5.check.log" 2>&1; rc=$?
log "STEP runner-check rc=$rc $(grep '^RESULT' "$RD/legs/runner/RUNNER-NLP5.check.log" | tail -1)"; [ $rc = 0 ] || die "runner check rc=$rc"
log "RESULT step9b rc=0 $(now)"; echo 0 > "$D/rc"

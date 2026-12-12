#!/usr/bin/env bash
# The D-14 QB pilot (DECLARATION-QPD-EXEC M-16, M-17 step 7) on the re-pinned kit kit-p6b-qpd-1a1a0c1 (DECLARATION-QPD-EXEC-KITPIN.md):
# round 2026-12-qpd-pilot (pilot/round.toml, unedited), one leg PILOT2 (1,428 cells, co-run, solo-confirm walls, [run] cache = false),
# its own store $HVB_DATA/stores/2026-12-qpd-pilot.  Steps: hvb check (rc 0), hvb build (idempotent, from the kit CHECKOUT at
# 1a1a0c1 as legs/kitpin/rederive_p6b.sh; must name build 3eabb21723212e26, BUILD.json untouched = no rebuild), hvb mode, then
# `hvb run --leg PILOT2` slice by slice (the kit's slice = [run] slice_minutes, default 30): co-run slices each in one
# `box-lane -- setsid -w` lane hold (the kit pins one process per physical core of the lane, width 4, MKL_NUM_THREADS=1) until a
# co-run slice starts no attempt; then exclusive slices (solo-confirm of co-run walls) each in a `box-lane --exclusive` hold;
# then hvb verify and hvb status.  Holds are never nested; the kit takes none itself.  Resumable: the kit resumes a PARTIAL leg
# from its journal, so re-running this script continues where it stopped (check/build/mode are idempotent or refuse an existing
# MODE table, which is accepted on resume).
#   Stops (rc 1) on: any rc other than 0/5, except rc 4 with token CELL-ERROR alone mid-leg (a cell whose final attempt is an
#   error is a measured outcome, tallied after the run); a KIT-BUG / Traceback line; TRIPWIRE; an exclusive slice that starts no
#   attempt while the leg is incomplete; more than MAXS slices (bounded runner).
#   run_pilot.sh <logdir>     writes <logdir>/pilot.log, pilot.pid, and per-step logs; rc in the caller's rc file.
set -uo pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
O=${1:?logdir}; mkdir -p "$O"; echo $$ > "$O/pilot.pid"
WT=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl; RD=$WT/docs/notes/data/2026-11-m8-qpd; RT=$RD/pilot/round.toml
KIT=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1; CHK=/home/ghecht/Projects/hven-bench/.claude/worktrees/kit-p6b
PY=$HVB_DATA/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
S=$HVB_DATA/stores/2026-12-qpd-pilot; B=$HVB_DATA/builds/3eabb21723212e26
export TMPDIR=$HVB_DATA/tmp/qpd-x-pilot; mkdir -p "$TMPDIR"
MAXS=${MAXS:-400}
L="$O/pilot.log"
log() { echo "$*" | tee -a "$L" >/dev/null; }
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
die() { log "RESULT run_pilot rc=1 $*"; exit 1; }
bad_lines() { grep -nE 'KIT-BUG|Traceback|TRIPWIRE' "$1"; }
log "PILOT start $(now) head=$(git -C "$WT" rev-parse HEAD) kit=$KIT tree=$(cat "$KIT/KIT-TREE") round_sha256=$(sha256sum < "$RT" | cut -c1-64) store=$S"
log "INTERP $PY version=$($PY -c 'import sys;print(sys.version.split()[0])') live_freeze_sha256=$($PY -m pip freeze | sha256sum | cut -c1-64) TMPDIR=$TMPDIR"

# 1. hvb check (new kit), in a lane hold as the precedent
$BL -- setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb check "$RT" > "$O/hvb-check-p6b.log" 2>&1; rc=$?; echo "rc=$rc" >> "$O/hvb-check-p6b.log"
log "STEP check rc=$rc $(grep '^RESULT' "$O/hvb-check-p6b.log" | tail -1)"; [ $rc = 0 ] || die "step=check"

# 2. hvb build: idempotent, from the kit checkout at 1a1a0c1; must name 3eabb21723212e26 and leave BUILD.json untouched
b_before=$(stat -c '%Y %s' "$B/BUILD.json" 2>/dev/null; sha256sum < "$B/BUILD.json" | cut -c1-64); parts_before=$(ls -d "$B".partial-* 2>/dev/null | wc -l)
{ echo "CHECKOUT $CHK head=$(git -C "$CHK" rev-parse HEAD) porcelain=$(git -C "$CHK" status --porcelain | wc -l)"; echo "BUILD.json before: $b_before partials=$parts_before"; } > "$O/hvb-build-p6b.log"
(cd "$CHK" && $BL -- setsid -w env PYTHONPATH="$CHK" "$PY" -m hvb build "$RT") >> "$O/hvb-build-p6b.log" 2>&1; rc=$?
b_after=$(stat -c '%Y %s' "$B/BUILD.json" 2>/dev/null; sha256sum < "$B/BUILD.json" | cut -c1-64); parts_after=$(ls -d "$B".partial-* 2>/dev/null | wc -l)
{ echo "rc=$rc"; echo "BUILD.json after: $b_after partials=$parts_after"; echo "CHECKOUT after porcelain=$(git -C "$CHK" status --porcelain | wc -l)"; } >> "$O/hvb-build-p6b.log"
log "STEP build rc=$rc $(grep '^BUILT' "$O/hvb-build-p6b.log" | tr '\n' ' ')"
[ $rc = 0 ] || die "step=build"
grep -q '^BUILT QB build_id=3eabb21723212e26 ' "$O/hvb-build-p6b.log" || die "step=build (build id is not 3eabb21723212e26)"
[ "$b_before" = "$b_after" ] && [ "$parts_before" = "$parts_after" ] || die "step=build (BUILD.json changed or a partial appeared: a rebuild)"
log "BUILD no-rebuild: BUILD.json mtime/size/sha256 unchanged ($b_after), partials $parts_after"

# 3. hvb mode (a fresh store writes MODE/; on resume an existing table is refused MODE-TABLE, accepted only if MODE/ exists)
$BL -- setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb mode "$RT" > "$O/hvb-mode.log" 2>&1; rc=$?; echo "rc=$rc" >> "$O/hvb-mode.log"
log "STEP mode rc=$rc $(grep -E '^(MODE|RESULT)' "$O/hvb-mode.log" | tr '\n' ' ')"
if [ $rc != 0 ]; then grep -q 'MODE-TABLE' "$O/hvb-mode.log" && [ -f "$S/MODE/MODE.json" ] || die "step=mode"; log "MODE existing table kept (resume)"; fi

# 4. hvb run --leg PILOT2, slice by slice
n=$(ls "$O"/slice-*.log 2>/dev/null | wc -l); phase=corun
while :; do
  n=$((n+1)); [ $n -le "$MAXS" ] || die "slices>$MAXS"
  f=$(printf '%s/slice-%03d-%s.log' "$O" $n $phase)
  if [ $phase = corun ]; then hold=(--); else hold=(--exclusive --); fi
  log "SLICE-START $n phase=$phase $(now)"
  $BL "${hold[@]}" setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb run --leg PILOT2 "$RT" > "$f" 2>&1; rc=$?
  sl=$(grep -E '^SLICE ' "$f" | tail -1); att=$(echo "$sl" | sed -nE 's/.* attempts=([0-9]+).*/\1/p')
  log "SLICE-END $n phase=$phase $(now) rc=$rc [$sl] $(grep -E '^(RESULT|LEG|CELL-ERROR|CACHE)' "$f" | tr '\n' ' ')"
  bad_lines "$f" >/dev/null && { bad_lines "$f" | head -5 | tee -a "$L" >/dev/null; die "kit-bug/traceback/tripwire in $f"; }
  if grep -q '^LEG PILOT2 COMPLETE' "$f"; then log "LEG complete rc=$rc"; leg_rc=$rc; break; fi
  case $rc in
    5) : ;;
    4) grep -q '^CELL-ERROR' "$f" || die "rc=4 without CELL-ERROR in $f" ;;
    *) die "rc=$rc in $f" ;;
  esac
  if [ "${att:-0}" = 0 ]; then
    if [ $phase = corun ]; then phase=exclusive; log "PHASE co-run tier drained -> exclusive"; else die "exclusive slice started no attempt, leg incomplete"; fi
  fi
done

# 5. verify + status (no hold, as run_c5.sh)
env PYTHONPATH="$KIT" "$PY" -m hvb verify --leg PILOT2 "$RT" > "$O/hvb-verify.log" 2>&1; vrc=$?; echo "rc=$vrc" >> "$O/hvb-verify.log"
log "STEP verify rc=$vrc $(grep -E '^(ERRCOUNT|RESULT)' "$O/hvb-verify.log" | tr '\n' ' ')"
env PYTHONPATH="$KIT" "$PY" -m hvb status --leg PILOT2 --json "$RT" > "$O/hvb-status.log" 2>&1; echo "rc=$?" >> "$O/hvb-status.log"
log "STEP status $(grep -E '^LEG' "$O/hvb-status.log")"
J=$S/legs/PILOT2/cells.jsonl
log "JOURNAL $J sha256=$(sha256sum < "$J" | cut -c1-64) lines=$(wc -l < "$J")"
[ "${leg_rc:-x}" = 0 ] && [ $vrc = 0 ] || die "leg_rc=${leg_rc:-x} verify_rc=$vrc"
log "RESULT run_pilot rc=0 $(now)"

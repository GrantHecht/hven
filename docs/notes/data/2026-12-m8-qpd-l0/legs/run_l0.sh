#!/usr/bin/env bash
# QPD-L0 runner legs/run_l0.sh (settler rulings C802, C803 L0-3/L0-5, C804, C807 L0-10..L0-14; DECLARATION-QPD-L0 section 8
# "Run order", which this script follows step for step).  Modelled on the terminated round's step-9 driver ($HVB_DATA/tmp/qpd-x-g6/step9d.sh):
# slice-by-slice `hvb run`, each co-run slice in one `box-lane --` lane hold, each exclusive slice in one
# `box-lane --exclusive --` hold; holds never nested; stop at the first unexpected rc; KIT-BUG / Traceback / TRIPWIRE grep.
# `--new-attempt` is never passed (forbidden in L0, C803 L0-5): a leg that would need it is a settler STOP.
#
#   run_l0.sh --dry        steps 2 and 7 only, read-only: `hvb check` and the gate (instrument blobs, rehearsal records,
#                          A-1, FREEZE), printing PENDING for what the freeze has not produced yet.  No hold, no store write.
#   run_l0.sh              first invocation (refuses if $R/STATE exists).
#   run_l0.sh --continue   resume from $R/STATE (after PAUSED-FOR-FREEZE, after PAUSED-FOR-PROJECTION).  Refused in state
#                          FAILED.
#   run_l0.sh --clear-failed <settler ruling id>
#                          the ONLY way out of FAILED (C807 L0-12): logs `CLEAR-FAILED ruling=<id>`, restores the state the
#                          failure interrupted and exits; `--continue` then resumes.  No other path continues past a STOP.
#
# FAILED (C807 L0-12): every STOP (`die`) after the state checks writes STATE=FAILED and $R/FAILED (the interrupted state and
# the reason).  A1 (C807 L0-11): each leg's A-1 appends ONE JSON record to $R/A1.jsonl (fetch / rev-parse / diff rc tested
# separately; the 40-hex origin/m8 sha, the diff name list and its sha256, ok, UTC); legs/ready_check.py item A1 validates it.
# Sourcing this file (the runner rehearsal, legs/rehearsal/runner/) defines the functions without running main.
#
# Stages (section 8 step numbers; STATE = the last completed stage; every stage is idempotent on resume):
#   2 CHECK      hvb check RT                                                  rc 0; the kit loader's config_sha256 logged
#   3 BUILD      LANE hvb build RT                                             rc 0; BINARIES.json = {QB, Q0}, each entry
#                byte-equal (canonical JSON) to $HVB_DATA/stores/2026-12-qpd-x/BINARIES.json's (sha256 271785d5...), else STOP
#   4 MODE       LANE hvb mode RT                                              rc 0
#   -> PAUSED-FOR-FREEZE (rc 0): steps 5-6 are the settler's commits
#   7 GATE       round dir clean; every INSTRUMENTS.txt blob live; REHEARSE-RECORD of the live config; KIT-LEGS.txt REHEARSED
#                lines at the live blobs; FREEZE.json committed; legs/freeze_check.py RT rc 0
#   8 EA, 9 EAN  per leg (run_leg): A-1 before its first row; then `LANE hvb run RT --leg L --tier corun` while co-run work is
#                pending, `EXCL hvb run RT --leg L --tier exclusive --slice-minutes 70` while only exclusive work is pending
#                (a leg's pool walls go to the exclusive tier: kit run/leg.py _transition); rc 5 while incomplete, rc 0 only
#                with `LEG L COMPLETE`.  A certificate leg's FIRST slice, taken before its plan exists, may be a zero-attempt
#                plan-discovery slice (rc 5, attempts 0: e.g. every task inherits the exclusive tier); the tiers are then
#                recomputed from the plan (C807 L0-12).  Elsewhere a zero-attempt slice with work pending is a STOP.  After the FIRST exclusive hold of the round (any leg): the projection
#                report (attempted / completed / walled in that hold, per-problem elapsed -- informational, never quoted -- and
#                the work remaining); its whole pipeline's status is checked BEFORE the FIRST-EXCL marker and the pause state
#                are written (C807 L0-13): on failure FAILED, the pause unconsumed (PROJECTION-PENDING is re-reported on
#                resume); on success PAUSE (state PAUSED-FOR-PROJECTION, rc 0); `--continue` resumes.
#   10 READ10    hvb verify RT --leg EA / --leg EAN (rc 0; ERRCOUNT exception=0, harness_error=0; rows 8568 / 276);
#                legs/journal_read.py walls|errors|budget RT --legs EA,EAN (rc 0; errors rc 1 = a reproduced error, STOP;
#                budget rc 1 = BUDGET-EXCEEDED, STOP 9)
#   11 CERT-QB   run_leg CERT-QB (both tiers); legs/corun_nr.py RT --out $OUT/v2qb --condition V2-QB rc 0; the filtered
#                V2-QB verdict rc 0 (true) or STOP (rc 1 false certificate; rc 2/3 refusal)
#   12 CERT      run_leg CERT (both tiers)
#   13 READY     legs/ready_check.py RT --out $OUT/READY.source.json, produced fresh here (rc 0 READY true; rc 1 false:
#                recorded anyway); its identity (round id, kit config_sha256, checker blob = the INSTRUMENTS.txt pin) verified;
#                hvb precondition record RT READY --from $OUT/READY.source.json rc 0
#   14 FILTER    legs/corun_nr.py RT --out $OUT --all                           rc 0
#   15 DECIDE    first the RECORDED READY ($S/preconditions/READY.json and its cited source) re-verified (C807 L0-10:
#                ready_check.py --verify-record: round id, live kit config_sha256, the pinned checker blob, legs_complete == 4,
#                rehearsals_checked == 7; any mismatch is a STOP -- the kit recorder itself ignores `values`, a kit rider);
#                then hvb decide RT $OUT/filtered/*.verdict.json rc 0, its output holding exactly one `ROW L1|L2|L3 when ...`
#                line and one matching `DECISION STOP <id>` / `DECISION SHIP-CAP` / `DECISION NOTHING` line (C807 L0-14)
#                -> DONE (rc 0).  Step 16 (LAND) is not run by this script.
# Exit: 0 = a stage boundary (PAUSED-* or DONE); 1 = a STOP (RESULT run_l0 rc=1 <why>).
set -uo pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
LEGS=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); RD=$(dirname "$LEGS"); RT=$RD/round.toml
WT=$(git -C "$RD" rev-parse --show-toplevel); RREL=${RD#"$WT"/}
KIT=$HVB_DATA/kits/kit-p6b-qpd-1a1a0c1; PY=$HVB_DATA/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
KIT_TREE=d87a6d8c6f959705499cfb10b36c21ab3fb267ff; QB_SHA=f02e11035d117c17a76fcf4528cff4e2acaa4e6a
S=$HVB_DATA/stores/2026-12-qpd-l0; OUT=$HVB_DATA/rows/2026-12-qpd-l0; OLDB=$HVB_DATA/stores/2026-12-qpd-x/BINARIES.json
OLDB_SHA=271785d5d6372c38db098e094621e0e57dc12b09fae18a0d2178f19ab3bd393d
R=$HVB_DATA/tmp/qpd-l0/run; L=$R/run_l0.log; A1J=$R/A1.jsonl; XMIN=70; MAXS=400
DRY=0; CONT=0; CLEAR=""; ARMED=0
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
log() { echo "$*" | tee -a "$L"; }
state() { cat "$R/STATE" 2>/dev/null || echo NONE; }
setstate() { echo "$1" > "$R/STATE"; log "STATE $1 $(now)"; }
die() {   # a STOP.  Once armed (stage mode, after the state checks) it is terminal: STATE=FAILED, $R/FAILED = the interrupted
          # state and the reason; `--continue` refuses it; only `--clear-failed <settler ruling id>` clears it (C807 L0-12)
  if [ "$ARMED" = 1 ]; then
    local prior; prior=$(state)
    [ "$prior" = FAILED ] && prior=$(sed -nE 's/^prior=(\S+).*/\1/p' "$R/FAILED" 2>/dev/null | head -1)
    printf 'prior=%s utc=%s reason=%s\n' "${prior:-NONE}" "$(now)" "$*" > "$R/FAILED"
    echo FAILED > "$R/STATE"; log "STATE FAILED $(now) (interrupted state ${prior:-NONE}; cleared only by --clear-failed <settler ruling id>)"
  fi
  log "RESULT run_l0 rc=1 $* $(now)"; exit 1
}
bad_lines() { grep -nE 'KIT-BUG|Traceback|TRIPWIRE' "$1"; }
hvb() { env PYTHONPATH="$KIT" "$PY" -m hvb "$@"; }
pyl() { env PYTHONPATH="$KIT" "$PY" "$@"; }
live_config() { pyl -c 'import sys; from hvb.config.load import load_round; print(load_round(sys.argv[1]).config_sha256)' "$RT"; }
pinned_blob() { grep -oE "[0-9a-f]{40} legs/$1" "$RD/INSTRUMENTS.txt" | sort -u | awk '{print $1}'; }

a1() {   # A-1 (EXEC:55-85), before the first row of leg $1 (C807 L0-11).  git fetch, git rev-parse and git diff are tested
         # separately; ONE structured record is appended to $A1J (ready_check.py item A1 validates it: 40-hex sha, ok, the
         # forbidden-path test on the listed names, the names' sha256, one record per leg dated before its first slice).
  local leg=$1 frc=- src=- drc=- sha="" nf="$R/tmp/a1-names.$$" dig="" ok=false why="" badp="" rec rsha utc
  utc=$(date -u +%Y-%m-%dT%H:%M:%S.%6NZ); : > "$nf"
  git fetch -q origin m8; frc=$?
  if [ "$frc" = 0 ]; then sha=$(git rev-parse --verify -q 'origin/m8^{commit}'); src=$?; else why="git fetch origin m8 rc=$frc"; fi
  if [ "$src" = 0 ]; then
    if [[ "$sha" =~ ^[0-9a-f]{40}$ ]]; then git diff --name-only "$QB_SHA" "$sha" > "$nf"; drc=$?; [ "$drc" = 0 ] || why="git diff rc=$drc"
    else why="git rev-parse gave '$sha' (not a 40-hex sha)"; fi
  elif [ -z "$why" ]; then why="git rev-parse origin/m8 rc=$src"; fi
  if [ "$drc" = 0 ]; then
    dig=$(sha256sum < "$nf" | cut -c1-64)
    badp=$(grep -E '^(src|include|tests|cmake|bench|dep)/|(^|/)CMakeLists\.txt$|^\.gitmodules$' "$nf" || true)
    if [ -n "$badp" ]; then why="origin/m8 touches $(echo $badp) (D-2.1 re-pin rule applies; STOP 13)"; else ok=true; fi
  else : > "$nf"; fi
  rec=$("$PY" -c '
import json, sys
leg, utc, base, sha, frc, src, drc, nf, dig, ok, why = sys.argv[1:12]
names = open(nf).read().splitlines()
n = lambda x: int(x) if x.isdigit() else None
print(json.dumps({"type": "A-1", "leg": leg, "utc": utc, "base": base, "origin_m8": sha,
                  "rc": {"fetch": n(frc), "rev_parse": n(src), "diff": n(drc)}, "names": names, "names_sha256": dig,
                  "ok": ok == "true", "why": why}, sort_keys=True, separators=(",", ":")))' \
        "$leg" "$utc" "$QB_SHA" "$sha" "$frc" "$src" "$drc" "$nf" "$dig" "$ok" "$why")
  [ -n "$rec" ] || { ok=false; why="${why:+$why; }the A-1 record could not be written"; rec='{}'; }
  echo "$rec" >> "$A1J"; rsha=$(printf '%s\n' "$rec" | sha256sum | cut -c1-64)
  log "A-1 $leg origin/m8=${sha:-NONE} ok=$ok record_sha256=$rsha rc=fetch:$frc,rev_parse:$src,diff:$drc names: $(tr '\n' ' ' < "$nf")"
  rm -f "$nf"
  [ "$ok" = true ] || die "A-1 $leg: $why"
}

instr_blobs() {
  local bad=0 b p live
  while read -r b p; do
    live=$(git hash-object "$RD/$p" 2>/dev/null || echo MISSING)
    if [ "$live" = "$b" ]; then log "ok   BLOB $p $b"; else log "FAIL BLOB $p want $b live $live"; bad=1; fi
  done < <(grep -oE '[0-9a-f]{40} legs/[A-Za-z0-9_./-]+' "$RD/INSTRUMENTS.txt" | sort -u)
  return $bad
}

gate() {   # step 7; $1 = 1 (a failure is a STOP) or 0 (dry: PENDING lines)
  local strict=$1 out rc; GFAIL=0
  note() { if [ "$strict" = 1 ]; then die "GATE $*"; else log "PENDING GATE $*"; GFAIL=1; fi; }
  [ -z "$(git status --porcelain -- "$RREL")" ] || note "round dir has uncommitted changes"
  instr_blobs || note "an INSTRUMENTS.txt blob differs from the live file"
  git cat-file -e "HEAD:$RREL/FREEZE.json" 2>/dev/null || note "FREEZE.json not committed at HEAD (step 6)"
  out=$(pyl "$LEGS/freeze_check.py" "$RT" 2>&1); rc=$?
  log "STEP freeze_check rc=$rc $(echo "$out" | tail -2 | tr '\n' ' ')"; [ $rc = 0 ] || note "freeze_check rc=$rc"
  out=$(pyl - "$RD" <<'PYEOF' 2>&1
import sys
from pathlib import Path
sys.path.insert(0, str(Path(sys.argv[1]) / "legs"))
import ready_check as rc
fails, counts = [], {}
rc.check_rehearsals(Path(sys.argv[1]), fails, counts)
for f in fails:
    print("FAIL " + f)
print(f"RESULT gate-records rc={1 if fails else 0} rehearsals_checked={counts.get('rehearsals_checked')}")
sys.exit(1 if fails else 0)
PYEOF
); rc=$?
  echo "$out" | while read -r x; do log "     $x"; done
  [ $rc = 0 ] || note "rehearsal records (ready_check.check_rehearsals; see FAIL lines)"
  return 0
}

binaries_check() {
  [ "$(sha256sum < "$OLDB" | cut -c1-64)" = "$OLDB_SHA" ] || die "BINARIES: $OLDB no longer hashes to $OLDB_SHA"
  pyl - "$S" "$RD" <<'PYEOF' | tee -a "$L"
import sys
from pathlib import Path
sys.path.insert(0, str(Path(sys.argv[2]) / "legs"))
import ready_check as rc
fails = []
rc.check_binaries(Path(sys.argv[1]), fails)
for f in fails:
    print("FAIL " + f)
print(f"RESULT binaries rc={1 if fails else 0}")
sys.exit(1 if fails else 0)
PYEOF
  [ "${PIPESTATUS[0]}" = 0 ] || die "BINARIES: the new store's entries differ from 2026-12-qpd-x's"
}

pending() {   # pending <leg> -> "<pending_corun> <pending_exclusive>" from the leg's plan and journal ("1 0" before the plan exists)
  [ -f "$S/legs/$1/plan.jsonl" ] || { echo "1 0"; return; }
  "$PY" - "$S/legs/$1" <<'PYEOF'
import json, sys
from pathlib import Path
d = Path(sys.argv[1])
plan = {json.loads(l)["uid"]: json.loads(l) for l in (d / "plan.jsonl").read_text().splitlines()}
last, final = {}, set()
for ln in (d / "cells.jsonl").read_text().splitlines():
    try:
        r = json.loads(ln)
    except ValueError:
        continue                                   # a torn tail line: the kit's resume handles it
    if r.get("type") in ("attempt", "cached", "cert") and r.get("uid") in plan:
        last[r["uid"]] = r
        if r.get("final"):
            final.add(r["uid"])
pe = [u for u, c in plan.items() if u not in final and (c["tier"] == "exclusive" or
      (u in last and last[u].get("phase") in ("pool", "solo") and last[u].get("verdict") == "wall"))]
pc = [u for u in plan if u not in final and u not in pe]
print(len(pc), len(pe))
PYEOF
}

slice() {   # slice <leg> <corun|exclusive>; sets SL_RC SL_ATT SL_COMPLETE SL_LOG
  local leg=$1 tier=$2 n f hold extra=() sl
  n=$(ls "$R"/slice-*.log 2>/dev/null | wc -l); n=$((n+1)); f=$(printf '%s/slice-%03d-%s-%s.log' "$R" $n "$leg" "$tier")
  if [ "$tier" = corun ]; then hold=(--); else hold=(--exclusive --); extra=(--slice-minutes "$XMIN"); fi
  log "SLICE-START $n leg=$leg tier=$tier $(now)"
  $BL "${hold[@]}" setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb run "$RT" --leg "$leg" --tier "$tier" "${extra[@]}" > "$f" 2>&1; SL_RC=$?
  sl=$(grep -E '^SLICE ' "$f" | tail -1); SL_ATT=$(echo "$sl" | sed -nE 's/.* attempts=([0-9]+).*/\1/p')
  SL_LOG=$f; SL_COMPLETE=0; grep -q "^LEG $leg COMPLETE" "$f" && SL_COMPLETE=1
  log "SLICE-END $n leg=$leg tier=$tier $(now) rc=$SL_RC [$sl] $(grep -E '^(RESULT|LEG|CELL-ERROR|CERT-NOT-READ|CACHE|UNFROZEN|FREEZE|UNGOVERNED|RUN-)' "$f" | tr '\n' ' ')"
  if bad_lines "$f" >/dev/null; then bad_lines "$f" | head -5 >> "$L"; die "kit-bug/traceback/tripwire in $f"; fi
  grep -qE '^(UNFROZEN|UNGOVERNED)' "$f" && die "$leg slice ran UNFROZEN/UNGOVERNED ($f)"
  grep -qE "^LEG $leg RENAMED" "$f" && die "$leg was renamed to an attempt directory (--new-attempt is forbidden)"
  if [ "$SL_COMPLETE" = 1 ]; then [ "$SL_RC" = 0 ] || die "$leg COMPLETE with rc=$SL_RC ($f): a STOP"; return 0; fi
  [ "$SL_RC" = 5 ] || die "hvb run rc=$SL_RC in $f (rc 4 = a final error / tripwire / cert-not-read; rc 2 = a refusal): a STOP"
  [[ "${SL_ATT:-}" =~ ^[0-9]+$ ]] || die "$leg: no parsable 'SLICE ... attempts=N' line in $f"
}

projection() {   # the first exclusive hold's report: $1 = leg, $2 = slice log.  Prints to stdout; the caller checks the status.
  local sid; sid=$(sed -nE 's/^SLICE (s[0-9]+) mode=exclusive.*/\1/p' "$2" | tail -1)
  [ -n "$sid" ] || { echo "PROJECTION-ERROR no 'SLICE <id> mode=exclusive' line in $2"; return 1; }
  "$PY" - "$S" "$1" "$sid" <<'PYEOF'
import json, sys
from collections import defaultdict
from pathlib import Path
store, leg, sid = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
def load(lg):
    d = store / "legs" / lg
    if not (d / "plan.jsonl").exists():
        return None
    plan = {json.loads(l)["uid"]: json.loads(l) for l in (d / "plan.jsonl").read_text().splitlines()}
    return plan, [json.loads(l) for l in (d / "cells.jsonl").read_text().splitlines() if l.strip()]
plan, recs = load(leg)
att = [r for r in recs if r.get("slice") == sid and r.get("type") in ("attempt", "cert") and r.get("phase") == "exclusive"]
walled = [r for r in att if r.get("verdict") == "wall"]
done = [r for r in att if r.get("final")]
be = [r for r in recs if r.get("type") == "slice-begin" and r["record"]["slice"] == sid]
en = [r for r in recs if r.get("type") == "slice-end" and r.get("slice") == sid]
print(f"PROJECTION hold leg={leg} slice={sid} start={be[0]['record']['start_utc'] if be else '?'} end={en[0]['end_utc'] if en else '?'} "
      f"end_reason={en[0]['end_reason'] if en else '?'} (wall-clock informational, never quoted; CLAUDE.md section 7)")
print(f"PROJECTION exclusive cells attempted={len(att)} completed={len(done)} walled={len(walled)}")
per = defaultdict(lambda: [0, 0.0, 0])
for r in att:
    p = plan[r["uid"]]["problem"]; per[p][0] += 1; per[p][1] += float(r.get("wall_s") or 0); per[p][2] += r.get("verdict") == "wall"
for p in sorted(per):
    n, s, w = per[p]
    print(f"PROJECTION problem={p} attempts={n} elapsed_s={s:.1f} mean_s={s / n:.1f} walled={w}")
for lg in ("EA", "EAN", "CERT-QB", "CERT"):
    x = load(lg)
    if x is None:
        print(f"PROJECTION remaining leg={lg} not started"); continue
    pl, rs = x
    last, final = {}, set()
    for r in rs:
        if r.get("type") in ("attempt", "cached", "cert") and r.get("uid") in pl:
            last[r["uid"]] = r
            if r.get("final"):
                final.add(r["uid"])
    pe = [u for u, c in pl.items() if u not in final and (c["tier"] == "exclusive" or
          (u in last and last[u].get("phase") in ("pool", "solo") and last[u].get("verdict") == "wall"))]
    pc = [u for u, c in pl.items() if u not in final and u not in pe]
    print(f"PROJECTION remaining leg={lg} planned={len(pl)} final={len(final)} pending_exclusive={len(pe)} pending_corun={len(pc)} "
          f"(at the wall cap: {sum(pl[u]['budget_wall_s'] for u in pe) / 3600:.2f} exclusive h)")
print("PROJECTION certificate legs are planned at run time from EA and EAN (not counted before they start)")
print("PROJECTION-END")
PYEOF
}

pause_for_projection() {   # C807 L0-13: report $R/PROJECTION-PENDING's hold; the marker and the pause only after a clean report
  local leg slog f=$R/projection.out prc
  read -r leg slog < "$R/PROJECTION-PENDING"
  projection "$leg" "$slog" > "$f" 2>&1; prc=$?
  while IFS= read -r x; do log "$x"; done < "$f"
  [ "$prc" = 0 ] && grep -q '^PROJECTION-END$' "$f" && ! bad_lines "$f" >/dev/null ||
    die "projection report failed (rc=$prc, $f) for the first exclusive hold ($leg $slog): the pause is not consumed"
  mv "$R/PROJECTION-PENDING" "$R/FIRST-EXCL"
  setstate PAUSED-FOR-PROJECTION
  log "PAUSED-FOR-PROJECTION after the first exclusive hold ($leg): report to the settler; resume with run_l0.sh --continue"
  log "RESULT run_l0 rc=0 PAUSED-FOR-PROJECTION $(now)"; exit 0
}

run_leg() {   # run_leg <leg>: both tiers until COMPLETE; the first exclusive hold of the round pauses for the projection
  local leg=$1 k=0 pc pe disc
  [ -f "$R/PROJECTION-PENDING" ] && [ ! -f "$R/FIRST-EXCL" ] && pause_for_projection   # an unconsumed pause (L0-13)
  [ -d "$S/legs/$leg" ] || a1 "$leg"
  compgen -G "$S/legs/$leg.attempt-*" >/dev/null && die "$leg has an archived attempt directory (--new-attempt is forbidden)"
  while [ ! -f "$S/legs/$leg/MANIFEST.json" ]; do
    k=$((k+1)); [ $k -le $MAXS ] || die "$leg: more than $MAXS slices"
    disc=0; [ -f "$S/legs/$leg/plan.jsonl" ] || disc=1
    read -r pc pe < <(pending "$leg")
    [[ "${pc:-x}" =~ ^[0-9]+$ && "${pe:-x}" =~ ^[0-9]+$ ]] || die "$leg: the plan/journal could not be read (pending='$pc $pe')"
    if [ "$pc" -gt 0 ] || [ "$pe" -eq 0 ]; then
      slice "$leg" corun
      [ "$SL_COMPLETE" = 1 ] && break
      if [ "$disc" = 1 ]; then   # C807 L0-12: the leg's first slice, before its plan existed
        [ -f "$S/legs/$leg/plan.jsonl" ] || die "$leg: the first slice wrote no plan"
        if [ "$SL_ATT" = 0 ]; then
          case "$leg" in
            CERT-QB|CERT) log "PLAN-DISCOVERY $leg: a zero-attempt first slice (rc 5); tiers recomputed from the plan: $(pending "$leg")"; continue ;;
            *) die "$leg: a zero-attempt first slice (a plan-discovery slice is allowed for the certificate legs only, C807 L0-12)" ;;
          esac
        fi
      fi
      [ "$SL_ATT" = 0 ] && [ "$pc" -gt 0 ] && die "$leg: a co-run slice started no attempt with $pc co-run uid(s) pending"
    else
      slice "$leg" exclusive
      if [ ! -f "$R/FIRST-EXCL" ]; then echo "$leg $SL_LOG" > "$R/PROJECTION-PENDING"; pause_for_projection; fi
      [ "$SL_COMPLETE" = 1 ] && break
      [ "$SL_ATT" = 0 ] && die "$leg: an exclusive slice started no attempt with $pe exclusive uid(s) pending"
    fi
  done
  log "LEG $leg COMPLETE"
}

verify_leg() {   # verify_leg <leg> <rows>
  local leg=$1 want=$2 f=$R/hvb-verify-$1.log vrc tot exc her
  hvb verify "$RT" --leg "$leg" > "$f" 2>&1; vrc=$?; echo "rc=$vrc" >> "$f"
  bad_lines "$f" >/dev/null && die "kit-bug/traceback in $f"
  tot=$(sed -nE 's/^ERRCOUNT .* rows=([0-9]+) .*/\1/p' "$f" | paste -sd+ | bc)
  exc=$(sed -nE 's/^ERRCOUNT .* exception=([0-9]+) .*/\1/p' "$f" | paste -sd+ | bc)
  her=$(sed -nE 's/^ERRCOUNT .* harness_error=([0-9]+).*/\1/p' "$f" | paste -sd+ | bc)
  log "STEP verify-$leg rc=$vrc rows=$tot exception=$exc harness_error=$her lines=$(grep -c '^ERRCOUNT' "$f")"
  log "JOURNAL $S/legs/$leg/cells.jsonl sha256=$(sha256sum < "$S/legs/$leg/cells.jsonl" | cut -c1-64) lines=$(wc -l < "$S/legs/$leg/cells.jsonl")"
  [ "$vrc" = 0 ] && [ "$tot" = "$want" ] && [ "$exc" = 0 ] && [ "$her" = 0 ] || die "$leg verify rc=$vrc rows=$tot (want $want) exception=$exc harness_error=$her"
}

ready_verify() {   # ready_verify <file> <identity|full> <tag>: C807 L0-10, ready_check.py --verify-record against the live round
  local f=$1 mode=$2 tag=$3 cfg blob out vrc
  cfg=$(live_config) || die "READY verify ($tag): the kit loader gave no config_sha256"
  blob=$(pinned_blob ready_check.py); [[ "$blob" =~ ^[0-9a-f]{40}$ ]] || die "READY verify ($tag): no single INSTRUMENTS.txt pin for legs/ready_check.py"
  out=$( (cd "$TMPDIR" && pyl "$LEGS/ready_check.py" "$RT" --verify-record "$f" --verify-mode "$mode" --want-config "$cfg" --want-blob "$blob") 2>&1); vrc=$?
  echo "$out" | while read -r x; do log "     $x"; done
  log "STEP READY-VERIFY $tag mode=$mode rc=$vrc config_sha256=$cfg pinned_blob=$blob"
  [ "$vrc" = 0 ] || die "READY verify ($tag, $mode): the READY document does not match the live round id / config / pinned checker blob / counts (rc=$vrc)"
}

decide_outcome() {   # C807 L0-14: exactly one `ROW L<n> when ...` line and one matching `DECISION ...` line
  local f=$1 rows decs row dec
  rows=$(grep -cE '^ROW L[123] when ' "$f"); decs=$(grep -cE '^DECISION ' "$f")
  [ "$rows" = 1 ] && [ "$decs" = 1 ] || die "decide output: $rows ROW line(s) and $decs DECISION line(s) (want exactly one each)"
  row=$(sed -nE 's/^ROW (L[123]) when .*/\1/p' "$f"); dec=$(sed -nE 's/^DECISION (.*)$/\1/p' "$f")
  case "$row:$dec" in
    L1:STOP\ ?*|L2:SHIP-CAP|L3:NOTHING) log "OUTCOME $dec row=$row" ;;
    *) die "decide output: row $row with DECISION '$dec' is not one of L1/STOP <id>, L2/SHIP-CAP, L3/NOTHING" ;;
  esac
}

main() {
  for a in "$@"; do
    if [ "${want_id:-0}" = 1 ]; then CLEAR=$a; want_id=0; continue; fi
    case "$a" in --dry) DRY=1 ;; --continue) CONT=1 ;; --clear-failed) want_id=1 ;;
      *) echo "usage: run_l0.sh [--dry|--continue|--clear-failed <settler ruling id>]"; exit 2 ;; esac
  done
  [ "${want_id:-0}" = 1 ] && { echo "--clear-failed needs a settler ruling id"; exit 2; }
  mkdir -p "$R/tmp"; export TMPDIR=$R/tmp
  cd "$WT" || exit 2
  log "RUN_L0 start $(now) dry=$DRY continue=$CONT clear_failed=${CLEAR:--} head=$(git rev-parse HEAD) runner_blob=$(git hash-object "$LEGS/run_l0.sh") kit_tree=$(cat "$KIT/KIT-TREE") state=$(state)"
  [ "$(cat "$KIT/KIT-TREE")" = "$KIT_TREE" ] || die "kit tree $(cat "$KIT/KIT-TREE") != $KIT_TREE"

  # -------------------------------------------------------------------------------------------- clear-failed (L0-12)
  if [ -n "$CLEAR" ]; then
    [ $DRY = 0 ] && [ $CONT = 0 ] || die "--clear-failed is used alone"
    [[ "$CLEAR" =~ ^[A-Za-z0-9][A-Za-z0-9._:/-]{0,63}$ ]] || die "--clear-failed '$CLEAR': not a ruling id"
    [ "$(state)" = FAILED ] && [ -f "$R/FAILED" ] || die "--clear-failed: state is $(state), not FAILED"
    local prior; prior=$(sed -nE 's/^prior=(\S+).*/\1/p' "$R/FAILED" | head -1)
    [ -n "$prior" ] && [ "$prior" != FAILED ] || die "--clear-failed: $R/FAILED names no interrupted state"
    log "CLEAR-FAILED ruling=$CLEAR prior=$prior failed: $(sed -nE 's/^prior=\S+ //p' "$R/FAILED") $(now)"
    mv "$R/FAILED" "$R/FAILED.cleared-$(date -u +%Y%m%dT%H%M%SZ)"
    setstate "$prior"
    log "RESULT run_l0 rc=0 CLEARED (ruling $CLEAR); resume with run_l0.sh --continue $(now)"; exit 0
  fi

  # -------------------------------------------------------------------------------------------- dry
  if [ $DRY = 1 ]; then
    local out rc
    out=$(hvb check "$RT" 2>&1); rc=$?
    echo "$out" > "$R/hvb-check-dry.log"
    log "DRY step 2 hvb check rc=$rc $(echo "$out" | grep -E '^(TOTAL|FWER|RESULT)' | tr '\n' '|') config_sha256=$(live_config)"
    [ $rc = 0 ] || die "hvb check rc=$rc"
    bad_lines "$R/hvb-check-dry.log" >/dev/null && die "kit-bug in hvb check"
    A1J=$R/A1-dry.jsonl a1 dry
    gate 0
    log "DRY store $S $([ -e "$S" ] && echo EXISTS || echo absent); state $(state); gate $([ "$GFAIL" = 0 ] && echo GREEN || echo PENDING)"
    log "RESULT run_l0 rc=0 dry (no hold, no store write, no row) $(now)"; exit 0
  fi

  # -------------------------------------------------------------------------------------------- stages
  local st rc vrc c
  st=$(state)
  [ "$st" = FAILED ] && die "state FAILED ($(cat "$R/FAILED" 2>/dev/null)): only run_l0.sh --clear-failed <settler ruling id> clears it"
  [ $CONT = 0 ] && [ "$st" != NONE ] && die "state file $R/STATE exists ($st): pass --continue"
  [ $CONT = 1 ] && [ "$st" = NONE ] && die "--continue with no state file"
  [ -z "$(git status --porcelain -- "$RREL")" ] || die "round dir has uncommitted changes"
  ARMED=1

  if [ "$st" = NONE ]; then
    [ ! -e "$S/legs" ] || die "store $S already has legs/ with no state file"
    hvb check "$RT" > "$R/hvb-check.log" 2>&1; rc=$?
    log "STEP 2 check rc=$rc $(grep -E '^(TOTAL|RESULT)' "$R/hvb-check.log" | tr '\n' ' ') config_sha256=$(live_config)"
    bad_lines "$R/hvb-check.log" >/dev/null && die "kit-bug in hvb check"
    [ $rc = 0 ] || die "hvb check rc=$rc"
    setstate CHECK; st=CHECK
  fi
  if [ "$st" = CHECK ]; then
    $BL -- setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb build "$RT" > "$R/hvb-build.log" 2>&1; rc=$?
    log "STEP 3 build rc=$rc $(grep -E '^(BUILT|BUILD|REUSE|RESULT)' "$R/hvb-build.log" | tr '\n' ' ')"
    bad_lines "$R/hvb-build.log" >/dev/null && die "kit-bug in hvb build"
    [ $rc = 0 ] || die "hvb build rc=$rc"
    binaries_check
    setstate BUILD; st=BUILD
  fi
  if [ "$st" = BUILD ]; then
    $BL -- setsid -w env PYTHONPATH="$KIT" "$PY" -m hvb mode "$RT" > "$R/hvb-mode.log" 2>&1; rc=$?
    log "STEP 4 mode rc=$rc $(grep -E '^(MODE|RESULT)' "$R/hvb-mode.log" | tr '\n' ' ')"
    bad_lines "$R/hvb-mode.log" >/dev/null && die "kit-bug in hvb mode"
    [ $rc = 0 ] || die "hvb mode rc=$rc"
    setstate PAUSED-FOR-FREEZE
    log "PAUSED-FOR-FREEZE: steps 5-6 (rehearsal records, FREEZE.json) are the settler's commits; then run_l0.sh --continue"
    log "RESULT run_l0 rc=0 PAUSED-FOR-FREEZE $(now)"; exit 0
  fi
  if [ "$st" = PAUSED-FOR-FREEZE ]; then gate 1; setstate GATE; st=GATE; fi
  if [ "$st" = PAUSED-FOR-PROJECTION ]; then log "RESUME after the projection pause (FIRST-EXCL: $(cat "$R/FIRST-EXCL"))"; st=GATE; fi
  if [ "$st" = GATE ]; then
    run_leg EA; run_leg EAN
    setstate LEGS-EA-EAN; st=LEGS-EA-EAN
  fi
  if [ "$st" = LEGS-EA-EAN ]; then
    verify_leg EA 8568; verify_leg EAN 276
    for c in walls errors budget; do
      (cd "$TMPDIR" && pyl "$LEGS/journal_read.py" "$c" "$RT" --legs EA,EAN) > "$R/journal-$c.log" 2>&1; rc=$?
      log "STEP 10 journal_read $c rc=$rc $(grep -E '^(BUDGET|RESULT)' "$R/journal-$c.log" | tr '\n' ' ')"
      [ $rc = 0 ] || die "journal_read $c rc=$rc (errors rc 1 = a reproduced co-run error; budget rc 1 = BUDGET-EXCEEDED, STOP 9)"
    done
    setstate READ10; st=READ10
  fi
  if [ "$st" = READ10 ]; then
    run_leg CERT-QB
    mkdir -p "$OUT"
    (cd "$TMPDIR" && pyl "$LEGS/corun_nr.py" "$RT" --out "$OUT/v2qb" --condition V2-QB) > "$R/corun_nr-v2qb.log" 2>&1; rc=$?
    log "STEP 11 corun_nr V2-QB rc=$rc $(grep -E '^(FILTER|RESULT)' "$R/corun_nr-v2qb.log" | tr '\n' ' ')"
    [ $rc = 0 ] || die "corun_nr V2-QB rc=$rc"
    vrc=$("$PY" -c 'import json,sys; print(json.load(open(sys.argv[1]))["verdict"]["rc"])' "$OUT/v2qb/filtered/V2-QB.verdict.json")
    log "STEP 11 V2-QB verdict rc=$vrc"
    [ "$vrc" = 0 ] || die "V2-QB verdict rc=$vrc (rc 1 = a false certificate on a QB row, DECL D-12 rule 7; rc 2/3 = a refusal): STOP before CERT"
    setstate CERT-QB; st=CERT-QB
  fi
  if [ "$st" = CERT-QB ]; then run_leg CERT; setstate CERT; st=CERT; fi
  if [ "$st" = CERT ]; then
    mkdir -p "$OUT"; rm -f "$OUT/READY.source.json"   # produced fresh here, immediately before it is recorded (L0-10)
    (cd "$TMPDIR" && pyl "$LEGS/ready_check.py" "$RT" --out "$OUT/READY.source.json" --runner-log "$L" --a1-records "$A1J") > "$R/ready_check.log" 2>&1; rc=$?
    log "STEP 13 ready_check rc=$rc $(grep -E '^(FAIL|READY|RESULT)' "$R/ready_check.log" | tr '\n' ' ')"
    bad_lines "$R/ready_check.log" >/dev/null && die "traceback in ready_check"
    [ $rc = 0 ] || [ $rc = 1 ] || die "ready_check rc=$rc (unreadable input)"
    [ -f "$OUT/READY.source.json" ] || die "ready_check wrote no $OUT/READY.source.json"
    [ $rc = 1 ] && log "NOTE READY is false: recorded as is; the pre-decide check (counts) or the decision then STOPs on it"
    ready_verify "$OUT/READY.source.json" identity source
    hvb precondition record "$RT" READY --from "$OUT/READY.source.json" > "$R/precondition-READY.log" 2>&1; rc=$?
    log "STEP 13 precondition record READY rc=$rc $(grep -E '^(PRECONDITION|RESULT)' "$R/precondition-READY.log" | tr '\n' ' ')"
    [ $rc = 0 ] || die "hvb precondition record READY rc=$rc"
    setstate READY; st=READY
  fi
  if [ "$st" = READY ]; then
    (cd "$TMPDIR" && pyl "$LEGS/corun_nr.py" "$RT" --out "$OUT" --all) > "$R/corun_nr-all.log" 2>&1; rc=$?
    log "STEP 14 corun_nr --all rc=$rc $(grep -cE '^FILTER' "$R/corun_nr-all.log") FILTER lines $(grep -E '^RESULT' "$R/corun_nr-all.log")"
    [ $rc = 0 ] || die "corun_nr --all rc=$rc"
    setstate FILTER; st=FILTER
  fi
  if [ "$st" = FILTER ]; then
    ready_verify "$S/preconditions/READY.json" full recorded   # immediately before decide (L0-10)
    hvb decide "$RT" "$OUT"/filtered/*.verdict.json > "$R/decide.log" 2>&1; rc=$?
    log "STEP 15 decide rc=$rc"; while read -r x; do log "     $x"; done < "$R/decide.log"
    bad_lines "$R/decide.log" >/dev/null && die "kit-bug in decide"
    [ $rc = 0 ] || die "hvb decide rc=$rc: a decide refusal is a STOP (DECL D-12 rule 1), never a NOTHING"
    decide_outcome "$R/decide.log"
    setstate DONE
    log "RESULT run_l0 rc=0 DONE (step 16, LAND, is not run by this script) $(now)"; exit 0
  fi
  [ "$st" = DONE ] && { log "RESULT run_l0 rc=0 DONE already"; exit 0; }
  die "unknown state $st"
}

[ "${BASH_SOURCE[0]}" = "$0" ] && main "$@"
return 0 2>/dev/null || exit 0

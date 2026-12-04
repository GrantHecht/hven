#!/usr/bin/env bash
# QPD I-21 wall_rerun.sh (DECLARATION-QPD D-6.2 I-21, D-8, D-5.1 P18) for runcells2 legs (the kit's solo-confirm serves kit legs).
#   wall_rerun.sh --leg LEG --corun SUBRUN --diffs FILE --rerun-root RR --box-lane-log LOG [--wall S]
# Runs inside ONE exclusive hold it does not take itself:  box-lane --exclusive -- setsid -w wall_rerun.sh ... >> LOG 2>&1
# Re-runs each DIFF (one co-run task per line of FILE; each must be a co-run wall: a .row without CELL_END plus runcells2's
# timeout record) ALONE, one after another, through I-25 (`--rerun --width 1`, the co-run's leg, run, binary and profile), with
# the co-run's own wall unless --wall names another declared wall of the leg (P18's normal wall).  Each re-run is its own I-25
# sub-run under RR/<seq>-<task>-w<wall>/; a mapping line (leg, run, profile, binary, task = cell, member, co-run row, re-run
# row, wall, outcome REPLACING | REPRODUCED-WALL | CRASH) is appended to RR/MAPPING.txt.  The co-run sub-run is never edited:
# its file manifest (sha256 of every file) is recorded as RR/CORUN-MANIFEST.<profile>.json before the first re-run and checked
# unchanged after the last; the reader (qpdcore) applies the replacement through the mapping.
# rc 0 = every DIFF re-run and recorded; rc 1 = an I-25 re-run failed to complete; rc 2 = refused before any re-run: R-SELF (leg-scoped, I-RSELF-LEG),
# INTERP, ARGS, HOLD (the box-lane log shows no exclusive hold / BOX_LANE is not all), NOT-A-WALL, BUDGET (the leg's re-runs,
# recorded ones plus these, exceed D-8's 60), CORUN-CHANGED, WALLS-MISSING.
# G6 SCOPE (settler ruling C763 task 4; DECLARATION-QPD D-8 last bullet, PREFREEZE-GATES-r4 r4-3.3; EXEC M-5): leg G6 (I-25 run
# nlp5, QB corpus-lane build, wall 300 s) and the rehearsal pseudo-leg REHEARSAL-QC (I-25's committed health roster).  G6 has one
# arm, so EVERY wall of the co-run sub-run is re-run alone ("every QB dnf_wall row among the G6 rows is re-run alone, box-lane
# --exclusive, under the same wall"): the DIFF list must equal the sub-run's walls exactly (a wall left out: rc 2
# WALLS-MISSING); the wall is the co-run's own (300 s).  The local BUDGET check counts this rerun root's MAPPING.txt only; G6's
# cap of 60 over its kit exclusive re-runs AND these is `legs/journal_read.py budget --rows-reruns G6=<MAPPING.txt>` (EXEC M-3).
set -uo pipefail
legs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); round=$(dirname "$legs"); self="$legs/wall_rerun.sh"; instr="$round/INSTRUMENTS.txt"
SELF_REL=legs/wall_rerun.sh; BUDGET=60
utc() { date -u +%Y-%m-%dT%H:%M:%SZ; }
refuse() { echo "$1 $2"; echo "RESULT wall_rerun rc=2 $1"; exit 2; }
blob=$(git hash-object "$self"); echo "INSTRUMENT $SELF_REL blob $blob"; echo "STAMP host=$(hostname) utc=$(utc) argv=$*"
# ---- R-SELF, leg-scoped (INTERPRETATIONS-QPD I-RSELF-LEG): the INSTRUMENTS.txt line for this file whose legs={...} covers
# --leg (pre-scanned here; every other argument is parsed below), checked by legs/qpdcore.py's self_check (one implementation)
pre_leg=""; prev=""; for a in "$@"; do [ "$prev" = --leg ] && pre_leg=$a; prev=$a; done
: "${HVB_DATA:?HVB_DATA is not set}"; PY="$HVB_DATA/venvs/kit-p5/bin/python"
rs=$("$PY" "$legs/qpdcore.py" rself --rel "$SELF_REL" --path "$self" --leg "$pre_leg" 2>&1); rsrc=$?
[ "$rsrc" = 0 ] || refuse R-SELF "$(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //') (qpdcore rself rc $rsrc)"
printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1
pin_sha=$(grep -oE 'kit-p5\.pip-freeze\.txt, sha256 [0-9a-f]{64}' "$instr" | awk '{print $3}')
pin_ver=$(grep -oE '\), Python [0-9]+\.[0-9]+\.[0-9]+, created' "$instr" | awk '{print $3}' | tr -d ,)
live_sha=$("$PY" -m pip freeze 2>/dev/null | sha256sum | cut -c1-64); live_ver=$("$PY" -c 'import sys; print(sys.version.split()[0])' 2>/dev/null)
[ -n "$pin_sha" ] && [ "$live_sha" = "$pin_sha" ] && [ "$live_ver" = "$pin_ver" ] || refuse INTERP "python $PY $live_ver freeze $live_sha != pinned $pin_ver $pin_sha"
echo "INTERP python=$PY version=$live_ver freeze_sha256=$live_sha"

leg=""; corun=""; diffs=""; rr=""; bll=""; wall=""
while [ $# -gt 0 ]; do
  case "$1" in --leg) leg=${2:-}; shift 2 ;; --corun) corun=${2:-}; shift 2 ;; --diffs) diffs=${2:-}; shift 2 ;;
    --rerun-root) rr=${2:-}; shift 2 ;; --box-lane-log) bll=${2:-}; shift 2 ;; --wall) wall=${2:-}; shift 2 ;;
    *) refuse ARGS "unknown argument $1" ;; esac
done
[ -n "$leg" ] && [ -f "$corun/RUN.prov" ] && [ -f "$diffs" ] && [ -n "$rr" ] && [ -n "$bll" ] || refuse ARGS "need --leg --corun SUBRUN(with RUN.prov) --diffs FILE --rerun-root --box-lane-log"
corun=$(realpath "$corun"); prov() { sed -n "s/^$1=//p" "$corun/RUN.prov" | head -1; }
[ "$(prov leg)" = "$leg" ] || refuse ARGS "co-run $corun is leg $(prov leg), not $leg"
[ "$(prov rerun)" = 0 ] && [ "$(prov width)" = 4 ] || refuse ARGS "co-run $corun is not a co-run sub-run (width $(prov width), rerun $(prov rerun))"
run=$(prov run); bid=$(prov binary_id); prof=$(prov env_profile); cwall=$(prov timeout_s)
[ -n "$wall" ] || wall=$cwall
case "$leg" in G1-B) walls=3600 ;; REHEARSAL) walls=600 ;; P18) walls="1 3600" ;; G6|REHEARSAL-QC) walls=300 ;;
  *) refuse ARGS "leg $leg has no declared re-run (runcells2 legs at this blob: G1-B, P18, REHEARSAL, G6, REHEARSAL-QC)" ;; esac
case " $walls " in *" $wall "*) ;; *) refuse ARGS "wall $wall s is not a declared wall of leg $leg ($walls)" ;; esac
[ "$leg" = P18 ] || [ "$wall" = "$cwall" ] || refuse ARGS "a $leg re-run uses the co-run's own wall $cwall s (D-8), not $wall"

# ---- HOLD: the exclusive hold (D-6.2 I-21: rc 2 if the box-lane log shows no exclusive hold)
[ "${BOX_LANE:-}" = all ] || refuse HOLD "BOX_LANE=${BOX_LANE:-unset}: a re-run needs the box-lane --exclusive hold"
[ -f "$bll" ] || refuse HOLD "box-lane log $bll does not exist"
acq=$(grep -E '^box-lane: (lane [01]|exclusive) acquired ' "$bll" | tail -1)
[ "${acq#box-lane: exclusive acquired}" != "$acq" ] || refuse HOLD "the box-lane log's last hold is '$acq', not an exclusive hold"
echo "HOLD exclusive '${acq#box-lane: }'"

# ---- the DIFF list: every entry a co-run wall
mapfile -t dl < <(grep -v '^#' "$diffs" | grep .)
[ "${#dl[@]}" -gt 0 ] || refuse ARGS "the DIFF list $diffs is empty"
[ "$(printf '%s\n' "${dl[@]}" | sort | uniq -d | head -1)" = "" ] || refuse ARGS "a task listed twice in $diffs"
for t in "${dl[@]}"; do
  awk -F'\t' -v t="$t" '$1==t{f=1} END{exit !f}' "$corun/tasks.tsv" || refuse NOT-A-WALL "$t is not a task of $corun"
  ! grep -qx CELL_END "$corun/$t.row" 2>/dev/null || refuse NOT-A-WALL "$t.row has CELL_END: it reached a status"
  grep -qE "^ *[0-9.]+s done $t rc=124\$" "$corun/runcells2.log" || refuse NOT-A-WALL "$t has no timeout record in $corun/runcells2.log (a crash, not a wall)"
done
# ---- G6 (r4-3.3): every wall of the co-run sub-run is in the list (one arm: no NOT-REACHED; every wall is re-run)
if [ "$leg" = G6 ] || [ "$leg" = REHEARSAL-QC ]; then
  allw=$(sed -nE 's/^ *[0-9.]+s done (.+) rc=124$/\1/p' "$corun/runcells2.log" | while read -r t; do grep -qx CELL_END "$corun/$t.row" 2>/dev/null || echo "$t"; done | sort -u)
  miss=$(comm -23 <(printf '%s\n' "$allw" | grep .) <(printf '%s\n' "${dl[@]}" | sort -u) | head -3 | paste -sd, -)
  [ -z "$miss" ] || refuse WALLS-MISSING "leg $leg re-runs EVERY wall of $corun (r4-3.3); not listed: $miss"
  echo "G6-WALLS $(printf '%s\n' "$allw" | grep -c .) walls in $corun, all listed"
fi
# ---- BUDGET (D-8: at most 60 solo re-runs per leg; the recorded ones count)
mkdir -p "$rr"; map="$rr/MAPPING.txt"; touch "$map"
done_n=$(grep -cP "\tleg=$leg\t" "$map" || true); done_n=${done_n:-0}
[ $((done_n + ${#dl[@]})) -le $BUDGET ] || refuse BUDGET "leg $leg: $done_n recorded + ${#dl[@]} requested re-runs > the walls budget $BUDGET (D-8; a STOP for a settler ruling)"
echo "DIFFS ${#dl[@]} (recorded before: $done_n; budget $BUDGET) co-run=$corun leg=$leg run=$run binary=$bid profile=$prof wall=${wall}s"
# ---- the co-run manifest (never edited)
manf="$rr/CORUN-MANIFEST.$prof.json"
cur=$(cd "$legs" && "$PY" -c 'import json, sys, qpdcore; print(json.dumps(qpdcore.corun_manifest(sys.argv[1]), sort_keys=True))' "$corun") || refuse ARGS "cannot hash $corun"
if [ -f "$manf" ]; then [ "$(cat "$manf")" = "$cur" ] || refuse CORUN-CHANGED "$corun differs from its recorded manifest $manf"
else printf '%s' "$cur" > "$manf"; fi
echo "CORUN-MANIFEST $manf sha256=$(sha256sum "$manf" | cut -c1-64)"

rc_all=0; seq=$done_n
for t in "${dl[@]}"; do
  seq=$((seq+1)); out="$rr/$(printf '%03d' $seq)-$t-w$wall"
  [ ! -e "$out" ] || refuse ARGS "re-run directory $out exists"
  mkdir -p "$out"; awk -F'\t' -v t="$t" '$1==t' "$corun/tasks.tsv" > "$out.task.tsv"
  echo "RERUN $seq $t wall=${wall}s -> $out"
  bash "$legs/runcells_qpd.sh" --leg "$leg" --run "$run" --binary "$bid" --tasks "$out.task.tsv" --width 1 --out "$out" \
       --box-lane-log "$bll" --rerun --wall "$wall" 2>&1 | sed 's/^/  I-25 /'
  irc=${PIPESTATUS[0]}
  sub="$out/$prof"; row="$sub/$t.row"
  if [ "$irc" = 2 ]; then echo "I-25 refused the re-run of $t (rc 2)"; echo "RESULT wall_rerun rc=2 I-25"; exit 2; fi
  if grep -qx CELL_END "$row" 2>/dev/null; then oc=REPLACING
  elif grep -qE "^ *[0-9.]+s done $t rc=124\$" "$sub/runcells2.log" 2>/dev/null; then oc=REPRODUCED-WALL
  else oc=CRASH; rc_all=1; fi
  [ "$irc" = 0 ] || rc_all=1
  printf 'utc=%s\tleg=%s\trun=%s\tprofile=%s\tbinary_id=%s\ttask=%s\tmember=%s\tcorun_row=%s\trerun_row=%s\trerun_subrun=%s\twall_s=%s\tcorun_wall_s=%s\toutcome=%s\tinstrument=%s:%s\n' \
    "$(utc)" "$leg" "$run" "$prof" "$bid" "$t" "${t##*__}" "$corun/$t.row" "$row" "$sub" "$wall" "$cwall" "$oc" "$SELF_REL" "$blob" >> "$map"
  echo "MAPPED $t outcome=$oc rerun_row=$row"
done
now=$(cd "$legs" && "$PY" -c 'import json, sys, qpdcore; print(json.dumps(qpdcore.corun_manifest(sys.argv[1]), sort_keys=True))' "$corun")
[ "$now" = "$(cat "$manf")" ] || { echo "CORUN-CHANGED $corun changed during the re-runs"; echo "RESULT wall_rerun rc=2 CORUN-CHANGED"; exit 2; }
echo "CORUN unchanged ($(printf '%s' "$now" | sha256sum | cut -c1-16))"
echo "RESULT wall_rerun rc=$rc_all"; exit "$rc_all"

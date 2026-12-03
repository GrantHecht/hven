#!/usr/bin/env bash
# QPD I-2 preflight_leg.sh <leg> (DECLARATION-QPD D-3 stage 2 item 4, D-6.2 I-2; C739 ruling 8): every leg's FIRST act.
# rc 0 iff all of these hold for the leg (D-6.2 I-2):
#   - every instrument the leg names (D-7) and every file of its declared closure has exactly one INSTRUMENTS.txt line whose
#     legs={...} set covers the leg (leg-scoped, INTERPRETATIONS-QPD I-RSELF-LEG; checked by legs/qpdcore.py rself) and whose
#     blob equals the working tree's, the file is committed at HEAD with that blob, and legs/rehearsal/<leg>.txt holds a
#     `REHEARSED <path> <blob> <evidence> <sha256> PASS` line for each rehearsed instrument at its current blob, the evidence
#     file committed and hashing to the sha256 (an OPEN or FAIL line, a stale blob, a missing line: not all PASS);
#   - the BINARIES record lines of the leg's arms / diagnostic ids exist and each lane binary on disk hashes to its line;
#   - the harness checkout is at its declared sha;
#   - the decoded instance of every CUTEst problem of the leg's task lists is present and equals the committed manifest;
#   - I-26 returns rc 0 over every problem name of the leg's task lists;
#   - legs/PREMISES-RESOLVED.txt records the leg's premises as RESOLVED (and P13 branch (a) for a corpus leg);
#   - for a corpus leg of a QPD arm, the R-MODE k-mapping is committed (no corpus leg has a table at this blob).
# rc 1 otherwise; rc 2 on an unknown leg, a missing INSTRUMENTS.txt, this script's own R-SELF (leg-scoped: the line whose
# legs={...} covers <leg>), or a missing or ambiguous pin input -- a BINARIES record key of the leg matched by no line (C741
# ruling 2: refusal class, D-13 case 29) or by more than one line (settler ruling 2026-12-03); REFUSE line, token PIN-INPUT;
# every other check still runs and prints.  Every failing check prints
# its line; nothing is fixed.  At this blob the check table is G1-B's; every other D-7 leg is rc 1 (no table: its instruments
# are not yet committed), so the script never passes a leg it cannot check.  The leg is checked against the closed D-7 list
# (plus REHEARSAL-RSELF, the R-SELF rehearsal's pseudo-leg) BEFORE R-SELF, so an unknown leg is rc 2 LEG; R-SELF follows, so
# a leg this blob's INSTRUMENTS.txt line does not cover is rc 2 R-SELF (G1-B itself stays pinned to the G1-B blob's line).
set -uo pipefail
legs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); round=$(dirname "$legs"); self="$legs/preflight_leg.sh"; instr="$round/INSTRUMENTS.txt"
SELF_REL=legs/preflight_leg.sh; leg=${1:-}
utc() { date -u +%Y-%m-%dT%H:%M:%SZ; }
blob=$(git hash-object "$self"); echo "INSTRUMENT $SELF_REL blob $blob"; echo "STAMP host=$(hostname) utc=$(utc) leg=$leg commit=$(git -C "$round" rev-parse HEAD)"
[ -f "$instr" ] || { echo "R-SELF no INSTRUMENTS.txt at $instr"; echo "RESULT preflight rc=2 R-SELF"; exit 2; }
case "$leg" in
  G1-B|L-BUILD|L-MUT|L-LEAN|L-SEAM|G6|E-R|N-CAP|N0|N1|N-R|E-A|Q|STAB|COMP|EP|GEN|LAND|CI|REHEARSAL-RSELF) ;;
  *) echo "LEG unknown leg '$leg' (D-7)"; echo "RESULT preflight rc=2 LEG"; exit 2 ;;
esac
: "${HVB_DATA:?HVB_DATA is not set}"; PY="$HVB_DATA/venvs/kit-p5/bin/python"
# R-SELF, leg-scoped (I-RSELF-LEG): this script's line whose legs={...} covers <leg>, through legs/qpdcore.py rself
rs=$("$PY" "$legs/qpdcore.py" rself --rel "$SELF_REL" --path "$self" --leg "$leg" 2>&1); rsrc=$?
[ "$rsrc" = 0 ] || { echo "R-SELF $(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //') (qpdcore rself rc $rsrc)"; echo "RESULT preflight rc=2 R-SELF"; exit 2; }
printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1
case "$leg" in
  G1-B) ;;
  *) echo "TABLE leg $leg has no check table at this blob (its instruments are not committed for it); not cleared"; echo "RESULT preflight rc=1 TABLE"; exit 1 ;;
esac
bad=0; ref=0; fail() { echo "FAIL $1 $2"; bad=$((bad+1)); }; ok() { echo "ok   $1 $2"; }; refuse() { echo "REFUSE $1 $2"; ref=$((ref+1)); }
# interpreter pin (ruling 10: shims print INTERP themselves)
pin_sha=$(grep -oE 'kit-p5\.pip-freeze\.txt, sha256 [0-9a-f]{64}' "$instr" | awk '{print $3}')
pin_ver=$(grep -oE '\), Python [0-9]+\.[0-9]+\.[0-9]+, created' "$instr" | awk '{print $3}' | tr -d ,)
live_sha=$("$PY" -m pip freeze 2>/dev/null | sha256sum | cut -c1-64); live_ver=$("$PY" -c 'import sys; print(sys.version.split()[0])' 2>/dev/null)
if [ -n "$pin_sha" ] && [ "$live_sha" = "$pin_sha" ] && [ "$live_ver" = "$pin_ver" ]; then ok INTERP "python=$PY version=$live_ver freeze_sha256=$live_sha"
else fail INTERP "python $PY $live_ver freeze $live_sha != pinned $pin_ver $pin_sha"; fi

# ---- G1-B's table (D-7: I-19, I-21, I-25, I-26; the I-3 core; I-19's and I-25's declared closure; the data files they read)
HARNESS=/home/ghecht/Projects/hven-bench-qpdr-i19; HARNESS_SHA=56fa03fdf40acb38275f0a46058ddbd2da925f0e
REHEARSED_INSTR="legs/g1b_read.py legs/qpdcore.py legs/wall_rerun.sh legs/runcells_qpd.sh legs/holdout_check.py"
CLOSURE="tools/band.py tools/calib_extra.py tools/g1_control.py tools/diaglines.py tools/runcells2.py tools/tasks_pdiv26.tsv legs/lbuild/BINARIES-extra.txt legs/TOPOLOGY.txt"
DATA="legs/COLUMNS-QB-row.txt legs/MEASURE-COLUMNS.txt legs/diag/DIAG-COLUMNS.txt legs/g1b/tasks_g1bR.tsv legs/g1b/tasks_g1bS.tsv legs/g1b/decoded-i19.sha256 legs/PREMISES-RESOLVED.txt"
TASKS="tools/tasks_pdiv26.tsv legs/g1b/tasks_g1bR.tsv legs/g1b/tasks_g1bS.tsv"
PREMISES="P18"
repo_sub=$(git -C "$round" rev-parse --show-prefix)
for f in $REHEARSED_INSTR $CLOSURE $DATA; do
  p="$round/$f"; [ -f "$p" ] || { fail INSTRUMENT "$f missing"; continue; }
  b=$(git hash-object "$p"); hb=$(git -C "$round" rev-parse "HEAD:$repo_sub$f" 2>/dev/null)
  [ "$hb" = "$b" ] || { fail INSTRUMENT "$f working-tree blob $b != committed $hb (uncommitted or changed)"; continue; }
  case " $DATA " in *" $f "*) ok COMMITTED "$f $b"; continue ;; esac
  rs=$("$PY" "$legs/qpdcore.py" rself --rel "$f" --path "$p" --leg "$leg" 2>&1) \
    || { fail INSTRUMENT "$f: $(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //')"; continue; }
  ok INSTRUMENT "$f $b (the line for leg $leg)"
done
ev="$legs/rehearsal/G1-B.txt"
if [ ! -f "$ev" ] || [ "$(git -C "$round" rev-parse "HEAD:${repo_sub}legs/rehearsal/G1-B.txt" 2>/dev/null)" != "$(git hash-object "$ev")" ]; then
  fail REHEARSAL "legs/rehearsal/G1-B.txt missing or not committed"
else
  for f in $REHEARSED_INSTR; do
    b=$(git hash-object "$round/$f")
    line=$(grep -E "^REHEARSED $f $b " "$ev" | tail -1)
    if [ -z "$line" ]; then fail REHEARSAL "$f: no REHEARSED line at its current blob $b"; continue; fi
    set -- $line; evf=$4; evs=$5; st=$6
    [ "$st" = PASS ] || { fail REHEARSAL "$f $b: evidence status $st (not all PASS)"; continue; }
    [ -f "$round/$evf" ] && [ "$(sha256sum "$round/$evf" | cut -c1-64)" = "$evs" ] && [ "$(git -C "$round" rev-parse "HEAD:$repo_sub$evf" 2>/dev/null)" = "$(git hash-object "$round/$evf")" ] \
      || { fail REHEARSAL "$f: evidence $evf missing, uncommitted or not hashing to $evs"; continue; }
    ok REHEARSAL "$f $b $evf PASS"
  done
fi
# ---- BINARIES (the leg's binaries: QB lane=i19 declare, QB+pdiv6 diag)
x="$round/legs/lbuild/BINARIES-extra.txt"
for k in "declare	arm=QB	lane=i19	" "diag	diag_id=QB+pdiv6	"; do
  l=$(grep -F "$k" "$x" 2>/dev/null); c=$(printf '%s' "$l" | grep -c .)
  [ "$c" = 0 ] && { refuse BINARIES "$(printf '%s' "$k" | tr '\t' ' ')line count 0 (need 1): a missing pin input (refusal class, C741 ruling 2)"; continue; }
  [ "$c" = 1 ] || { refuse BINARIES "$(printf '%s' "$k" | tr '\t' ' ')line count $c (need 1): an ambiguous pin input (refusal class, settler ruling 2026-12-03)"; continue; }
  lp=$(printf '%s' "$l" | tr '\t' '\n' | sed -n 's/^lane_path=//p'); ls_=$(printf '%s' "$l" | tr '\t' '\n' | sed -n 's/^lane_sha256=//p')
  [ -f "$lp" ] && [ "$(sha256sum "$lp" | cut -c1-64)" = "$ls_" ] && ok BINARIES "$lp $ls_" || fail BINARIES "$lp does not hash to its line ($ls_)"
done
# ---- harness at its sha; decoded instances equal the manifest; I-26 over the task lists
[ "$(git -C "$HARNESS" rev-parse HEAD 2>/dev/null)" = "$HARNESS_SHA" ] && ok HARNESS "$HARNESS $HARNESS_SHA" || fail HARNESS "$HARNESS is not at $HARNESS_SHA"
man="$round/legs/g1b/decoded-i19.sha256"
for pb in $(cat $(printf "$round/%s " $TASKS) | cut -f2 | sort -u); do
  [ -f "$HARNESS/.scratch/h3/decoded/$pb/libpb.so" ] || fail DECODED "$pb: no decoded libpb.so"
  grep -q "  $pb/libpb.so\$" "$man" || fail DECODED "$pb: not in the decoded manifest"
done
if (cd "$HARNESS/.scratch/h3/decoded" 2>/dev/null && sha256sum -c --quiet <(grep -v '^#' "$man") >/dev/null 2>&1); then ok DECODED "$(grep -c '  ' "$man") files equal legs/g1b/decoded-i19.sha256"
else fail DECODED "the decoded instances differ from legs/g1b/decoded-i19.sha256"; fi
for t in $TASKS; do
  out=$(cd "$round" && "$PY" "$legs/holdout_check.py" --leg "$leg" --harness "$HARNESS" --harness-sha "$HARNESS_SHA" --task-file "$round/$t" 2>&1); hrc=$?
  [ "$hrc" = 0 ] && ok HOLDOUT "$t: $(echo "$out" | grep -E '^RESULT')" || fail HOLDOUT "$t: I-26 rc $hrc: $(echo "$out" | grep -E '^HOLDOUT' | head -2 | tr '\n' ' ')"
done
# ---- premises
pr="$round/legs/PREMISES-RESOLVED.txt"
for P in $PREMISES; do
  grep -qE "^$P[[:space:]].*RESOLVED" "$pr" 2>/dev/null && ok PREMISE "$P: $(grep -E "^$P[[:space:]]" "$pr" | head -1 | cut -c1-120)" || fail PREMISE "$P not recorded RESOLVED in legs/PREMISES-RESOLVED.txt"
done
echo "SUMMARY leg $leg failing checks: $bad refusals: $ref"
[ "$ref" = 0 ] || { echo "RESULT preflight rc=2 PIN-INPUT"; exit 2; }
[ "$bad" = 0 ] && { echo "RESULT preflight rc=0"; exit 0; } || { echo "RESULT preflight rc=1"; exit 1; }

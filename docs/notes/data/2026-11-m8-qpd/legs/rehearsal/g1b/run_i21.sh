#!/usr/bin/env bash
# Rehearsal of I-21 legs/wall_rerun.sh (DECLARATION-QPD D-13, column U: cases 9, 14, 16, 29, 31(a)(b), 37, 46 -- U runs each
# leg kind's DIFF list; for runcells2 legs the wall is a .row without CELL_END plus runcells2's timeout record).
#   phase prep (inside ONE lane hold):      box-lane -- setsid -w run_i21.sh prep STAGE2 WORK >> WORK/box-lane-prep.log 2>&1
#       two real co-run walls at the 1 s wall of leg P18 (LAKES, MSS1 default H0; QB i19, PROD-R) through the committed I-25
#   phase excl (inside ONE exclusive hold): box-lane --exclusive -- setsid -w run_i21.sh excl STAGE2 WORK >> WORK/box-lane-x.log 2>&1
#       the re-run cases; then qpdcore `p18` reads the result (both re-runs, the mapping, the unchanged co-run)
# Rows are discarded rehearsal rows; every input is checked non-vacuous (the DIFF really is a wall; the budget file really holds
# 60 lines; the log's last hold really is a lane hold; the mirror really lacks the line).
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
PH=${1:?prep|excl}; STAGE2=${2:?stage-2 commit}; W=${3:?work dir}
PY="$HVB_DATA/venvs/kit-p5/bin/python"; I21="$legs/wall_rerun.sh"; ROSTER="$round/tools/tasks_pdiv26.tsv"
fails=0; n=0
pre() { if eval "$2"; then echo "  PRECONDITION ok $1: $2" | cut -c1-240; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
case_() {
  local id=$1 erc=$2 etok=$3 rx=$4; shift 5; n=$((n+1))
  local out; out=$("$@" 2>&1); local rc=$?
  echo "----- case $id: $*" | cut -c1-260; echo "$out" | grep -vE '^  I-25   I-26|^  I-25 (INTERP|KIT|STAMP|INSTRUMENT)' | tail -10 | sed 's/^/    /'
  local res; res=$(echo "$out" | grep -E '^RESULT (wall_rerun|qpdcore|runcells_qpd)' | tail -1)
  if [ "$rc" = "$erc" ] && { [ "$etok" = - ] || echo "$res" | grep -qE " $etok\$"; } && echo "$out" | grep -qE -- "$rx"; then
    echo "CASE $id PASS rc=$rc token=$etok"; else echo "CASE $id FAIL rc=$rc (want $erc $etok) regex /$rx/"; fails=$((fails+1)); fi
}
echo "REHEARSAL I-21 legs/wall_rerun.sh blob $(git hash-object "$I21") (I-25 $(git hash-object "$legs/runcells_qpd.sh"), qpdcore $(git hash-object "$legs/qpdcore.py")) phase $PH commit $(git -C "$round" rev-parse HEAD) stage2 $STAGE2 utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname) BOX_LANE=${BOX_LANE:-unset}"
CO="$W/corun"; T1=LAKES__default__H0; T2=MSS1__default__H0
if [ "$PH" = prep ]; then
  pre lane-hold "[ -n \"\${BOX_LANE:-}\" ] && [ \"\$BOX_LANE\" != all ]"
  grep -P "^($T1|$T2)\t" "$ROSTER" > "$W/corun.tsv"; pre two-tasks "[ \$(grep -c . $W/corun.tsv) = 2 ]"
  case_ prep 0 - "^DONE PROD-R runcells2_rc=0 timeouts=\[$T1,$T2\]|^DONE PROD-R runcells2_rc=0 timeouts=\[$T2,$T1\]" -- \
        bash "$legs/runcells_qpd.sh" --leg P18 --run p18 --binary QB --tasks "$W/corun.tsv" --width 4 --out "$CO" --box-lane-log "$W/box-lane-prep.log"
  echo "REHEARSAL I-21 prep cases=$n fails=$fails"; [ "$fails" = 0 ]; exit $?
fi
# ---------------------------------------------------------------- excl
X="$W/box-lane-x.log"; S="$CO/PROD-R"
pre exclusive-hold "[ \"\${BOX_LANE:-}\" = all ] && grep -qE '^box-lane: exclusive acquired' $X"
for t in $T1 $T2; do pre "wall-$t" "! grep -qx CELL_END $S/$t.row && grep -qE \"done $t rc=124\\\$\" $S/runcells2.log"; done
echo $T1 > "$W/diff1.txt"; echo $T2 > "$W/diff2.txt"
before=$(cd "$S" && find . -type f -not -path './tmp/*' -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -c1-64)
# 9 / 16 / 37 / 46: a DIFF list run alone under the exclusive hold; at the co-run's wall (reproduced), at the normal wall (replacing)
case_ 9-wall1 0 - "MAPPED $T1 outcome=REPRODUCED-WALL" -- bash "$I21" --leg P18 --corun "$S" --diffs "$W/diff1.txt" --rerun-root "$W/rr" --box-lane-log "$X" --wall 1
case_ 16-wall3600 0 - "MAPPED $T1 outcome=REPLACING" -- bash "$I21" --leg P18 --corun "$S" --diffs "$W/diff1.txt" --rerun-root "$W/rr" --box-lane-log "$X" --wall 3600
pre exclusive-hold-lines "[ \$(grep -c '^HOLD lane=all cpus=0-15' $X) -ge 2 ]"
after=$(cd "$S" && find . -type f -not -path './tmp/*' -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -c1-64)
pre corun-byte-unchanged "[ $before = $after ]"
# NOT-A-WALL: a DIFF that reached a status is refused (the re-run is for walls only)
row=$(grep -P "^MISTAKE__default__H0\t" "$ROSTER"); mkdir -p "$W/reached"
# 31(a): one DIFF more than the budget (60 recorded re-runs of the leg + 1)
mkdir -p "$W/rr-budget"; for i in $(seq 1 60); do printf 'utc=x\tleg=P18\trun=p18\tprofile=PROD-R\tbinary_id=QB\ttask=SYN%02d\n' $i; done > "$W/rr-budget/MAPPING.txt"
pre 31a-sixty "[ \$(grep -cP '\tleg=P18\t' $W/rr-budget/MAPPING.txt) = 60 ]"
case_ 31a 2 BUDGET "60 recorded \+ 1 requested re-runs > the walls budget 60" -- bash "$I21" --leg P18 --corun "$S" --diffs "$W/diff2.txt" --rerun-root "$W/rr-budget" --box-lane-log "$X" --wall 1
# 31(b): a re-run whose box-lane log shows no exclusive hold (its last hold is a lane hold)
{ cat "$X"; echo "box-lane: lane 1 acquired $(date -Is)"; } > "$W/lane-last.log"
pre 31b-lane-last "[ \"\$(grep -E '^box-lane: ' $W/lane-last.log | tail -1 | cut -c1-17)\" = 'box-lane: lane 1 ' ]"
case_ 31b 2 HOLD "not an exclusive hold" -- bash "$I21" --leg P18 --corun "$S" --diffs "$W/diff2.txt" --rerun-root "$W/rr-31b" --box-lane-log "$W/lane-last.log" --wall 1
# NOT-A-WALL, using the rehearsal co-run of I-25's own rehearsal is not needed: a reached task of THIS co-run does not exist, so
# plant the refusal on a DIFF naming a task the co-run never ran
echo MISTAKE__default__H0 > "$W/diff-notask.txt"
case_ not-a-wall 2 NOT-A-WALL "is not a task of" -- bash "$I21" --leg P18 --corun "$S" --diffs "$W/diff-notask.txt" --rerun-root "$W/rr-naw" --box-lane-log "$X" --wall 1
# 14: R-SELF; 29: the BINARIES record deleted (I-21's I-25 refuses; I-21 rc 2)
M="$W/mirror"; mkdir -p "$M/legs/lbuild" "$M/tools"
cp "$round/INSTRUMENTS.txt" "$M/"; cp "$I21" "$legs/runcells_qpd.sh" "$legs/qpdcore.py" "$legs/holdout_check.py" "$legs/TOPOLOGY.txt" "$M/legs/"
cp -r "$legs/interp" "$M/legs/"; cp "$round/tools/runcells2.py" "$ROSTER" "$M/tools/"; cp "$legs/lbuild/BINARIES-extra.txt" "$M/legs/lbuild/"
echo "# case 14" >> "$M/legs/wall_rerun.sh"; pre 14i-differs "! cmp -s $I21 $M/legs/wall_rerun.sh"
case_ 14i 2 R-SELF "blob [0-9a-f]{40} != INSTRUMENTS.txt" -- bash "$M/legs/wall_rerun.sh" --leg P18 --corun "$S" --diffs "$W/diff2.txt" --rerun-root "$W/rr-14" --box-lane-log "$X" --wall 1
cp "$I21" "$M/legs/"; sed -i '/^declare\t/d' "$M/legs/lbuild/BINARIES-extra.txt"; pre 29-deleted "! grep -q '^declare' $M/legs/lbuild/BINARIES-extra.txt"
case_ 29 2 I-25 "BINARIES need exactly one record line for QB" -- bash "$M/legs/wall_rerun.sh" --leg P18 --corun "$S" --diffs "$W/diff2.txt" --rerun-root "$W/rr-29" --box-lane-log "$X" --wall 1
grep -v ' legs/wall_rerun\.sh ' "$round/INSTRUMENTS.txt" > "$M/INSTRUMENTS.txt"; pre 14ii-removed "! grep -q 'legs/wall_rerun.sh ' $M/INSTRUMENTS.txt"
case_ 14ii 2 R-SELF "has 0 blob lines" -- bash "$M/legs/wall_rerun.sh" --leg P18 --corun "$S" --diffs "$W/diff2.txt" --rerun-root "$W/rr-14b" --box-lane-log "$X" --wall 1
echo "REHEARSAL I-21 excl cases=$n fails=$fails rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]

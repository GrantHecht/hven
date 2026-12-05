#!/usr/bin/env bash
# Rehearsal of I-21 legs/wall_rerun.sh scoped to G6 (settler ruling C763 task 4; DECLARATION-QPD D-8, D-13 column U: 9, 14,
# 16, 29, 31(a)(b), 37, 46; PREFREEZE-GATES-r4 r4-3.3: one arm, every wall re-run alone, refuse a re-run with no exclusive hold
# in its log).  Runs inside ONE exclusive hold (the text demands it for every I-21 re-run):
#   box-lane --exclusive -- setsid -w run_i21x.sh WORK >> WORK/box-lane-x.log 2>&1     (WORK under $HVB_DATA/tmp)
# Co-run sub-runs are SYNTHETIC fixtures (no co-run solve): a RUN.prov of the co-run shape, the task line, a zero-work echo-only
# .row without CELL_END (I-25's C739-5 form) and runcells2's timeout record.  ONE real solve: the REPLACING re-run of the fixture
# wall ACOPP30__default__H0 (pseudo-leg REHEARSAL-QC, QB corpus lane, wall 300 s, I-25 --rerun --width 1), rows under WORK,
# never ingested, deleted after commit; no counter is read.  G6 cases never solve: the G6 fixture's task lines are not G6
# roster lines, so I-25 refuses them (ENV-PROFILE) after accepting G6's re-run ARGS and the corpus-lane BINARIES record.
# NOT expressible on the ruled roster: 37(c)/46(c), a REPRODUCED wall (ACOPP30 reaches in ~1 s; the EXEC tables declare only
# the 300 s wall) -- reported, the REPRODUCED-WALL branch's text is unchanged from blob 004a8ed4, rehearsed there at P18's 1 s.
# Run 2: run 1 (run_i21x-run1.log, 14/15 cases + 1 precondition failed) failed ONLY its 31b-no-excl precondition, a fixture-check
# fault: it grepped the phrase `exclusive acquired` anywhere, and the HOLD lines I-25 appends quote it; the check now anchors on
# the box-lane line (`^box-lane: exclusive acquired`), which is what wall_rerun.sh reads.  Every case of run 1 passed.
# Run 3: run 2 (run_i21x-run2.log) passed 15/15 with 18/18 preconditions; run 3 adds the mutation case mut-walls.
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
W=${1:?work dir}; X="$W/box-lane-x.log"
PY="$HVB_DATA/venvs/kit-p5/bin/python"; I21="$legs/wall_rerun.sh"; RQC="$legs/rehearsal/i25x/tasks_rehearsal_qc.tsv"
export PYTHONPATH="$HVB_DATA/kits/kit-p5-qpd-f5a8437"
fails=0; n=0; nsolve=0
pre() { if eval "$2"; then echo "  PRECONDITION ok $1: $2" | cut -c1-260; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
case_() {
  local id=$1 erc=$2 etok=$3 rx=$4; shift 5; n=$((n+1))
  local out; out=$("$@" 2>&1); local rc=$?
  echo "----- case $id: $*" | cut -c1-300; echo "$out" | grep -vE '^  I-25   I-26|^  I-25 (INTERP|KIT|STAMP|INSTRUMENT)' | tail -10 | sed 's/^/    /' | cut -c1-400
  local res; res=$(echo "$out" | grep -E '^RESULT (wall_rerun|runcells_qpd)' | tail -1)
  if [ "$rc" = "$erc" ] && { [ "$etok" = - ] || echo "$res" | grep -qE " $etok\$"; } && echo "$out" | grep -qE -- "$rx"; then
    echo "CASE $id PASS rc=$rc token=$etok"; else echo "CASE $id FAIL rc=$rc (want $erc $etok) regex /$rx/"; fails=$((fails+1)); fi
}
echo "REHEARSAL I-21x legs/wall_rerun.sh blob $(git hash-object "$I21") (I-25 $(git hash-object "$legs/runcells_qpd.sh")) commit $(git -C "$round" rev-parse HEAD) utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname) BOX_LANE=${BOX_LANE:-unset}"
pre exclusive-hold "[ \"\${BOX_LANE:-}\" = all ] && grep -qE '^box-lane: exclusive acquired' $X"
pre work-under-tmp "case \"\$(realpath $W)/\" in \"\$(realpath \$HVB_DATA/tmp)\"/*) true ;; *) false ;; esac"
# fixture(DIR LEG RUN TASKLINES... ; walls are every task unless REACHED=name): a co-run sub-run of I-25's shape
fixture() {
  local d=$1 lg=$2 rn=$3; shift 3; mkdir -p "$d"; : > "$d/tasks.tsv"; : > "$d/runcells2.log"
  for l in "$@"; do printf '%s\n' "$l" >> "$d/tasks.tsv"; t=${l%%$'\t'*}; p=$(cut -f2 <<< "$l"); lb=$(cut -f3 <<< "$l")
    if [ "$t" = "${REACHED:-}" ]; then printf 'CELL_BEGIN\nproblem=%s\nCELL_END\n' "$p" > "$d/$t.row"; echo "     1.0s done $t rc=0" >> "$d/runcells2.log"
    elif [ "$t" = "${CRASH:-}" ]; then printf 'CELL_BEGIN\nproblem=%s\n' "$p" > "$d/$t.row"; echo "     1.0s done $t rc=139" >> "$d/runcells2.log"
    else printf 'CELL_BEGIN\nproblem=%s\nproblem_set=cutest\noptions_label=%s\n' "$p" "$lb" > "$d/$t.row"; echo "   300.1s done $t rc=124" >> "$d/runcells2.log"; fi
  done
  { echo "format=qpd-run-prov/1"; echo "leg=$lg"; echo "run=$rn"; echo "env_profile=PROD-R"; echo "binary_id=QB"; echo "timeout_s=300"
    echo "rerun=0"; echo "width=4"; echo "mkl_num_threads=1"; echo "omp_num_threads=1"; echo "fixture=synthetic co-run sub-run (run_i21x.sh)"; } > "$d/RUN.prov"
}
L1=$(cat "$RQC"); T1=ACOPP30__default__H0
L2=$(printf 'ACOPP30__default__H0b\tACOPP30\tdefault\t-1\t-'); T2=ACOPP30__default__H0b
fixture "$W/co-rqc/PROD-R" REHEARSAL-QC rq-corpus "$L1"
fixture "$W/co-g6/PROD-R" G6 nlp5 "$L1" "$L2"
REACHED=$T1 fixture "$W/co-reached/PROD-R" REHEARSAL-QC rq-corpus "$L1"
CRASH=$T1 fixture "$W/co-crash/PROD-R" REHEARSAL-QC rq-corpus "$L1"
S="$W/co-rqc/PROD-R"; G="$W/co-g6/PROD-R"
pre fixture-wall "! grep -qx CELL_END $S/$T1.row && grep -qE 'done $T1 rc=124\$' $S/runcells2.log && [ \$(grep -c . $S/$T1.row) = 4 ]"
pre g6-two-walls "[ \$(grep -c 'rc=124\$' $G/runcells2.log) = 2 ]"
pre g6-tasks-not-roster "! grep -qxFf $G/tasks.tsv $round/tools/tasks_nlp5_x.tsv"
echo $T1 > "$W/d1.txt"; printf '%s\n%s\n' $T1 $T2 > "$W/d12.txt"
before=$(cd "$S" && find . -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -c1-64)
# ---- 9 / 16 / 37(b) / 46(b): the one-arm (zero-work) wall with no solo record is re-run ALONE under the exclusive hold, same wall
case_ 9-replacing 0 - "MAPPED $T1 outcome=REPLACING" -- bash "$I21" --leg REHEARSAL-QC --corun "$S" --diffs "$W/d1.txt" --rerun-root "$W/rr" --box-lane-log "$X"; nsolve=$((nsolve+1))
R1="$W/rr/001-$T1-w300/PROD-R"
pre 16-rerun-prov "grep -qx rerun=1 $R1/RUN.prov && grep -qx width=1 $R1/RUN.prov && grep -qx exclusive=1 $R1/RUN.prov && grep -qx box_lane=all $R1/RUN.prov && grep -qx timeout_s=300 $R1/RUN.prov && grep -qx lane_build=corpus $R1/RUN.prov"
pre 16-rerun-row "grep -qx CELL_END $R1/$T1.row"
pre 16-mapping "[ \$(grep -c . $W/rr/MAPPING.txt) = 1 ] && grep -qP '\tleg=REHEARSAL-QC\t.*\ttask=$T1\t.*\twall_s=300\tcorun_wall_s=300\toutcome=REPLACING\t' $W/rr/MAPPING.txt"
pre 16-hold-line "grep -qE '^HOLD lane=all .* leg=REHEARSAL-QC run=rq-corpus' $X"
after=$(cd "$S" && find . -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -c1-64)
pre corun-byte-unchanged "[ $before = $after ]"
# ---- G6 scope (r4-3.3): every wall listed; the co-run's own 300 s wall; G6's re-run reaches I-25 (accepted ARGS, corpus BINARIES)
case_ g6-walls-missing 2 WALLS-MISSING "re-runs EVERY wall of .*not listed: $T2" -- bash "$I21" --leg G6 --corun "$G" --diffs "$W/d1.txt" --rerun-root "$W/rr-g6m" --box-lane-log "$X"
pre g6-walls-missing-nothing "[ ! -e $W/rr-g6m/MAPPING.txt ] || [ \$(grep -c . $W/rr-g6m/MAPPING.txt) = 0 ]"
case_ g6-dispatch 2 I-25 "I-25 BINARIES QB lane_build=corpus build_id=3eabb21723212e26.*|I-25 ENV-PROFILE task line '$T1' is not a line of tools/tasks_nlp5_x.tsv" -- bash "$I21" --leg G6 --corun "$G" --diffs "$W/d12.txt" --rerun-root "$W/rr-g6d" --box-lane-log "$X"
o=$(bash "$I21" --leg G6 --corun "$G" --diffs "$W/d12.txt" --rerun-root "$W/rr-g6d2" --box-lane-log "$X" 2>&1)
pre g6-dispatch-args-accepted "printf '%s\n' \"\$o\" | grep -q '^G6-WALLS 2 walls' && printf '%s\n' \"\$o\" | grep -q 'I-25 BINARIES QB lane_build=corpus build_id=3eabb21723212e26' && printf '%s\n' \"\$o\" | grep -q 'I-25 ENV-PROFILE task line'"
case_ g6-wall 2 ARGS "wall 600 s is not a declared wall of leg G6" -- bash "$I21" --leg G6 --corun "$G" --diffs "$W/d12.txt" --rerun-root "$W/rr-g6w" --box-lane-log "$X" --wall 600
# ---- 31(a): one DIFF more than the budget (60 recorded re-runs of the leg + 1)
mkdir -p "$W/rr-budget"; for i in $(seq 1 60); do printf 'utc=x\tleg=REHEARSAL-QC\trun=rq-corpus\tprofile=PROD-R\tbinary_id=QB\ttask=SYN%02d\n' $i; done > "$W/rr-budget/MAPPING.txt"
pre 31a-sixty "[ \$(grep -cP '\tleg=REHEARSAL-QC\t' $W/rr-budget/MAPPING.txt) = 60 ]"
case_ 31a 2 BUDGET "60 recorded \+ 1 requested re-runs > the walls budget 60" -- bash "$I21" --leg REHEARSAL-QC --corun "$S" --diffs "$W/d1.txt" --rerun-root "$W/rr-budget" --box-lane-log "$X"
# ---- 31(b): a re-run whose box-lane log shows no exclusive hold (its last hold is a lane hold); and BOX_LANE not all
{ cat "$X"; echo "box-lane: lane 1 acquired $(date -Is)"; } > "$W/lane-last.log"
pre 31b-lane-last "[ \"\$(grep -E '^box-lane: ' $W/lane-last.log | tail -1 | cut -c1-17)\" = 'box-lane: lane 1 ' ]"
case_ 31b 2 HOLD "not an exclusive hold" -- bash "$I21" --leg G6 --corun "$G" --diffs "$W/d12.txt" --rerun-root "$W/rr-31b" --box-lane-log "$W/lane-last.log"
grep -vE '^box-lane: exclusive' "$X" > "$W/no-excl.log"; pre 31b-no-excl "! grep -qE '^box-lane: exclusive acquired' $W/no-excl.log"
case_ 31b-none 2 HOLD "not an exclusive hold" -- bash "$I21" --leg REHEARSAL-QC --corun "$S" --diffs "$W/d1.txt" --rerun-root "$W/rr-31c" --box-lane-log "$W/no-excl.log"
case_ 31b-env 2 HOLD "BOX_LANE=0: a re-run needs the box-lane --exclusive hold" -- env BOX_LANE=0 bash "$I21" --leg G6 --corun "$G" --diffs "$W/d12.txt" --rerun-root "$W/rr-31d" --box-lane-log "$X"
# ---- 37 (runcells2 form): a reached task and a crash (no timeout record) are not walls
case_ 37-reached 2 NOT-A-WALL "has CELL_END: it reached a status" -- bash "$I21" --leg REHEARSAL-QC --corun "$W/co-reached/PROD-R" --diffs "$W/d1.txt" --rerun-root "$W/rr-r" --box-lane-log "$X"
case_ 37-crash 2 NOT-A-WALL "has no timeout record .*a crash, not a wall" -- bash "$I21" --leg REHEARSAL-QC --corun "$W/co-crash/PROD-R" --diffs "$W/d1.txt" --rerun-root "$W/rr-c" --box-lane-log "$X"
# ---- leg scope: a co-run of another leg; an old leg at this blob (its line pins blob 004a8ed4)
case_ leg-mismatch 2 ARGS "is leg REHEARSAL-QC, not G6" -- bash "$I21" --leg G6 --corun "$S" --diffs "$W/d1.txt" --rerun-root "$W/rr-lm" --box-lane-log "$X"
case_ 14iii 2 R-SELF "the INSTRUMENTS.txt line for leg G1-B" -- bash "$I21" --leg G1-B --corun "$S" --diffs "$W/d1.txt" --rerun-root "$W/rr-14c" --box-lane-log "$X"
# ---- 14 (R-SELF) and 29 (I-25's corpus-lane record missing: I-21 rc 2 I-25), in a mirror
M="$W/mirror"; mkdir -p "$M/legs/lbuild" "$M/legs/lane_nlp5" "$M/legs/rehearsal/i25x" "$M/tools" "$M/store"
cp "$round/INSTRUMENTS.txt" "$M/"; cp "$I21" "$legs/runcells_qpd.sh" "$legs/qpdcore.py" "$legs/holdout_check.py" "$legs/TOPOLOGY.txt" "$legs/MEASURE-COLUMNS.txt" "$legs/COLUMNS-QB-row.txt" "$M/legs/"
cp -r "$legs/interp" "$M/legs/"; cp "$round/tools/runcells2.py" "$round/tools/tasks_pdiv26.tsv" "$round/tools/tasks_nlp5_x.tsv" "$M/tools/"; cp "$legs/lbuild/BINARIES-extra.txt" "$M/legs/lbuild/"
cp "$legs/lane_nlp5/tasks_lane_nlp5_h0.tsv" "$M/legs/lane_nlp5/"; cp "$RQC" "$M/legs/rehearsal/i25x/"
echo "# case 14" >> "$M/legs/wall_rerun.sh"; pre 14i-differs "! cmp -s $I21 $M/legs/wall_rerun.sh"
case_ 14i 2 R-SELF "blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS.txt line for leg G6" -- bash "$M/legs/wall_rerun.sh" --leg G6 --corun "$G" --diffs "$W/d12.txt" --rerun-root "$W/rr-14" --box-lane-log "$X"
cp "$I21" "$M/legs/"; grep -v ' legs/wall_rerun\.sh ' "$round/INSTRUMENTS.txt" > "$M/INSTRUMENTS.txt"; pre 14ii-removed "! grep -q 'legs/wall_rerun.sh ' $M/INSTRUMENTS.txt"
case_ 14ii 2 R-SELF "has no blob line" -- bash "$M/legs/wall_rerun.sh" --leg G6 --corun "$G" --diffs "$W/d12.txt" --rerun-root "$W/rr-14b" --box-lane-log "$X"
cp "$round/INSTRUMENTS.txt" "$M/"
sed -i "s#^STORE_BIN=.*#STORE_BIN=\"$M/store/BINARIES.json\"#" "$M/legs/runcells_qpd.sh"
nb=$(git hash-object "$M/legs/runcells_qpd.sh"); sed -i -E "s#[0-9a-f]{40} legs/runcells_qpd\.sh legs=\{H5R,G6,LANE-NLP5,REHEARSAL-QC\}#$nb legs/runcells_qpd.sh legs={H5R,G6,LANE-NLP5,REHEARSAL-QC}#" "$M/INSTRUMENTS.txt"
"$PY" -c 'import json,sys; b=json.load(open(sys.argv[1])); del b["QB"]; json.dump(b,open(sys.argv[2],"w"),indent=1,sort_keys=True)' "$HVB_DATA/stores/2026-12-qpd-x/BINARIES.json" "$M/store/BINARIES.json"
sed -i -E "s/^# KIT-BINARIES sha256=[0-9a-f]{64}/# KIT-BINARIES sha256=$(sha256sum "$M/store/BINARIES.json" | cut -c1-64)/" "$M/INSTRUMENTS.txt"
pre 29-no-qb "! grep -q '\"QB\"' $M/store/BINARIES.json"
case_ 29 2 I-25 "I-25 BINARIES corpus-lane record for QB: ERR no entry QB" -- bash "$M/legs/wall_rerun.sh" --leg REHEARSAL-QC --corun "$S" --diffs "$W/d1.txt" --rerun-root "$W/rr-29" --box-lane-log "$X"
# ---- MUT: the G6 every-wall guard removed (mirror, line re-pinned): the same input is no longer refused WALLS-MISSING -- the
# re-run of the one listed wall proceeds to I-25 (refused there: the fixture task is not a G6 roster line)
cp "$round/INSTRUMENTS.txt" "$M/"; cp "$legs/runcells_qpd.sh" "$M/legs/"; cp "$I21" "$M/legs/"
python3 - "$M/legs/wall_rerun.sh" <<'PY'
import sys; p=sys.argv[1]; s=open(p).read()
a='[ -z "$miss" ] || refuse WALLS-MISSING'
assert s.count(a) == 1; open(p,'w').write(s.replace(a, 'true || refuse WALLS-MISSING'))
PY
nb=$(git hash-object "$M/legs/wall_rerun.sh"); sed -i -E "s#[0-9a-f]{40} legs/wall_rerun\.sh legs=\{G6,REHEARSAL-QC\}#$nb legs/wall_rerun.sh legs={G6,REHEARSAL-QC}#" "$M/INSTRUMENTS.txt"
pre mut-walls-repinned "grep -q '$nb legs/wall_rerun.sh legs={G6,REHEARSAL-QC}' $M/INSTRUMENTS.txt"
case_ mut-walls 2 I-25 "I-25 ENV-PROFILE task line '$T1' is not a line of tools/tasks_nlp5_x.tsv" -- bash "$M/legs/wall_rerun.sh" --leg G6 --corun "$G" --diffs "$W/d1.txt" --rerun-root "$W/rr-mut" --box-lane-log "$X"
o=$(bash "$M/legs/wall_rerun.sh" --leg G6 --corun "$G" --diffs "$W/d1.txt" --rerun-root "$W/rr-mut2" --box-lane-log "$X" 2>&1)
if printf '%s\n' "$o" | grep -q 'WALLS-MISSING'; then echo "MUT mut-walls FAIL: guard removed still gives WALLS-MISSING -- STOP"; fails=$((fails+1))
else echo "MUT mut-walls PASS: guard removed -> $(printf '%s\n' "$o" | grep '^RESULT wall_rerun' | tail -1) != guarded RESULT wall_rerun rc=2 WALLS-MISSING (the guard changes the outcome)"; fi
echo "REHEARSAL I-21x cases=$n fails=$fails real_solves=$nsolve (ACOPP30 H0 re-run, QB corpus, REHEARSAL-QC, exclusive) rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]

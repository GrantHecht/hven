#!/usr/bin/env bash
# Rehearsal of I-25 legs/runcells_qpd.sh's EXEC tables (H5R, G6, LANE-NLP5; pseudo-leg REHEARSAL-QC), settler ruling C763 task 2.
# D-13 column Z cases for I-25 (2, 3, 14, 16, 29, 33(c), 34(d)(e), 35(e), 36(a), 45(a)(b)(c)(d)(f)) on the new tables, plus
# table cases.  Runs inside ONE box-lane lane hold (never nests box-lane), MKL_NUM_THREADS=1:
#   box-lane -- setsid -w run_i25x.sh WORK >> WORK/box-lane.log 2>&1        (WORK under $HVB_DATA/tmp, box-lane.log created first)
# REAL SOLVES (ruling C763): only the committed health roster legs/rehearsal/i25x/tasks_rehearsal_qc.tsv = ACOPP30 H0 (the G-13
# spike's cell, observed on both lanes), QB only, pseudo-leg REHEARSAL-QC, rows under WORK (outside every store), never ingested,
# deleted after the evidence is committed.  ACOPP30 at member x301 is NOT run (STOP question: DECL:388-389).  No NLP5 cell is
# solved: every H5R / G6 / LANE-NLP5 case is refused before launch (ARGS, BINARIES, HOLDOUT, ENV-PROFILE or WIDTH), its
# acceptance shown by the WIDTH refusal that follows the passed roster / member / profile checks.  No counter is printed or
# compared: a real run passes iff check_subrun.py's provenance checks pass and every row is reached.
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
W=${1:?work dir}; LOG="$W/box-lane.log"
PY="$HVB_DATA/venvs/kit-p5/bin/python"; I25="$legs/runcells_qpd.sh"; CHK="$here/check_subrun.py"
export PYTHONPATH="$HVB_DATA/kits/kit-p5-qpd-f5a8437"
RQC="$legs/rehearsal/i25x/tasks_rehearsal_qc.tsv"; NLP5="$round/tools/tasks_nlp5_x.tsv"; LANE="$legs/lane_nlp5/tasks_lane_nlp5_h0.tsv"
fails=0; n=0; nsolve=0
echo "REHEARSAL I-25x legs/runcells_qpd.sh blob $(git hash-object "$I25") check_subrun $(git hash-object "$CHK") commit $(git -C "$round" rev-parse HEAD) utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname) BOX_LANE=${BOX_LANE:-unset} BOX_LANE_PHYS=${BOX_LANE_PHYS:-unset}"
pre() { if eval "$2"; then echo "  PRECONDITION ok $1: $2" | cut -c1-300; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
case_() {  # case_ ID RC TOKEN REGEX -- argv...
  local id=$1 erc=$2 etok=$3 rx=$4; shift 5; n=$((n+1))
  local out; out=$("$@" 2>&1); local rc=$?
  echo "----- case $id: $*" | cut -c1-300; echo "$out" | grep -vE '^  I-26 (INTERP|KIT)' | tail -9 | sed 's/^/    /' | cut -c1-400
  local res; res=$(echo "$out" | grep -E '^RESULT (runcells_qpd|check_subrun)' | tail -1)
  if [ "$rc" = "$erc" ] && { [ "$etok" = - ] || echo "$res" | grep -qE " $etok\$"; } && echo "$out" | grep -qE -- "$rx"; then
    echo "CASE $id PASS rc=$rc token=$etok"; else echo "CASE $id FAIL rc=$rc (want $erc $etok) regex /$rx/"; fails=$((fails+1)); fi
}
pick() { local f="$W/$1.tsv"; shift; : > "$f"; for t in "$@"; do grep -P "^$t\t" "$ROS" >> "$f"; done; echo "$f"; }
pre hold "[ -n \"\${BOX_LANE:-}\" ] && [ \"\$BOX_LANE\" != all ]"
pre work-under-tmp "case \"\$(realpath $W)/\" in \"\$(realpath \$HVB_DATA/tmp)\"/*) true ;; *) false ;; esac"
pre roster-rqc "[ \$(grep -c . $RQC) = 1 ] && grep -qP '^ACOPP30__default__H0\tACOPP30\tdefault\t-1\t-$' $RQC && cmp -s $RQC $legs/spike-g13/tasks.tsv"
pre lane-roster-derived "cmp -s $LANE <(bash $legs/lane_nlp5/derive_h0_roster.sh)"
pre lane-roster-census "grep -qP '^SAWPATH__NLP-46__sqp-qn__H0\tSAWPATH\tsqp-qn\t250000\t-$' $LANE && [ \$(grep -c . $LANE) = 5 ]"
I=( bash "$I25" )
# ================= real solves (REHEARSAL-QC, ACOPP30 H0, QB) =================
# ---- 16 (+45(a): PROD-R is the only profile of every EXEC table): a clean run on each QB build; RUN.prov + rows read
case_ 16-corpus 0 - "^DONE PROD-R runcells2_rc=0" -- "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r16c" --box-lane-log "$LOG"; nsolve=$((nsolve+1))
case_ 16-corpus-read 0 - "^CHECK ok rows: every row reached" -- "$PY" "$CHK" "$W/r16c/PROD-R" corpus
case_ 16-i19 0 - "^DONE PROD-R runcells2_rc=0" -- "${I[@]}" --leg REHEARSAL-QC --run rq-i19 --binary QB --tasks "$RQC" --width 4 --out "$W/r16i" --box-lane-log "$LOG"; nsolve=$((nsolve+1))
case_ 16-i19-read 0 - "^CHECK ok rows: every row reached" -- "$PY" "$CHK" "$W/r16i/PROD-R" i19
pre 16-binaries-differ "[ \"\$(sed -n 's/^binary_sha256=//p' $W/r16c/PROD-R/RUN.prov)\" = 0fd3d30daec8e09ace6ab1af05d26e0e8d71f944ad32c66f3de9bfc8f08bb2d4 ] && [ \"\$(sed -n 's/^binary_sha256=//p' $W/r16i/PROD-R/RUN.prov)\" = 9bcee73f252e802fb7f6cea375a766da459f3799c3375f3534b2d9c4a98e2fdc ]"
# ---- 33(c) + 45(b): MKL/OMP 8 and two foreign knobs in the caller's environment are dropped (env -i): RUN.prov reads 1; the
# QB-native stderr knob HVEN_BENCH_REPORT_SPLIT_DEVIATION=1 (hven_bench_cell.cpp:247) writes SPLIT_DEVIATION when set on a direct
# run (non-vacuity) and nothing through I-25; HVEN_PDIV_QPDUMP's sentinel directory stays empty
lane=$(sed -n 's/^binary_path=//p' "$W/r16c/PROD-R/RUN.prov")
mkdir -p "$W/knob" "$W/qpdump-sentinel"
(cd /home/ghecht/Projects/hven-bench-qpc && env -i PATH=/usr/bin:/bin LC_ALL=C MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 HVEN_PDIV_LOG= HVEN_PDIV_VEC= \
   HVEN_BENCH_REPORT_SPLIT_DEVIATION=1 taskset -c "${BOX_LANE_PHYS%% *}" "$lane" --lane hven-sqp --problem ACOPP30 --options default \
   --budget-iters 0 > /dev/null 2> "$W/knob/direct.err"); nsolve=$((nsolve+1))
pre 45b-knob-writes "grep -q 'SPLIT_DEVIATION' $W/knob/direct.err"
case_ 33c 0 - "^DONE PROD-R runcells2_rc=0" -- env MKL_NUM_THREADS=8 OMP_NUM_THREADS=8 HVEN_BENCH_REPORT_SPLIT_DEVIATION=1 HVEN_PDIV_QPDUMP="$W/qpdump-sentinel" HVEN_QPD_FORCE=1 "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r33" --box-lane-log "$LOG"; nsolve=$((nsolve+1))
pre 33c-prov "grep -qx mkl_num_threads=1 $W/r33/PROD-R/RUN.prov && grep -qx omp_num_threads=1 $W/r33/PROD-R/RUN.prov && grep -qx 'env_hven=HVEN_PDIV_LOG=,HVEN_PDIV_VEC=' $W/r33/PROD-R/RUN.prov"
pre 45b-dropped "[ -s $W/r33/PROD-R/ACOPP30__default__H0.row ] && ! grep -q SPLIT_DEVIATION $W/r33/PROD-R/ACOPP30__default__H0.err && [ -z \"\$(ls -A $W/qpdump-sentinel)\" ]"
case_ 33c-read 0 - "^CHECK ok rows: every row reached" -- "$PY" "$CHK" "$W/r33/PROD-R" corpus
# ================= refusals (no launch) =================
ROS=$RQC
# ---- 45(c): a seed on the H0 task; 45(d)/(f): a sixth column (REACH-like knob; a PDIV log path)
awk -F'\t' -v OFS='\t' '{$5=1; print}' "$RQC" > "$W/c45c.tsv"
pre 45c-mutated "! grep -qxFf $W/c45c.tsv $RQC"
case_ 45c-h0seed 2 ENV-PROFILE "ENV-PROFILE" -- "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$W/c45c.tsv" --width 4 --out "$W/r45c" --box-lane-log "$LOG"
printf '%s\tHVEN_QPD_REACH={OUT}/x.reach;HVEN_QPD_FORCE=1\n' "$(cat "$RQC")" > "$W/c45d.tsv"
case_ 45d 2 ENV-PROFILE "non-empty sixth column" -- "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$W/c45d.tsv" --width 4 --out "$W/r45d" --box-lane-log "$LOG"
printf '%s\tHVEN_PDIV_LOG=%s/x.diag\n' "$(cat "$RQC")" "$W" > "$W/c45f.tsv"
case_ 45f 2 ENV-PROFILE "non-empty sixth column" -- "${I[@]}" --leg REHEARSAL-QC --run rq-i19 --binary QB --tasks "$W/c45f.tsv" --width 4 --out "$W/r45f" --box-lane-log "$LOG"
# ---- 34(d) width 3; 34(e) a hold cpu set spanning 3 physical cores; 35(e) no hold; 36(a) hs001; 3 an unknown id
case_ 34d 2 WIDTH "declared co-run width is 4, not 3" -- "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 3 --out "$W/r34d" --box-lane-log "$LOG"
p=($BOX_LANE_PHYS); three="${p[0]}-${p[2]},$((p[0]+8))-$((p[2]+8))"
pre 34e-three-cores "[ \$(echo $three | tr ',' '\n' | wc -l) = 2 ]"
case_ 34e 2 PINNING "give 3 distinct physical cores, need 4" -- taskset -c "$three" "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r34e" --box-lane-log "$LOG"
case_ 35e 2 HOLD "not inside a box-lane hold" -- env -u BOX_LANE "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r35e" --box-lane-log "$LOG"
pre 36a-input "grep -q hs001 $here/../holdout/case36a-hs001.tsv"
case_ 36a 2 HOLDOUT "I-26 rc 2" -- "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$here/../holdout/case36a-hs001.tsv" --width 4 --out "$W/r36a" --box-lane-log "$LOG"
case_ 3 2 BINARIES "unknown arm or diagnostic id R" -- "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary R --tasks "$RQC" --width 4 --out "$W/r3" --box-lane-log "$LOG"
case_ rqc-out 2 ARGS "writes only under" -- "${I[@]}" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$round/legs/rehearsal/i25x/NOPE" --box-lane-log "$LOG"
pre rqc-out-nothing "[ ! -e $round/legs/rehearsal/i25x/NOPE ]"
# ---- table cases on the real legs: acceptance shown by the WIDTH refusal (after ARGS, BINARIES, HOLDOUT, ENV-PROFILE pass)
ROS=$NLP5
fh5=$(pick h5r ACOPP118__NLP-46__default__x101 BRITGAS__NLP-46__default__x101 SAWPATH__NLP-46__sqp-qn__x101 STEENBRD__NLP-46__default__x101 STEENBRE__NLP-46__default__x101)
pre h5r-five "[ \$(grep -c . $fh5) = 5 ]"
case_ h5r-accept 2 WIDTH "^TASKS 5 .*profiles=PROD-R" -- "${I[@]}" --leg H5R --run h5r --binary QB --tasks "$fh5" --width 3 --out "$W/rh5a" --box-lane-log "$LOG"
case_ h5r-binary 2 WIDTH "^BINARIES QB lane_build=corpus build_id=3eabb21723212e26 pin=f02e11035d117c17a76fcf4528cff4e2acaa4e6a .*sha256=0fd3d30d" -- "${I[@]}" --leg H5R --run h5r --binary QB --tasks "$fh5" --width 3 --out "$W/rh5b" --box-lane-log "$LOG"
fx2=$(pick h5rx102 SAWPATH__NLP-46__sqp-qn__x102)
case_ h5r-member 2 ENV-PROFILE "member x102 is not a member of run h5r" -- "${I[@]}" --leg H5R --run h5r --binary QB --tasks "$fx2" --width 4 --out "$W/rh5m" --box-lane-log "$LOG"
case_ h5r-rerun 2 ARGS "no I-21 re-run" -- "${I[@]}" --leg H5R --run h5r --binary QB --tasks "$fh5" --width 1 --rerun --out "$W/rh5r" --box-lane-log "$LOG"
case_ h5r-wall 2 ARGS "not a declared wall" -- "${I[@]}" --leg H5R --run h5r --binary QB --tasks "$fh5" --width 4 --wall 3600 --out "$W/rh5w" --box-lane-log "$LOG"
fg6=$(pick g6 SAWPATH__NLP-46__sqp-qn__x101 SAWPATH__NLP-46__sqp-qn__x120 STEENBRE__NLP-46__default__x141)
case_ g6-accept 2 WIDTH "^TASKS 3 .*profiles=PROD-R" -- "${I[@]}" --leg G6 --run nlp5 --binary QB --tasks "$fg6" --width 3 --out "$W/rg6a" --box-lane-log "$LOG"
case_ g6-full-roster 2 WIDTH "^TASKS 205 .*profiles=PROD-R" -- "${I[@]}" --leg G6 --run nlp5 --binary QB --tasks "$NLP5" --width 3 --out "$W/rg6f" --box-lane-log "$LOG"
case_ g6-rerun-needs-exclusive 2 HOLD "needs the --exclusive hold" -- "${I[@]}" --leg G6 --run nlp5 --binary QB --tasks "$fg6" --width 1 --rerun --out "$W/rg6r" --box-lane-log "$LOG"
case_ g6-run 2 ARGS "leg G6 has only run nlp5" -- "${I[@]}" --leg G6 --run h5r --binary QB --tasks "$fg6" --width 4 --out "$W/rg6x" --box-lane-log "$LOG"
case_ g6-lane-roster 2 ENV-PROFILE "is not a line of tools/tasks_nlp5_x.tsv" -- "${I[@]}" --leg G6 --run nlp5 --binary QB --tasks "$LANE" --width 4 --out "$W/rg6l" --box-lane-log "$LOG"
case_ g6-pdiv6 2 ARGS "runs binary QB, not QB\+pdiv6" -- "${I[@]}" --leg G6 --run nlp5 --binary QB+pdiv6 --tasks "$fg6" --width 4 --out "$W/rg6p" --box-lane-log "$LOG"
ROS=$LANE
case_ lane-accept-i19 2 WIDTH "^BINARIES QB lane_build=i19 build_id=41e9bd90f0a03ecf .*sha256=9bcee73f" -- "${I[@]}" --leg LANE-NLP5 --run lane-i19 --binary QB --tasks "$LANE" --width 3 --out "$W/rli" --box-lane-log "$LOG"
case_ lane-accept-corpus 2 WIDTH "^BINARIES QB lane_build=corpus build_id=3eabb21723212e26 .*sha256=0fd3d30d" -- "${I[@]}" --leg LANE-NLP5 --run lane-corpus --binary QB --tasks "$LANE" --width 3 --out "$W/rlc" --box-lane-log "$LOG"
case_ lane-tasks 2 WIDTH "^TASKS 5 .*profiles=PROD-R" -- "${I[@]}" --leg LANE-NLP5 --run lane-corpus --binary QB --tasks "$LANE" --width 3 --out "$W/rlt" --box-lane-log "$LOG"
sed 's/^SAWPATH__NLP-46__sqp-qn__H0\tSAWPATH\tsqp-qn/SAWPATH__NLP-46__default__H0\tSAWPATH\tdefault/' "$LANE" > "$W/lane-wrong.tsv"
pre lane-wrong-mutated "grep -qP '^SAWPATH__NLP-46__default__H0\tSAWPATH\tdefault\t' $W/lane-wrong.tsv"
case_ lane-wrong-label 2 ENV-PROFILE "SAWPATH__NLP-46__default__H0' is not a line of legs/lane_nlp5/tasks_lane_nlp5_h0.tsv" -- "${I[@]}" --leg LANE-NLP5 --run lane-i19 --binary QB --tasks "$W/lane-wrong.tsv" --width 4 --out "$W/rlw" --box-lane-log "$LOG"
case_ lane-rerun 2 ARGS "no I-21 re-run" -- "${I[@]}" --leg LANE-NLP5 --run lane-corpus --binary QB --tasks "$LANE" --width 1 --rerun --out "$W/rlr" --box-lane-log "$LOG"
case_ lane-run 2 ARGS "has runs lane-i19, lane-corpus" -- "${I[@]}" --leg LANE-NLP5 --run lane --binary QB --tasks "$LANE" --width 4 --out "$W/rlx" --box-lane-log "$LOG"
case_ lane-x101 2 ENV-PROFILE "is not a line of legs/lane_nlp5/tasks_lane_nlp5_h0.tsv" -- "${I[@]}" --leg LANE-NLP5 --run lane-corpus --binary QB --tasks "$fh5" --width 4 --out "$W/rlm" --box-lane-log "$LOG"
pre no-exec-leg-rows "[ -z \"\$(find $W -path '*/rh5*' -o -path '*/rg6*' -o -path '*/rl*' | head -1)\" ]"
# ================= mirror cases: 2 (lane sha / store record), 29 (record deleted), 14 (R-SELF), roster blob =================
M="$W/mirror"; mkdir -p "$M/legs/lbuild" "$M/legs/lane_nlp5" "$M/legs/rehearsal/i25x" "$M/tools" "$M/readings"
cp "$round/INSTRUMENTS.txt" "$M/"; cp "$I25" "$legs/holdout_check.py" "$legs/qpdcore.py" "$legs/TOPOLOGY.txt" "$legs/MEASURE-COLUMNS.txt" "$legs/COLUMNS-QB-row.txt" "$M/legs/"; cp -r "$legs/interp" "$M/legs/"
cp "$round/tools/runcells2.py" "$round/tools/tasks_pdiv26.tsv" "$NLP5" "$M/tools/"; cp "$legs/lbuild/BINARIES-extra.txt" "$M/legs/lbuild/"
cp "$LANE" "$M/legs/lane_nlp5/"; cp "$RQC" "$M/legs/rehearsal/i25x/"
MI="$M/legs/runcells_qpd.sh"; MX="$M/legs/lbuild/BINARIES-extra.txt"; MS="$M/store/BINARIES.json"; mkdir -p "$M/store"
repin() {  # the mirror INSTRUMENTS.txt line of runcells_qpd.sh carries the mirror script's blob
  local b; b=$(git hash-object "$MI"); sed -i -E "s#^(.*) [0-9a-f]{40} legs/runcells_qpd\.sh legs=\{H5R,G6,LANE-NLP5,REHEARSAL-QC\}#\1 $b legs/runcells_qpd.sh legs={H5R,G6,LANE-NLP5,REHEARSAL-QC}#" "$M/INSTRUMENTS.txt"; }
sed -i -E '/^declare\t/ s/lane_sha256=[0-9a-f]{64}/lane_sha256=0000000000000000000000000000000000000000000000000000000000000000/' "$MX"
pre 2-i19-mutated "! cmp -s $MX $legs/lbuild/BINARIES-extra.txt"
case_ 2-i19 2 BINARIES "hashes to [0-9a-f]{64}, record says 0000" -- bash "$MI" --leg REHEARSAL-QC --run rq-i19 --binary QB --tasks "$RQC" --width 4 --out "$W/r2i" --box-lane-log "$LOG"
cp "$legs/lbuild/BINARIES-extra.txt" "$MX"; sed -i '/^declare\t/d' "$MX"
case_ 29-i19 2 BINARIES "need exactly one record line for QB" -- bash "$MI" --leg REHEARSAL-QC --run rq-i19 --binary QB --tasks "$RQC" --width 4 --out "$W/r29i" --box-lane-log "$LOG"
cp "$legs/lbuild/BINARIES-extra.txt" "$MX"
# corpus record: the mirror script reads a COPY of the store BINARIES.json (the store is never edited)
sed -i "s#^STORE_BIN=.*#STORE_BIN=\"$MS\"#" "$MI"; repin
"$PY" -c 'import json,sys; b=json.load(open(sys.argv[1])); b["QB"]["lane_sha256"]="0"*64; json.dump(b,open(sys.argv[2],"w"),indent=1,sort_keys=True)' "$HVB_DATA/stores/2026-12-qpd-x/BINARIES.json" "$MS"
case_ 2-corpus-pin 2 BINARIES "store BINARIES.json sha256 [0-9a-f]{64} != INSTRUMENTS.txt KIT-BINARIES" -- bash "$MI" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r2cp" --box-lane-log "$LOG"
sed -i -E "s/^# KIT-BINARIES sha256=[0-9a-f]{64}/# KIT-BINARIES sha256=$(sha256sum "$MS" | cut -c1-64)/" "$M/INSTRUMENTS.txt"
case_ 2-corpus-build 2 BINARIES "BUILD.json lane_sha256=0fd3d30d[0-9a-f]* != store entry 0000" -- bash "$MI" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r2cb" --box-lane-log "$LOG"
"$PY" -c 'import json,sys; b=json.load(open(sys.argv[1])); b["QB"]=dict(b["Q0"]); json.dump(b,open(sys.argv[2],"w"),indent=1,sort_keys=True)' "$HVB_DATA/stores/2026-12-qpd-x/BINARIES.json" "$MS"
sed -i -E "s/^# KIT-BINARIES sha256=[0-9a-f]{64}/# KIT-BINARIES sha256=$(sha256sum "$MS" | cut -c1-64)/" "$M/INSTRUMENTS.txt"
case_ 2-corpus-wrong-build 2 BINARIES "store QB build_id fc4defa86710f110 != the corpus-lane build 3eabb21723212e26" -- bash "$MI" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r2cw" --box-lane-log "$LOG"
"$PY" -c 'import json,sys; b=json.load(open(sys.argv[1])); del b["QB"]; json.dump(b,open(sys.argv[2],"w"),indent=1,sort_keys=True)' "$HVB_DATA/stores/2026-12-qpd-x/BINARIES.json" "$MS"
sed -i -E "s/^# KIT-BINARIES sha256=[0-9a-f]{64}/# KIT-BINARIES sha256=$(sha256sum "$MS" | cut -c1-64)/" "$M/INSTRUMENTS.txt"
case_ 29-corpus 2 BINARIES "no entry QB in the store BINARIES.json" -- bash "$MI" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r29c" --box-lane-log "$LOG"
cp "$I25" "$MI"; cp "$round/INSTRUMENTS.txt" "$M/"
printf 'X\tX\tX\t-1\t-\n' >> "$M/legs/lane_nlp5/tasks_lane_nlp5_h0.tsv"
case_ roster-blob 2 BINARIES "roster legs/lane_nlp5/tasks_lane_nlp5_h0.tsv blob != declared" -- bash "$MI" --leg LANE-NLP5 --run lane-corpus --binary QB --tasks "$LANE" --width 4 --out "$W/rrb" --box-lane-log "$LOG"
cp "$LANE" "$M/legs/lane_nlp5/"; echo "# case 14" >> "$MI"
pre 14i-differs "! cmp -s $I25 $MI"
case_ 14i 2 R-SELF "blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS.txt line for leg REHEARSAL-QC" -- bash "$MI" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r14" --box-lane-log "$LOG"
cp "$I25" "$MI"; grep -v ' legs/runcells_qpd\.sh ' "$round/INSTRUMENTS.txt" > "$M/INSTRUMENTS.txt"
pre 14ii-removed "! grep -q 'legs/runcells_qpd.sh ' $M/INSTRUMENTS.txt"
case_ 14ii 2 R-SELF "has no blob line" -- bash "$MI" --leg REHEARSAL-QC --run rq-corpus --binary QB --tasks "$RQC" --width 4 --out "$W/r14b" --box-lane-log "$LOG"
case_ 14iii 2 R-SELF "covers leg G6" -- bash "$I25" --leg G6-NOPE --run nlp5 --binary QB --tasks "$fg6" --width 4 --out "$W/r14c" --box-lane-log "$LOG"
echo "REHEARSAL I-25x cases=$n fails=$fails real_solves=$nsolve (ACOPP30 H0, QB; REHEARSAL-QC) rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]

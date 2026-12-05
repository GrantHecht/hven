#!/usr/bin/env bash
# Rehearsal of I-25 legs/runcells_qpd.sh (DECLARATION-QPD D-13, column Z: cases 2, 3, 14, 16, 29, 33(c), 34(d)(e), 35(e), 36(a),
# 45(a)(b)(c)(d)(f)).  Runs inside ONE box-lane lane hold (never nests box-lane):
#   box-lane -- setsid -w run_i25.sh STAGE2 WORK >> WORK/box-lane.log 2>&1     (WORK/box-lane.log created empty first)
# Positive runs are real (leg REHEARSAL, the pdiv cell MISTAKE default, all four members; rows discarded) and each RUN.prov is
# then read by the committed qpdcore (`rows`, steps 1-6 incl. R-PROTO and ENV-PROFILE).  Every input is checked non-vacuous.
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../.." && pwd); round=$(dirname "$legs")
STAGE2=${1:?stage-2 commit}; W=${2:?work dir}; LOG="$W/box-lane.log"
PY="$HVB_DATA/venvs/kit-p5/bin/python"; I25="$legs/runcells_qpd.sh"; ROSTER="$round/tools/tasks_pdiv26.tsv"
fails=0; n=0
echo "REHEARSAL I-25 legs/runcells_qpd.sh blob $(git hash-object "$I25") qpdcore $(git hash-object "$legs/qpdcore.py") commit $(git -C "$round" rev-parse HEAD) stage2 $STAGE2 utc $(date -u +%Y-%m-%dT%H:%M:%SZ) host $(hostname) BOX_LANE=${BOX_LANE:-unset}"
pre() { if eval "$2"; then echo "  PRECONDITION ok $1: $2"; else echo "  PRECONDITION-FAIL $1: $2"; fails=$((fails+1)); fi; }
case_() {  # case_ ID RC TOKEN REGEX -- argv...
  local id=$1 erc=$2 etok=$3 rx=$4; shift 5; n=$((n+1))
  local out; out=$("$@" 2>&1); local rc=$?
  echo "----- case $id: $*" | cut -c1-260; echo "$out" | grep -vE '^  I-26 (INTERP|KIT)' | tail -8 | sed 's/^/    /'
  local res; res=$(echo "$out" | grep -E '^RESULT (runcells_qpd|qpdcore)' | tail -1)
  if [ "$rc" = "$erc" ] && { [ "$etok" = - ] || echo "$res" | grep -qE " $etok\$"; } && echo "$out" | grep -qE -- "$rx"; then
    echo "CASE $id PASS rc=$rc token=$etok"; else echo "CASE $id FAIL rc=$rc (want $erc $etok) regex /$rx/"; fails=$((fails+1)); fi
}
row() { grep -P "^$1\t" "$ROSTER"; }
mk() { local f="$W/$1.tsv"; shift; : > "$f"; for t in "$@"; do row "$t" >> "$f"; done; echo "$f"; }
pre hold "[ -n \"\${BOX_LANE:-}\" ] && [ \"\$BOX_LANE\" != all ]"
TH0=MISTAKE__default__H0; TP=MISTAKE__default__P; TX1=MISTAKE__default__X1; TX2=MISTAKE__default__X2
for t in $TH0 $TP $TX1 $TX2; do pre "roster-$t" "row $t >/dev/null"; done
I=( "$PY" -c 'pass' ); I=( bash "$I25" )
# ---- 16: a clean run (g1bR, PROD-R) whose RUN.prov passes R-PROTO (qpdcore rows)
f16=$(mk c16 $TH0)
case_ 16 0 - "^DONE PROD-R runcells2_rc=0" -- "${I[@]}" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 4 --out "$W/r16" --box-lane-log "$LOG"
case_ 16-proto 0 - "^ROWS .*$TH0=reached" -- "$PY" "$legs/qpdcore.py" rows --leg REHEARSAL --run g1bR --root "$W/r16" --stage2 "$STAGE2" --mode production "$W/r16/PROD-R"
# ---- 33(c): MKL/OMP 8 in the caller's environment: overridden, RUN.prov reads 1, rc 0
f33=$(mk c33 $TP)
case_ 33c 0 - "^DONE PROD-R runcells2_rc=0" -- env MKL_NUM_THREADS=8 OMP_NUM_THREADS=8 "${I[@]}" --leg REHEARSAL --run g1bR --binary QB --tasks "$f33" --width 4 --out "$W/r33" --box-lane-log "$LOG"
pre 33c-prov "grep -qx mkl_num_threads=1 $W/r33/PROD-R/RUN.prov && grep -qx omp_num_threads=1 $W/r33/PROD-R/RUN.prov"
case_ 33c-proto 0 - "^ROWS " -- "$PY" "$legs/qpdcore.py" rows --leg REHEARSAL --run g1bR --root "$W/r33" --stage2 "$STAGE2" --mode production "$W/r33/PROD-R"
# ---- 45(a): one run of each allowed profile id (PROD-R above; PDIV-DIAG, -SEED-1, -SEED-2; PDIV-SEEDONLY-1, -2)
f45g=$(mk c45g $TH0 $TP $TX1 $TX2); f45s=$(mk c45s $TX1 $TX2)
case_ 45a-g1b 0 - "^DONE PDIV-DIAG-SEED-2 runcells2_rc=0" -- "${I[@]}" --leg REHEARSAL --run g1b --binary QB+pdiv6 --tasks "$f45g" --width 4 --out "$W/r45g" --box-lane-log "$LOG"
case_ 45a-g1bS 0 - "^DONE PDIV-SEEDONLY-2 runcells2_rc=0" -- "${I[@]}" --leg REHEARSAL --run g1bS --binary QB+pdiv6 --tasks "$f45s" --width 4 --out "$W/r45s" --box-lane-log "$LOG"
for s in r45g/PDIV-DIAG r45g/PDIV-DIAG-SEED-1 r45g/PDIV-DIAG-SEED-2 r45s/PDIV-SEEDONLY-1 r45s/PDIV-SEEDONLY-2; do
  run=g1b; [ "${s%%/*}" = r45s ] && run=g1bS
  case_ "45a-$(basename $s)" 0 - "^ENV-PROFILE|^ROWS " -- "$PY" "$legs/qpdcore.py" rows --leg REHEARSAL --run $run --root "$W/${s%%/*}" --stage2 "$STAGE2" --mode diagnostic "$W/$s"
  echo "    RUN.prov $(grep -E '^(env_profile|env_hven)=' "$W/$s/RUN.prov" | tr '\n' ' ')"
done
# the profiles really act (non-vacuity): diag logs written under PDIV-DIAG*, none under SEEDONLY; the seed moves the start point
pre 45a-diag-written "[ -s $W/r45g/PDIV-DIAG/$TH0.diag ] && [ -s $W/r45g/PDIV-DIAG-SEED-1/$TX1.diag ]"
pre 45a-seedonly-inert "! ls $W/r45s/PDIV-SEEDONLY-1/*.diag $W/r45s/PDIV-SEEDONLY-2/*.diag >/dev/null 2>&1"
pre 45a-seed-moves-x0 "! cmp -s <(grep -vE '^(problem|options_label|hven_pin_sha|side.backend_solve)' $W/r45g/PDIV-DIAG/$TH0.row) <(grep -vE '^(problem|options_label|hven_pin_sha|side.backend_solve)' $W/r45g/PDIV-DIAG-SEED-1/$TX1.row)"
pre 45a-seedonly-equals-diag-seed "diff <(grep -vE '^side.backend_solve(s|_rhs|_refine)_detector=' $W/r45g/PDIV-DIAG-SEED-1/$TX1.row) <(grep -vE '^side.backend_solve(s|_rhs|_refine)_detector=' $W/r45s/PDIV-SEEDONLY-1/$TX1.row) >/dev/null"
# ---- 45(b): HVEN_PDIV_QPDUMP in the caller's environment is dropped (sentinel dir stays empty; a direct run proves the knob writes)
mkdir -p "$W/qpdump-sentinel" "$W/qpdump-positive"
lane=$(sed -n 's/^lane_path=//p' <(grep -P '^diag\t' "$legs/lbuild/BINARIES-extra.txt" | tr '\t' '\n'))
(cd /home/ghecht/Projects/hven-bench-qpdr-i19 && env -i PATH=/usr/bin:/bin MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 HVEN_PDIV_LOG= HVEN_PDIV_VEC= HVEN_PDIV_QPDUMP="$W/qpdump-positive" \
   taskset -c "${BOX_LANE_PHYS%% *}" "$lane" --lane hven-sqp --problem MISTAKE --options default --budget-iters 0 > "$W/qpdump-positive.row" 2>/dev/null)
pre 45b-knob-writes "[ -n \"\$(ls -A $W/qpdump-positive)\" ]"
f45b=$(mk c45b $TH0)
case_ 45b-env 0 - "^DONE PDIV-DIAG runcells2_rc=0" -- env HVEN_PDIV_QPDUMP="$W/qpdump-sentinel" HVEN_QPD_FORCE=1 "${I[@]}" --leg REHEARSAL --run g1b --binary QB+pdiv6 --tasks "$f45b" --width 4 --out "$W/r45b" --box-lane-log "$LOG"
pre 45b-dropped "[ -z \"\$(ls -A $W/qpdump-sentinel)\" ] && grep -qx 'env_hven=HVEN_PDIV_LOG=$W/r45b/PDIV-DIAG/<task>.diag,HVEN_PDIV_VEC=$W/r45b/PDIV-DIAG/<task>.vec' $W/r45b/PDIV-DIAG/RUN.prov"
printf '%s\tHVEN_PDIV_QPDUMP=%s\n' "$(row $TH0)" "$W/qpdump-sentinel" > "$W/c45b6.tsv"
case_ 45b-col6 2 ENV-PROFILE "non-empty sixth column" -- "${I[@]}" --leg REHEARSAL --run g1b --binary QB+pdiv6 --tasks "$W/c45b6.tsv" --width 4 --out "$W/r45b6" --box-lane-log "$LOG"
# ---- 45(c): an X1 task with seed 3, an H0 task with a seed, an X2 task with no seed
row $TX1 | awk -F'\t' -v OFS='\t' '{$5=3; print}' > "$W/c45c1.tsv"; row $TH0 | awk -F'\t' -v OFS='\t' '{$5=1; print}' > "$W/c45c2.tsv"; row $TX2 | awk -F'\t' -v OFS='\t' '{$5="-"; print}' > "$W/c45c3.tsv"
pre 45c-mutated "! grep -qxFf $W/c45c1.tsv $ROSTER && ! grep -qxFf $W/c45c2.tsv $ROSTER && ! grep -qxFf $W/c45c3.tsv $ROSTER"
case_ 45c-x1seed3 2 ENV-PROFILE "ENV-PROFILE" -- "${I[@]}" --leg REHEARSAL --run g1b --binary QB+pdiv6 --tasks "$W/c45c1.tsv" --width 4 --out "$W/r45c1" --box-lane-log "$LOG"
case_ 45c-h0seed 2 ENV-PROFILE "ENV-PROFILE" -- "${I[@]}" --leg REHEARSAL --run g1b --binary QB+pdiv6 --tasks "$W/c45c2.tsv" --width 4 --out "$W/r45c2" --box-lane-log "$LOG"
case_ 45c-x2noseed 2 ENV-PROFILE "ENV-PROFILE" -- "${I[@]}" --leg REHEARSAL --run g1b --binary QB+pdiv6 --tasks "$W/c45c3.tsv" --width 4 --out "$W/r45c3" --box-lane-log "$LOG"
# ---- 45(d): HVEN_QPD_FORCE in a REACH-ON task; 45(f): a seed-only control whose HVEN_PDIV_LOG is a path
printf '%s\tHVEN_QPD_REACH={OUT}/%s.reach;HVEN_QPD_FORCE=1\n' "$(row $TH0)" $TH0 > "$W/c45d.tsv"
case_ 45d 2 ENV-PROFILE "non-empty sixth column" -- "${I[@]}" --leg REHEARSAL --run g1b --binary QB+pdiv6 --tasks "$W/c45d.tsv" --width 4 --out "$W/r45d" --box-lane-log "$LOG"
printf '%s\tHVEN_PDIV_LOG=%s/x.diag\n' "$(row $TX1)" "$W" > "$W/c45f.tsv"
case_ 45f 2 ENV-PROFILE "non-empty sixth column" -- "${I[@]}" --leg REHEARSAL --run g1bS --binary QB+pdiv6 --tasks "$W/c45f.tsv" --width 4 --out "$W/r45f" --box-lane-log "$LOG"
# ---- 34(d) width 3; 34(e) a hold whose cpu set spans 3 physical cores; 35(e) no hold; 36(a) hs001
case_ 34d 2 WIDTH "declared co-run width is 4, not 3" -- "${I[@]}" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 3 --out "$W/r34d" --box-lane-log "$LOG"
p=($BOX_LANE_PHYS); three="${p[0]}-${p[2]},$((p[0]+8))-$((p[2]+8))"
pre 34e-three-cores "[ \$(echo $three | tr ',' '\n' | wc -l) = 2 ]"
case_ 34e 2 PINNING "give 3 distinct physical cores, need 4" -- taskset -c "$three" "${I[@]}" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 4 --out "$W/r34e" --box-lane-log "$LOG"
case_ 35e 2 HOLD "not inside a box-lane hold" -- env -u BOX_LANE "${I[@]}" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 4 --out "$W/r35e" --box-lane-log "$LOG"
case_ 36a 2 HOLDOUT "I-26 rc 2" -- "${I[@]}" --leg REHEARSAL --run g1bR --binary QB --tasks "$here/../holdout/case36a-hs001.tsv" --width 4 --out "$W/r36a" --box-lane-log "$LOG"
pre 36a-input "grep -q hs001 $here/../holdout/case36a-hs001.tsv"
case_ 3 2 BINARIES "unknown arm or diagnostic id R" -- "${I[@]}" --leg REHEARSAL --run g1bR --binary R --tasks "$f16" --width 4 --out "$W/r3" --box-lane-log "$LOG"
# ---- mirror cases: 2 (lane sha differs), 29 (declare line deleted), 14 (R-SELF)
M="$W/mirror"; mkdir -p "$M/legs/lbuild" "$M/tools"
cp "$round/INSTRUMENTS.txt" "$M/"; cp "$I25" "$legs/holdout_check.py" "$legs/TOPOLOGY.txt" "$M/legs/"; cp -r "$legs/interp" "$M/legs/"
cp "$round/tools/runcells2.py" "$ROSTER" "$M/tools/"; cp "$legs/lbuild/BINARIES-extra.txt" "$M/legs/lbuild/"
MX="$M/legs/lbuild/BINARIES-extra.txt"
sed -i -E '/^declare\t/ s/lane_sha256=[0-9a-f]{64}/lane_sha256=0000000000000000000000000000000000000000000000000000000000000000/' "$MX"
pre 2-mutated "! cmp -s $MX $legs/lbuild/BINARIES-extra.txt"
case_ 2 2 BINARIES "hashes to [0-9a-f]{64}, record says 0000" -- bash "$M/legs/runcells_qpd.sh" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 4 --out "$W/r2" --box-lane-log "$LOG"
cp "$legs/lbuild/BINARIES-extra.txt" "$MX"; sed -i '/^declare\t/d' "$MX"
pre 29-deleted "! grep -q '^declare' $MX && grep -q '^declare' $legs/lbuild/BINARIES-extra.txt"
case_ 29 2 BINARIES "need exactly one record line for QB" -- bash "$M/legs/runcells_qpd.sh" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 4 --out "$W/r29" --box-lane-log "$LOG"
cp "$legs/lbuild/BINARIES-extra.txt" "$MX"; echo "# case 14" >> "$M/legs/runcells_qpd.sh"
pre 14i-differs "! cmp -s $I25 $M/legs/runcells_qpd.sh"
case_ 14i 2 R-SELF "blob [0-9a-f]{40} != INSTRUMENTS.txt" -- bash "$M/legs/runcells_qpd.sh" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 4 --out "$W/r14" --box-lane-log "$LOG"
cp "$I25" "$M/legs/"; grep -v ' legs/runcells_qpd\.sh ' "$round/INSTRUMENTS.txt" > "$M/INSTRUMENTS.txt"
pre 14ii-removed "! grep -q 'legs/runcells_qpd.sh ' $M/INSTRUMENTS.txt"
case_ 14ii 2 R-SELF "has 0 blob lines" -- bash "$M/legs/runcells_qpd.sh" --leg REHEARSAL --run g1bR --binary QB --tasks "$f16" --width 4 --out "$W/r14b" --box-lane-log "$LOG"
echo "REHEARSAL I-25 cases=$n fails=$fails rc=$([ $fails = 0 ] && echo 0 || echo 1)"
[ "$fails" = 0 ]

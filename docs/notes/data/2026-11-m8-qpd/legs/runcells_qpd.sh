#!/usr/bin/env bash
# QPD I-25 runcells_qpd.sh (DECLARATION-QPD D-6.2 I-25, D-2.4.1 environment profiles, D-6.1 R-PROTO; C739 rulings 4, 5).
#   runcells_qpd.sh --leg LEG --run RUN --binary ID --tasks TSV --width W --out DIR --box-lane-log LOG [--rerun --wall S]
# Runs inside a box-lane hold it does not take itself (box-lane is never nested):
#   box-lane [--exclusive] -- setsid -w runcells_qpd.sh ... --box-lane-log LOG >> LOG 2>&1
# Pre-launch checks, in order, each refusal rc 2 with its token first: R-SELF (leg-scoped, I-RSELF-LEG), INTERP, ARGS, BINARIES (the record line exists
# and the lane binary on disk hashes to it), HOLDOUT (I-26 over the task file), ENV-PROFILE (task file vs the closed profile
# table: seed column vs member, an empty sixth column), WIDTH (the leg's declared width: 4 co-run; 1 only with --rerun, I-21),
# HOLD (BOX_LANE set, an ancestor holds the lane lock(s) -- the kit's own check -- and LOG's last box-lane line is this
# hold; --rerun needs the exclusive hold), PINNING (width CPUs from BOX_LANE_PHYS inside the hold's affinity, on distinct
# physical cores per legs/TOPOLOGY.txt, every SMT sibling of a chosen CPU inside the hold, so it stays idle).
# Then ONE runcells2.py process per sub-run (one sub-run per environment profile, <out>/<profile>/, own RUN.prov), pinned with
# taskset to the chosen CPUs; runcells2 pins one solver child per chosen CPU (BOX_LANE_PHYS = the chosen CPUs).  The child
# environment is built from nothing (env -i): PATH, LC_ALL, HOME/TMPDIR under the sub-run, MKL_NUM_THREADS=1,
# OMP_NUM_THREADS=1, RUNCELLS_TIMEOUT=<the leg's wall>, BOX_LANE_PHYS; the profile's HVEN_* come from runcells2's defaults /
# its NAME=value extra arguments / the task file's seed column, and nothing comes from the caller's environment.
# A timed-out task (runcells2 log `done <task> rc=124`) whose .row is empty gets the echo lines CELL_BEGIN, problem_set (as
# I-26 resolves it from the harness pins), problem, options_label written by this script (C739 ruling 5); a non-empty
# partial .row is left as it is.  rc 0 = every sub-run complete (runcells2 rc 0); rc 1 = a runcells2 process failed;
# rc 2 = a pre-launch refusal.
set -uo pipefail
legs=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); round=$(dirname "$legs"); self="$legs/runcells_qpd.sh"
instr="$round/INSTRUMENTS.txt"; extra="$legs/lbuild/BINARIES-extra.txt"; topo="$legs/TOPOLOGY.txt"
SELF_REL=legs/runcells_qpd.sh
HARNESS=/home/ghecht/Projects/hven-bench-qpdr-i19; HARNESS_SHA=56fa03fdf40acb38275f0a46058ddbd2da925f0e   # D-2.3 i19
ROSTER="$round/tools/tasks_pdiv26.tsv"; ROSTER_BLOB=d214416a660b71e1d1bdba2c3277adfcf6f9a220
RUNCELLS="$round/tools/runcells2.py"; RUNCELLS_BLOB=64f99796bdab704178b6ede4c95ff4853957a666
utc() { date -u +%Y-%m-%dT%H:%M:%SZ; }
refuse() { echo "$1 $2"; echo "RESULT runcells_qpd rc=2 $1"; exit 2; }
blob=$(git hash-object "$self")
echo "INSTRUMENT $SELF_REL blob $blob"
echo "STAMP host=$(hostname) utc=$(utc) argv=$*"

# ---- R-SELF, leg-scoped (INTERPRETATIONS-QPD I-RSELF-LEG): the INSTRUMENTS.txt line for this file whose legs={...} covers
# --leg (pre-scanned here; every other argument is parsed below), checked by legs/qpdcore.py's self_check (one implementation)
pre_leg=""; prev=""; for a in "$@"; do [ "$prev" = --leg ] && pre_leg=$a; prev=$a; done
: "${HVB_DATA:?HVB_DATA is not set}"; PY="$HVB_DATA/venvs/kit-p5/bin/python"
rs=$("$PY" "$legs/qpdcore.py" rself --rel "$SELF_REL" --path "$self" --leg "$pre_leg" 2>&1); rsrc=$?
[ "$rsrc" = 0 ] || refuse R-SELF "$(printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1 | sed 's/^R-SELF //') (qpdcore rself rc $rsrc)"
printf '%s\n' "$rs" | grep -E '^R-SELF ' | head -1
# ---- INTERP (INSTRUMENTS.txt INTERPRETER PIN; also the interpreter runcells2 and I-26 run under)
pin_sha=$(grep -oE 'kit-p5\.pip-freeze\.txt, sha256 [0-9a-f]{64}' "$instr" | awk '{print $3}')
pin_ver=$(grep -oE '\), Python [0-9]+\.[0-9]+\.[0-9]+, created' "$instr" | awk '{print $3}' | tr -d ,)
live_sha=$("$PY" -m pip freeze 2>/dev/null | sha256sum | cut -c1-64); live_ver=$("$PY" -c 'import sys; print(sys.version.split()[0])' 2>/dev/null)
[ -n "$pin_sha" ] && [ "$live_sha" = "$pin_sha" ] && [ "$live_ver" = "$pin_ver" ] \
  || refuse INTERP "python $PY $live_ver freeze $live_sha != pinned $pin_ver $pin_sha"
echo "INTERP python=$PY version=$live_ver freeze_sha256=$live_sha"
kit_tree=$(grep -oE 'KIT-TREE [0-9a-f]{40}' "$instr" | head -1 | awk '{print $2}')
kit_exp="$HVB_DATA/$(grep -oE 'read-only export: \$HVB_DATA/kits/[^/ ]+' "$instr" | head -1 | sed 's#.*\$HVB_DATA/##')"
kid=$(TMPDIR="$HVB_DATA/tmp" PYTHONPATH="$kit_exp" "$PY" -c 'import sys; from pathlib import Path; from hvb.guard.self import kit_identity
k = kit_identity(Path(sys.argv[1])); print(k.version, k.tree, int(k.dirty))' "$kit_exp" 2>&1) || refuse KIT "kit export $kit_exp: $kid"
set -- $kid "$@"; [ "$2" = "$kit_tree" ] && [ "$3" = 0 ] || refuse KIT "kit export tree $2 dirty=$3 != KIT-TREE $kit_tree"; kver=$1; shift 3
echo "KIT version=$kver tree=$kit_tree export=$kit_exp"

# ---- ARGS
leg=""; run=""; bid=""; tasks=""; width=""; out=""; bll=""; rerun=0; wall=""
while [ $# -gt 0 ]; do
  case "$1" in
    --leg) leg=${2:-}; shift 2 ;; --run) run=${2:-}; shift 2 ;; --binary) bid=${2:-}; shift 2 ;;
    --tasks) tasks=${2:-}; shift 2 ;; --width) width=${2:-}; shift 2 ;; --out) out=${2:-}; shift 2 ;;
    --box-lane-log) bll=${2:-}; shift 2 ;; --rerun) rerun=1; shift ;; --wall) wall=${2:-}; shift 2 ;;
    *) refuse ARGS "unknown argument $1" ;;
  esac
done
[ -n "$leg" ] && [ -n "$run" ] && [ -n "$bid" ] && [ -f "$tasks" ] && [ -n "$width" ] && [ -n "$out" ] && [ -n "$bll" ] \
  || refuse ARGS "need --leg --run --binary --tasks FILE --width --out --box-lane-log"
# The leg table (D-7, D-11, D-2.4.1, C739 ruling 4).  run -> binary and members; the co-run width; the declared wall.
#   G1-B (r4-2): g1b = QB+pdiv6 H0 P X1 X2; g1bR = QB H0 P; g1bS = QB+pdiv6 X1 X2.  Wall 3600 s (C739 ruling 4).
#   PREFLIGHT (D-13 pre-flight health rows, discarded): health = QB or QB+pdiv6, any member.  Wall 3600 s.
#   P18 (D-5.1 P18 observation, i19 lane): p18 = QB H0 P.  Co-run wall 1 s; I-21's solo re-runs at 1 s and 3600 s.
#   REHEARSAL (D-13; rows discarded): as G1-B, wall 600 s, --out must lie under $HVB_DATA/tmp.
case "$leg" in
  G1-B|REHEARSAL) case "$run" in g1b) rb="QB+pdiv6"; rm="H0 P X1 X2" ;; g1bR) rb=QB; rm="H0 P" ;; g1bS) rb="QB+pdiv6"; rm="X1 X2" ;;
                  *) refuse ARGS "leg $leg has no run $run (g1b, g1bR, g1bS)" ;; esac
                  dwall=3600; [ "$leg" = REHEARSAL ] && dwall=600; walls="$dwall" ;;
  PREFLIGHT) [ "$run" = health ] || refuse ARGS "leg PREFLIGHT has only run health"; rb="$bid"; rm="H0 P X1 X2"; dwall=3600; walls=3600 ;;
  P18) [ "$run" = p18 ] || refuse ARGS "leg P18 has only run p18"; rb=QB; rm="H0 P"; dwall=1; walls="1 3600" ;;
  *) refuse ARGS "unknown leg $leg (this blob serves G1-B, PREFLIGHT, P18, REHEARSAL)" ;;
esac
[ -n "$wall" ] || wall=$dwall
case " $walls " in *" $wall "*) ;; *) refuse ARGS "wall $wall s is not a declared wall of leg $leg ($walls)" ;; esac
[ "$rerun" = 1 ] || [ "$wall" = "$dwall" ] || refuse ARGS "wall $wall != leg $leg's co-run wall $dwall (other walls are I-21's --rerun)"
case "$bid" in QB|QB+pdiv6) ;; *) refuse BINARIES "unknown arm or diagnostic id $bid (refused: R, R', H0, QPD, PRIMARY, OFF, -R1a..-R1d, QPD-P, QX, B8, QPC*; this blob runs QB and QB+pdiv6)" ;; esac
[ "$bid" = "$rb" ] || refuse ARGS "run $run of leg $leg runs binary $rb, not $bid"
if [ "$leg" = REHEARSAL ] || [ "$leg" = PREFLIGHT ]; then
  case "$(realpath -m "$out")/" in "$(realpath "$HVB_DATA/tmp")"/*) ;; *) refuse ARGS "leg $leg writes only under \$HVB_DATA/tmp, not $out" ;; esac
fi

# ---- BINARIES (C739 ruling 1 records, legs/lbuild/BINARIES-extra.txt)
[ -f "$extra" ] || refuse BINARIES "no $extra"
if [ "$bid" = QB ]; then rec=$(grep -P '^declare\tarm=QB\tlane=i19\t' "$extra"); pinkey=hven_sha
else rec=$(grep -P '^diag\tdiag_id=QB\+pdiv6\t' "$extra"); pinkey=derived_commit; fi
[ "$(printf '%s\n' "$rec" | grep -c .)" = 1 ] || refuse BINARIES "need exactly one record line for $bid in $extra"
field() { printf '%s' "$rec" | tr '\t' '\n' | sed -n "s/^$1=//p" | head -1; }
pin=$(field "$pinkey"); lane=$(field lane_path); lane_sha=$(field lane_sha256); compiler=$(field compiler)
[[ "$pin" =~ ^[0-9a-f]{40}$ ]] && [ -x "$lane" ] || refuse BINARIES "record for $bid lacks a pin or an executable lane path"
got=$(sha256sum "$lane" | cut -c1-64); [ "$got" = "$lane_sha" ] || refuse BINARIES "lane binary $lane hashes to $got, record says $lane_sha"
echo "BINARIES $bid pin=$pin lane=$lane sha256=$lane_sha record_blob=$(git hash-object "$extra")"
[ "$(git hash-object "$RUNCELLS")" = "$RUNCELLS_BLOB" ] || refuse BINARIES "tools/runcells2.py blob != declared $RUNCELLS_BLOB"
[ "$(git hash-object "$ROSTER")" = "$ROSTER_BLOB" ] || refuse BINARIES "tools/tasks_pdiv26.tsv blob != declared $ROSTER_BLOB"
[ "$(git -C "$HARNESS" rev-parse HEAD)" = "$HARNESS_SHA" ] || refuse BINARIES "harness $HARNESS is not at $HARNESS_SHA"

# ---- HOLDOUT (I-26 over the task file's names)
hc=$(cd "$round" && "$PY" "$legs/holdout_check.py" --leg "$leg" --harness "$HARNESS" --harness-sha "$HARNESS_SHA" --task-file "$tasks" 2>&1); hrc=$?
echo "$hc" | grep -E '^(RESULT|TRAIN|HOLDOUT|R-SELF|INTERP|KIT|INPUT|NONVAC)' | sed 's/^/  I-26 /'
[ "$hrc" = 0 ] || refuse HOLDOUT "I-26 rc $hrc over $tasks"

# ---- ENV-PROFILE (D-2.4.1): every task line is a roster line verbatim; member, seed and sixth column fixed by the table
profile_of() {  # profile_of MEMBER -> profile id for (leg, run, binary, member)
  case "$run:$bid:$1" in
    g1b:QB+pdiv6:H0|g1b:QB+pdiv6:P|health:QB+pdiv6:H0|health:QB+pdiv6:P) echo PDIV-DIAG ;;
    g1b:QB+pdiv6:X1|health:QB+pdiv6:X1) echo PDIV-DIAG-SEED-1 ;;
    g1b:QB+pdiv6:X2|health:QB+pdiv6:X2) echo PDIV-DIAG-SEED-2 ;;
    g1bR:QB:H0|g1bR:QB:P|health:QB:H0|health:QB:P|p18:QB:H0|p18:QB:P) echo PROD-R ;;
    g1bS:QB+pdiv6:X1) echo PDIV-SEEDONLY-1 ;; g1bS:QB+pdiv6:X2) echo PDIV-SEEDONLY-2 ;;
    *) echo "" ;;
  esac
}
declare -A groups; ntask=0
while IFS= read -r line || [ -n "$line" ]; do
  [ -z "${line//[[:space:]]/}" ] && continue; [ "${line:0:1}" = "#" ] && continue
  IFS=$'\t' read -r -a f <<< "$line"
  nf=$(printf '%s' "$line" | awk -F'\t' '{print NF}')
  [ "$nf" = 5 ] || { [ "$nf" = 6 ] && [ -z "${f[5]:-}" ]; } || refuse ENV-PROFILE "task ${f[0]}: a non-empty sixth column (per-task ENV=VAL) is refused for every profile of this leg: '${f[5]:-}'"
  grep -qxF -- "$(printf '%s' "$line" | cut -f1-5)" "$ROSTER" || refuse ENV-PROFILE "task line '${f[0]}' is not a line of tools/tasks_pdiv26.tsv"
  mem=${f[0]##*__}; case " $rm " in *" $mem "*) ;; *) refuse ENV-PROFILE "task ${f[0]}: member $mem is not a member of run $run ($rm)" ;; esac
  case "$mem" in H0|P) [ "${f[4]}" = - ] || refuse ENV-PROFILE "task ${f[0]}: member $mem carries seed ${f[4]} (H0/P run with no seed)" ;;
                 X1) [ "${f[4]}" = 1 ] || refuse ENV-PROFILE "task ${f[0]}: member X1 needs seed 1, has ${f[4]}" ;;
                 X2) [ "${f[4]}" = 2 ] || refuse ENV-PROFILE "task ${f[0]}: member X2 needs seed 2, has ${f[4]}" ;; esac
  p=$(profile_of "$mem"); [ -n "$p" ] || refuse ENV-PROFILE "no allowed profile for ($leg, $run, $bid, $mem)"
  groups[$p]+="$line"$'\n'; ntask=$((ntask+1))
done < "$tasks"
[ "$ntask" -gt 0 ] || refuse ARGS "no task in $tasks"
dups=$(grep -v '^#' "$tasks" | cut -f1 | grep . | sort | uniq -d | head -1); [ -z "$dups" ] || refuse ENV-PROFILE "task $dups listed twice"
echo "TASKS $ntask from $tasks sha256=$(sha256sum "$tasks" | cut -c1-64) profiles=$(printf '%s ' "${!groups[@]}")"

# ---- WIDTH
if [ "$rerun" = 1 ]; then [ "$width" = 1 ] || refuse WIDTH "an I-21 re-run runs at width 1, not $width"
else [ "$width" = 4 ] || refuse WIDTH "leg $leg's declared co-run width is 4, not $width"; fi

# ---- HOLD (box-lane; the kit's own lock-ancestry check, hvb.run.lane._holder_of)
[ -n "${BOX_LANE:-}" ] || refuse HOLD "not inside a box-lane hold (BOX_LANE unset)"
case "$BOX_LANE" in 0|1|all) ;; *) refuse HOLD "BOX_LANE=$BOX_LANE" ;; esac
[ "$rerun" = 0 ] || [ "$BOX_LANE" = all ] || refuse HOLD "an I-21 re-run needs the --exclusive hold (BOX_LANE=all), not lane $BOX_LANE"
[ "$rerun" = 1 ] || [ "$BOX_LANE" != all ] || refuse HOLD "a co-run leg runs in one 4-core lane, not under --exclusive"
holder=$(TMPDIR="$HVB_DATA/tmp" PYTHONPATH="$kit_exp" "$PY" -c 'import os, sys
from hvb.run.lane import default_lane_config, _holder_of
cfg = default_lane_config(); lane = sys.argv[1]; pid = int(sys.argv[2])
keys = ["0", "1"] if lane == "all" else [lane]
hs = {_holder_of(cfg.lane_locks[k], write=True, pid=pid)[0] for k in keys}
if lane == "all": hs.add(_holder_of(cfg.legacy_lock, write=True, pid=pid)[0])
assert len(hs) == 1, hs; print(hs.pop())' "$BOX_LANE" "$$" 2>&1) || refuse HOLD "no ancestor holds the lane lock(s) of BOX_LANE=$BOX_LANE: $(printf '%s' "$holder" | tail -1)"
[ -f "$bll" ] || refuse HOLD "box-lane log $bll does not exist"
acq=$(grep -E '^box-lane: (lane [01]|exclusive) acquired ' "$bll" | tail -1)
case "$BOX_LANE" in all) want_acq="box-lane: exclusive acquired" ;; *) want_acq="box-lane: lane $BOX_LANE acquired" ;; esac
[ "${acq#"$want_acq"}" != "$acq" ] || refuse HOLD "the last box-lane line of $bll is '$acq', not this hold ($want_acq)"
aff=$(awk '/^Cpus_allowed_list/{print $2}' /proc/self/status)
hold_start=$(utc)
echo "HOLD lane=$BOX_LANE cpus=$aff holder=$holder acquired='${acq#box-lane: }' start=$hold_start leg=$leg run=$run pid=$$" >> "$bll"

# ---- PINNING (legs/TOPOLOGY.txt)
[ -f "$topo" ] || refuse PINNING "no $topo"
expand() { local s=$1 o="" a b x; IFS=, read -r -a parts <<< "$s"; for x in "${parts[@]}"; do if [[ $x == *-* ]]; then a=${x%-*}; b=${x#*-}; o+="$(seq -s ' ' "$a" "$b") "; else o+="$x "; fi; done; echo $o; }
affl=" $(expand "$aff") "
chosen=(); declare -A seen
for c in ${BOX_LANE_PHYS:-}; do
  [ "${#chosen[@]}" -ge "$width" ] && break
  [[ "$affl" == *" $c "* ]] || continue
  core=$(awk -v c="$c" '$1==c{print $2":"$3}' "$topo"); [ -n "$core" ] || refuse PINNING "cpu $c is not in $topo"
  [ -z "${seen[$core]:-}" ] || continue; seen[$core]=1
  sib=$(awk -v c="$c" '$1==c{print $4}' "$topo")
  for s in $(expand "$sib"); do [[ "$affl" == *" $s "* ]] || refuse PINNING "the SMT sibling $s of cpu $c is outside the hold's cpus ($aff): it could not be kept idle"; done
  chosen+=("$c")
done
[ "${#chosen[@]}" = "$width" ] || refuse PINNING "the hold's cpus ($aff; BOX_LANE_PHYS='${BOX_LANE_PHYS:-}') give ${#chosen[@]} distinct physical cores, need $width"
core_map=$(IFS=,; echo "${chosen[*]}")
echo "PINNING core_map=$core_map width=$width (one runcells2 child per cpu; siblings held idle)"

# ---- launch: one sub-run per profile
host_cpu=$(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | sed 's/^ //')
mkdir -p "$out"; rc_all=0
for prof in $(printf '%s\n' "${!groups[@]}" | sort); do
  sub="$out/$prof"
  if [ -e "$sub" ] && [ -n "$(ls -A "$sub" 2>/dev/null)" ]; then refuse RUNDIR "sub-run $sub exists and is not empty (a run directory is never reused)"; fi
  mkdir -p "$sub/tmp"; printf '%s' "${groups[$prof]}" > "$sub/tasks.tsv"
  case "$prof" in
    PDIV-DIAG) xargs=(); envh="HVEN_PDIV_LOG=$sub/<task>.diag,HVEN_PDIV_VEC=$sub/<task>.vec" ;;
    PDIV-DIAG-SEED-1) xargs=(); envh="HVEN_PDIV_LOG=$sub/<task>.diag,HVEN_PDIV_VEC=$sub/<task>.vec,HVEN_PDIV_X0_SEED=1" ;;
    PDIV-DIAG-SEED-2) xargs=(); envh="HVEN_PDIV_LOG=$sub/<task>.diag,HVEN_PDIV_VEC=$sub/<task>.vec,HVEN_PDIV_X0_SEED=2" ;;
    PROD-R) xargs=(HVEN_PDIV_LOG= HVEN_PDIV_VEC=); envh="HVEN_PDIV_LOG=,HVEN_PDIV_VEC=" ;;
    PDIV-SEEDONLY-1) xargs=(HVEN_PDIV_LOG= HVEN_PDIV_VEC=); envh="HVEN_PDIV_LOG=,HVEN_PDIV_VEC=,HVEN_PDIV_X0_SEED=1" ;;
    PDIV-SEEDONLY-2) xargs=(HVEN_PDIV_LOG= HVEN_PDIV_VEC=); envh="HVEN_PDIV_LOG=,HVEN_PDIV_VEC=,HVEN_PDIV_X0_SEED=2" ;;
  esac
  members=$(cut -f1 "$sub/tasks.tsv" | sed 's/.*__//' | sort -u | paste -sd,)
  start=$(utc)
  { echo "format=qpd-run-prov/1"; echo "leg=$leg"; echo "run=$run"; echo "env_profile=$prof"; echo "env_hven=$envh"
    echo "binary_id=$bid"; echo "hven_pin_sha=$pin"; echo "binary_path=$lane"; echo "binary_sha256=$lane_sha"
    echo "binaries_record=legs/lbuild/BINARIES-extra.txt:$(git hash-object "$extra")"; echo "members=$members"
    echo "tasks_file=$sub/tasks.tsv"; echo "tasks_source=$(realpath "$tasks")"; echo "tasks_sha256=$(sha256sum "$sub/tasks.tsv" | cut -c1-64)"
    echo "tasks=$(grep -c . "$sub/tasks.tsv")"; echo "harness=$HARNESS"; echo "harness_sha=$HARNESS_SHA"
    echo "runcells2=tools/runcells2.py:$RUNCELLS_BLOB"; echo "instrument=$SELF_REL:$blob"; echo "timeout_s=$wall"
    echo "rerun=$rerun"; echo "mkl_num_threads=1"; echo "omp_num_threads=1"; echo "width=$width"
    echo "exclusive=$([ "$BOX_LANE" = all ] && echo 1 || echo 0)"; echo "core_map=$core_map"; echo "box_lane=$BOX_LANE"
    echo "box_lane_cpus=$aff"; echo "box_lane_log=$(realpath "$bll")"; echo "hold_start=$hold_start"
    echo "compiler=$compiler"; echo "host=$(hostname)"; echo "host_cpu=$host_cpu"; echo "utc=$start"; } > "$sub/RUN.prov"
  echo "LAUNCH $prof sub=$sub tasks=$(grep -c . "$sub/tasks.tsv") wall=${wall}s core_map=$core_map env_hven=$envh"
  taskset -c "$core_map" env -i PATH=/usr/bin:/bin LC_ALL=C HOME="$sub/tmp" TMPDIR="$sub/tmp" MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 \
    RUNCELLS_TIMEOUT="$wall" BOX_LANE_PHYS="${chosen[*]}" \
    "$PY" "$RUNCELLS" "$lane" "$HARNESS" "$sub/tasks.tsv" "$sub" "${xargs[@]}" > "$sub/runcells2.log" 2>&1
  rrc=$?
  # timed-out tasks: echo lines on an empty .row (C739 ruling 5); problem_set as I-26 resolves it
  touts=""; echoed=""
  for t in $(sed -nE 's/^ *[0-9.]+s done (.+) rc=124$/\1/p' "$sub/runcells2.log"); do
    touts+="${touts:+,}$t"; rf="$sub/$t.row"
    if [ ! -s "$rf" ]; then
      tl=$(awk -F'\t' -v t="$t" '$1==t' "$sub/tasks.tsv")
      printf '%s\n' "$tl" > "$sub/tmp/one.tsv"
      ps=$(cd "$round" && "$PY" "$legs/holdout_check.py" --leg "$leg" --harness "$HARNESS" --harness-sha "$HARNESS_SHA" --task-file "$sub/tmp/one.tsv" 2>/dev/null \
           | sed -nE 's/^TRAIN 1 name\(s\): ([^/]+)\/.*/\1/p')
      [ -n "$ps" ] || { echo "ECHO-FAIL $t: I-26 did not resolve a problem_set"; rrc=1; continue; }
      printf 'CELL_BEGIN\nproblem=%s\nproblem_set=%s\noptions_label=%s\n' "$(cut -f2 <<< "$tl")" "$ps" "$(cut -f3 <<< "$tl")" > "$rf"
      echoed+="${echoed:+,}$t"
    fi
  done
  { echo "utc_end=$(utc)"; echo "runcells2_rc=$rrc"; echo "timeouts=$touts"; echo "echo_written=$echoed"; } >> "$sub/RUN.prov"
  echo "DONE $prof runcells2_rc=$rrc timeouts=[$touts] echo_written=[$echoed]"
  [ "$rrc" = 0 ] || rc_all=1
done
echo "HOLD-END lane=$BOX_LANE end=$(utc) leg=$leg run=$run pid=$$" >> "$bll"
echo "RESULT runcells_qpd rc=$rc_all"; exit "$rc_all"

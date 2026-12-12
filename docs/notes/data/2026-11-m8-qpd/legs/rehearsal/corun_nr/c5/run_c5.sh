#!/usr/bin/env bash
# corun_nr.py case c5 (settler ruling C759-1): build, mode, and the two legs of the ungoverned round c5/round.toml, each kit
# step in its own box-lane hold (never nested); a co-run slice that ends on a pool wall (rc 5) is followed by the exclusive
# slice (--exclusive), as for P18C.  Store $HVB_DATA/stores/2026-12-qpd-c5.  Then the reads (no solver): hvb verify of both
# legs, the kit's own `hvb read` of C5-TG, and legs/corun_nr.py end to end on it (--kit-dir = the kit's file).
#   HVB_DATA=... run_c5.sh <log-dir>
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(cd "$here/../../.." && pwd)
LOG=${1:?log dir}; mkdir -p "$LOG"
export MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 TMPDIR=$HVB_DATA/tmp/qpd-x-c5 PYTHONPATH=$HVB_DATA/kits/kit-p5-qpd-f5a8437
mkdir -p "$TMPDIR"
PY=$HVB_DATA/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
CD=(--corpora-dir "$here/corpora"); RT="$here/round.toml"
step() {  # step NAME EXPECT_RC [--exclusive|--lane|--none] -- argv
  local name=$1 erc=$2 hold=$3; shift 4
  echo "STEP $name $(date -u +%Y-%m-%dT%H:%M:%SZ) hold=$hold: $*"
  case $hold in
    --exclusive) $BL --exclusive -- setsid -w "$@" ;;
    --lane) $BL -- setsid -w "$@" ;;
    --none) "$@" ;;
  esac
  local rc=$?
  echo "STEP-RC $name rc=$rc expect=$erc $([ $rc = $erc ] && echo ok || echo MISMATCH)"
  [ $rc = $erc ] || { echo "RESULT run_c5 rc=1 step=$name"; exit 1; }
}
echo "RUN-C5 corun_nr.py blob $(git hash-object "$legs/corun_nr.py") round sha256 $(sha256sum "$RT" | cut -d' ' -f1) utc $(date -u +%Y-%m-%dT%H:%M:%SZ)"
step build 0 --lane -- "$PY" -m hvb build "${CD[@]}" "$RT"
step mode 0 --lane -- "$PY" -m hvb mode "${CD[@]}" "$RT"
step C5S-corun 5 --lane -- "$PY" -m hvb run "${CD[@]}" --leg C5S "$RT"
step C5S-excl 0 --exclusive -- "$PY" -m hvb run "${CD[@]}" --leg C5S "$RT"
step C5H-corun 5 --lane -- "$PY" -m hvb run "${CD[@]}" --leg C5H "$RT"
step C5H-excl 0 --exclusive -- "$PY" -m hvb run "${CD[@]}" --leg C5H "$RT"
step verify-C5S 0 --none -- "$PY" -m hvb verify "${CD[@]}" --leg C5S "$RT"
step verify-C5H 0 --none -- "$PY" -m hvb verify "${CD[@]}" --leg C5H "$RT"
rm -rf "$LOG/kit" "$LOG/out"
step read-C5-TG 0 --none -- "$PY" -m hvb read "${CD[@]}" --condition C5-TG --out "$LOG/kit" "$RT"
step corun_nr 0 --none -- "$PY" "$legs/corun_nr.py" "$RT" "${CD[@]}" --condition C5-TG --out "$LOG/out" --kit-dir "$LOG/kit"
echo "RESULT run_c5 rc=0"

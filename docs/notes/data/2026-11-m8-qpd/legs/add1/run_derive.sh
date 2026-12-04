#!/usr/bin/env bash
# DECLARATION-QPD-EXEC-ADD1 (DRAFT) item 1: the ROW-MAP derivation run (M-11 / I-ROWMAP pulled forward).
#   run_derive.sh <log>        (foreground; each step takes its own box-lane hold, never nested)
# Steps, stopping at the first unexpected rc:
#   1. I-25 (legs/runcells_qpd.sh, pseudo-leg REHEARSAL-QC, run rq-corpus, QB corpus-lane build 3eabb217) on the committed health
#      roster legs/rehearsal/i25x/tasks_rehearsal_qc.tsv (ACOPP30 H0), --out under $HVB_DATA/tmp/qpd-x-add1/i25 (real HVB_DATA:
#      I-25 reads the round store's BINARIES.json read-only; it writes nothing there).
#   2. The kit side in the UNGOVERNED scratch round legs/add1/round.toml (id 2026-12-qpd-add1) on a SCRATCH data root
#      $HVB_DATA/tmp/qpd-x-add1/data (fresh stores/ cache/ cellroot/ tmp/; builds/ decoded/ sources/ symlinked read-only):
#      hvb build (idempotent), hvb mode, hvb run --leg K1 (co-run lane hold), hvb verify --leg K1, hvb status.
#   3. legs/add1/derive_rowmap.py -> legs/ROW-MAP.txt.
set -uo pipefail
REAL=/home/ghecht/hvb-data; W=$REAL/tmp/qpd-x-add1; SD=$W/data
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); legs=$(dirname "$here"); round=$(dirname "$legs")
LOG=${1:?log}; PY=$REAL/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane; KIT=$REAL/kits/kit-p6b-qpd-1a1a0c1
RT="$here/round.toml"; CD=(--corpora-dir "$here/corpora")
exec > >(tee -a "$LOG") 2>&1
step() {  # step NAME EXPECT_RC HOLD -- argv
  local name=$1 erc=$2 hold=$3; shift 4
  echo "STEP $name $(date -u +%Y-%m-%dT%H:%M:%SZ) hold=$hold: $*"
  case $hold in --lane) $BL -- setsid -w "$@" ;; --none) "$@" ;; esac
  local rc=$?; echo "STEP-RC $name rc=$rc expect=$erc $([ $rc = $erc ] && echo ok || echo MISMATCH)"
  [ $rc = $erc ] || { echo "RESULT run_derive rc=1 step=$name"; exit 1; }
}
echo "RUN-DERIVE run_derive.sh blob $(git hash-object "$0") derive_rowmap.py $(git hash-object "$here/derive_rowmap.py") runcells_qpd.sh $(git hash-object "$legs/runcells_qpd.sh") commit $(git -C "$round" rev-parse HEAD) kit $(cat $KIT/KIT-TREE) utc $(date -u +%Y-%m-%dT%H:%M:%SZ)"
[ -e "$W/i25" ] && { echo "RESULT run_derive rc=1 step=pre ($W/i25 exists: a run directory is never reused)"; exit 1; }
mkdir -p "$W" "$SD/stores" "$SD/cache" "$SD/cellroot" "$SD/tmp"
for d in builds decoded sources; do [ -L "$SD/$d" ] || ln -s "$REAL/$d" "$SD/$d"; done
[ -e "$SD/stores/2026-12-qpd-add1" ] && { echo "RESULT run_derive rc=1 step=pre (scratch store exists)"; exit 1; }
: > "$W/box-lane.log"
# 1. I-25
echo "STEP i25 $(date -u +%Y-%m-%dT%H:%M:%SZ) hold=--lane (log $W/box-lane.log)"
HVB_DATA=$REAL TMPDIR=$W $BL -- setsid -w bash "$legs/runcells_qpd.sh" --leg REHEARSAL-QC --run rq-corpus --binary QB \
  --tasks "$legs/rehearsal/i25x/tasks_rehearsal_qc.tsv" --width 4 --out "$W/i25" --box-lane-log "$W/box-lane.log" >> "$W/box-lane.log" 2>&1
irc=$?; sed 's/^/  | /' "$W/box-lane.log"; echo "STEP-RC i25 rc=$irc expect=0 $([ $irc = 0 ] && echo ok || echo MISMATCH)"
[ $irc = 0 ] || { echo "RESULT run_derive rc=1 step=i25"; exit 1; }
# 2. the kit side (scratch data root)
export HVB_DATA=$SD TMPDIR=$SD/tmp PYTHONPATH=$KIT MKL_NUM_THREADS=1 OMP_NUM_THREADS=1
cd "$SD/tmp"
step build 0 --lane -- "$PY" -m hvb build "${CD[@]}" "$RT"
step mode 0 --lane -- "$PY" -m hvb mode "${CD[@]}" "$RT"
step run-K1 0 --lane -- "$PY" -m hvb run "${CD[@]}" --leg K1 "$RT"
step verify-K1 0 --none -- "$PY" -m hvb verify "${CD[@]}" --leg K1 "$RT"
step status-K1 0 --none -- "$PY" -m hvb status "${CD[@]}" --leg K1 "$RT"
# 3. derive
step derive 0 --none -- "$PY" "$here/derive_rowmap.py" --row "$W/i25/PROD-R/ACOPP30__default__H0.row" --round "$RT" "${CD[@]}" \
  --kit-leg K1 --arm QB --member m0 --rexclude-round "$round/round.toml" --rexclude-condition RUNNER-NLP5 --out "$legs/ROW-MAP.txt"
echo "RESULT run_derive rc=0"

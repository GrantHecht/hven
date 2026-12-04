#!/usr/bin/env bash
# KIT RE-PIN (DECLARATION-QPD-EXEC-KITPIN.md) re-run of corun_nr.py case c5 against the NEW kit kit-p6b-qpd-1a1a0c1.
# Generated from legs/rehearsal/corun_nr/c5/run_c5.sh (blob in the RUN-C5 line) with three changes only: `here` points at the
# committed c5 directory (round.toml, corpora), PYTHONPATH = the new export, and HVB_DATA = a SCRATCH data root (fresh stores/, cache/, cellroot/ and tmp/; builds/, decoded/, sources/ symlinks to the real ones; run 1 symlinked cellroot/ too and the kit refused CELLROOT, its link names the real decoded path) --
# so that the round id
# 2026-12-qpd-c5 and its kept store $HVB_DATA/stores/2026-12-qpd-c5 (cited evidence) are untouched and the cache-hit path
# starts from an empty cache exactly as run 2 did.
#   run_c5_p6b.sh <log-dir>
set -uo pipefail
REAL=/home/ghecht/hvb-data; SD=$REAL/tmp/qpd-x-p6b-c5/data
[ -e "$SD" ] && { chmod -R u+w "$SD"; rm -rf "$SD"; }
mkdir -p "$SD/stores" "$SD/cache" "$SD/cellroot" "$SD/tmp"
for d in builds decoded sources; do ln -s "$REAL/$d" "$SD/$d"; done
export HVB_DATA=$SD
here=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl/docs/notes/data/2026-11-m8-qpd/legs/rehearsal/corun_nr/c5; legs=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl/docs/notes/data/2026-11-m8-qpd/legs
LOG=${1:?log dir}; mkdir -p "$LOG"
export MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 TMPDIR=$HVB_DATA/tmp/qpd-x-c5 PYTHONPATH=/home/ghecht/hvb-data/kits/kit-p6b-qpd-1a1a0c1
mkdir -p "$TMPDIR"
PY=/home/ghecht/hvb-data/venvs/kit-p5/bin/python; BL=/home/ghecht/.local/bin/box-lane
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
echo "RUN-C5 (p6b) run_c5.sh blob $(git hash-object "$here/run_c5.sh") kit tree $(cat /home/ghecht/hvb-data/kits/kit-p6b-qpd-1a1a0c1/KIT-TREE) HVB_DATA=$HVB_DATA corun_nr.py blob $(git hash-object "$legs/corun_nr.py") round sha256 $(sha256sum "$RT" | cut -d' ' -f1) utc $(date -u +%Y-%m-%dT%H:%M:%SZ)"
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

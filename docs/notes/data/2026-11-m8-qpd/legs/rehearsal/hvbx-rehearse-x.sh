#!/usr/bin/env bash
# hvbx.sh <tmp-step> <hvb args...>  -- run the pinned kit (checkout f5a8437 for build; export otherwise via HVB_ROOT)
set -o pipefail
export HVB_DATA=/home/ghecht/hvb-data MKL_NUM_THREADS=1 OMP_NUM_THREADS=1
step=$1; shift
export TMPDIR=$HVB_DATA/tmp/qpd-x-$step; mkdir -p "$TMPDIR"
root=${HVB_ROOT:-$HVB_DATA/kits/kit-p5-qpd-f5a8437}
cd /home/ghecht/Projects/hven/.claude/worktrees/qpd-decl
PYTHONPATH=$root exec $HVB_DATA/venvs/kit-p5/bin/python -m hvb "$@"

#!/usr/bin/env bash
# DECLARATION-QPC-r3 (b): the counter-reading diagnostic.  ONE cell (NLP-46, cutest/YORKNET/hven-sqp/sqp-qn) per arm, solo, wall 1200 s.
#   usage: n2_r3_diag.sh <out root> <arm>...        (run under ONE `~/.local/bin/box-lane --exclusive --`; arms run one after the other)
# The argv is the one tu/i19_run.py plan_legs builds for this cell (run_serial.py --split TRAIN --problem-set cutest --set-version
# 'cutest-nlp-35 v2' --lanes hven-sqp --options sqp-qn --budget-iters 0 --binary <lane>) with --budget-wall-s 1200.0 in place of 300.0, the
# arm environment of i19_run.arm_env, MKL_NUM_THREADS=1.  Rows go to <out root>/<arm>/ ; nothing is written to any store.
source "$(dirname "$0")/../gate-QPC/chain/env.sh"
OUT=${1:?out root}; shift
cd $HB || exit 1
for A in "$@"; do
  echo "== diag $A $(date -Is)"
  HVEN_BENCH_ARM_SHA=$(arm_pin $A) HVEN_BENCH_ARM_PREFIX=$(arm_inst $A) \
    $PY $HB/runners/run_serial.py --out $OUT/$A --problems YORKNET --split TRAIN --problem-set cutest --set-version "cutest-nlp-35 v2" \
      --lanes hven-sqp --options sqp-qn --budget-iters 0 --budget-wall-s 1200.0 --binary $(arm_lane $A) > $OUT/$A.log 2>&1
  echo "== diag $A rc=$? $(date -Is)"
done

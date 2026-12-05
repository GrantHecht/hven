#!/bin/bash
# legs.sh BIN [LEGS...]: co-run legs (prun.py) for hven_bench_cell.BIN; TRAIN via sweep.py. Inside box-lane.
A=/home/ghecht/hvb-data/tmp/stat-guard/arm2
B=$1; shift
for L in "$@"; do
  if [ "$L" = train ]; then
    python3 $A/tools/sweep.py $A/hven_bench_cell.$B $A/legs/train-$B default,sqp-qn,sqp-ssn,sqp-ipm $A/train.txt $A/deadline17.txt > $A/legs/train-$B.log 2>&1
  else
    python3 $A/tools/prun.py $A/hven_bench_cell.$B $A/legs/$L-$B $A/cells-$L.tsv > $A/legs/$L-$B.log 2>&1
  fi
  echo "$L-$B rc=$?"
done

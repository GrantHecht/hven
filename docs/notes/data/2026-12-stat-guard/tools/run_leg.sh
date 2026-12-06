#!/bin/bash
# usage: [RUNTAG=x] run_leg.sh BINTAG LEG [ENV=VAL...] -> legs/LEG-(RUNTAG|BINTAG)/ (co-run, prun.py), log + rc.
# Called INSIDE box-lane (one process per physical core of the lane, MKL_NUM_THREADS=1).
D=/home/ghecht/hvb-data/tmp/stat-guard
B=$1; L=$2; shift 2
O=$L-${RUNTAG:-$B}
python3 $D/tools/prun.py $D/hven_bench_cell.$B $D/legs/$O $D/cells-$L.tsv "$@" > $D/legs/$O.log 2>&1
echo $? > $D/legs/$O.rc

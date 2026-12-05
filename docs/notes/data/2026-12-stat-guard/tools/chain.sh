#!/bin/bash
# chain.sh BIN: largepert, sawall, members, train legs for BIN, one box-lane hold per leg.
S=/home/ghecht/hvb-data/tmp/stat-guard
B=$1
for L in largepert sawall members train; do
  [ "$B" = base ] && [ -f $S/legs/$L-base.rc ] && continue
  ~/.local/bin/box-lane -- setsid -w $S/run_leg.sh $B $L
done
echo CHAIN_DONE $B

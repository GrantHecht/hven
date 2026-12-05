#!/usr/bin/env bash
L='default+ens_member=x101+x0_perturb_rel=3.552713678800501e-15+x0_perturb_seed=101'
for b in /home/ghecht/hvb-data/builds/41e9bd90f0a03ecf/lane/lanes/hven/hven_bench_cell /home/ghecht/hvb-data/builds/3eabb21723212e26/lane/lanes/hven/hven_bench_cell; do
  echo "== $b"
  env -i PATH=/usr/bin:/bin LC_ALL=C MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 "$b" --lane hven-sqp --options "$L" --dump-options-only --budget-facts 250000 > /dev/null 2> err.txt; echo "rc=$?"; head -3 err.txt
done

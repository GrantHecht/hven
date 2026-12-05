#!/usr/bin/env bash
# G-13 spike: ACOPP30 default H0 through runcells2 (blob 64f99796) on QB built on two lanes trees.
set -euo pipefail
R=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl/docs/notes/data/2026-11-m8-qpd
PY=/home/ghecht/hvb-data/venvs/kit-p5/bin/python
OUT=/home/ghecht/hvb-data/tmp/qpd-spike-g13
I19=/home/ghecht/hvb-data/builds/41e9bd90f0a03ecf/lane/lanes/hven/hven_bench_cell
COR=/home/ghecht/hvb-data/builds/3eabb21723212e26/lane/lanes/hven/hven_bench_cell
H_I19=/home/ghecht/Projects/hven-bench-qpdr-i19; H_COR=/home/ghecht/Projects/hven-bench-qpc
echo "BOX_LANE=$BOX_LANE BOX_LANE_PHYS=$BOX_LANE_PHYS utc=$(date -u +%FT%TZ)"
echo "runcells2 blob $(git -C $R hash-object $R/tools/runcells2.py)"
echo "i19 lane sha256 $(sha256sum $I19 | cut -c1-64) harness $(git -C $H_I19 rev-parse HEAD)"
echo "cor lane sha256 $(sha256sum $COR | cut -c1-64) harness $(git -C $H_COR rev-parse HEAD)"
printf 'ACOPP30__default__H0\tACOPP30\tdefault\t-1\t-\n' > $OUT/tasks.tsv
run() { # name binary bench
  echo "RUN $1 binary=$2 bench=$3"
  env -i PATH=/usr/bin:/bin LC_ALL=C HOME=$OUT TMPDIR=$OUT BOX_LANE_PHYS="$BOX_LANE_PHYS" RUNCELLS_TIMEOUT=600 \
    HVEN_PDIV_LOG= HVEN_PDIV_VEC= "$PY" -I $R/tools/runcells2.py "$2" "$3" $OUT/tasks.tsv $OUT/$1
}
run i19-at-i19 $I19 $H_I19
run cor-at-cor $COR $H_COR
run cor-at-i19 $COR $H_I19
run i19-at-cor $I19 $H_COR
echo "END utc=$(date -u +%FT%TZ)"

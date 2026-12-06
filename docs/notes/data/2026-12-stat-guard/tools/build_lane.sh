#!/bin/bash
# usage: build_lane.sh NAME SRCDIR -> stat-guard/lane-NAME/{build,install,lane} + hven_bench_cell.NAME
# Release, sequential MKL; lane source = ainf-fix-v2/lanesrc (read-only), as in false-opt/build_lane.sh
set -euo pipefail
D=/home/ghecht/hvb-data/tmp/stat-guard
LS=/home/ghecht/hvb-data/tmp/ainf-fix-v2/lanesrc
N=$1; WT=$2
T=$D/lane-$N
SHA=${3:-$(git -C /home/ghecht/Projects/hven/.claude/worktrees/stat-guard rev-parse HEAD)}
J=${BOX_LANE_JOBS:-4}
export TMPDIR=$D/tmp
mkdir -p $T
if [ ! -f $T/build/CMakeCache.txt ]; then
cmake -S $WT -B $T/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ -DHVEN_BUILD_TESTS=OFF \
  -DHVEN_BUILD_BENCH=OFF -DHVEN_LINK_TIME_OPT=OFF -DHVEN_BUILD_EXAMPLES=OFF -DHVEN_MKL_THREADING=sequential -DCMAKE_INSTALL_PREFIX=$T/install > $T/hven.configure.log 2>&1
fi
cmake --build $T/build --parallel $J > $T/hven.build.log 2>&1
cmake --install $T/build > $T/hven.install.log 2>&1
if [ ! -f $T/lane/CMakeCache.txt ]; then
cmake -S $LS -B $T/lane -G Ninja -Uhven_DIR -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_PREFIX_PATH=$T/install -DHVEN_I19_ARM_SHA=$SHA -DHVEN_I19_ARM_PREFIX=$T/install > $T/lane.configure.log 2>&1
fi
cmake --build $T/lane --target hven_bench_cell --parallel $J > $T/lane.build.log 2>&1
cp $T/lane/lanes/hven/hven_bench_cell $D/hven_bench_cell.$N
echo BUILD_OK $N $SHA

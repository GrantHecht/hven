#!/bin/bash
# mutate2.sh: mutants one at a time on the stat-guard worktree, Release hven_sqp_tests rebuilt, targeted
# tests run, reverted. INSIDE box-lane. No other build of the worktree may run meanwhile.
W=/home/ghecht/Projects/hven/.claude/worktrees/stat-guard
A=/home/ghecht/hvb-data/tmp/stat-guard/arm2
F='CallerStationarityGuard.*:StationarityPolish.*:ScaledConvergenceGuard.*:ColumnScaling*.*:Rf1AcceptableLabel.*'
bt() { $A/build.sh $W $A/build-release release hven_sqp_tests; }
run() { # name file old new
  n=$1; f=$2; old=$3; new=$4
  cp $W/$f $A/tmp/mut.bak
  python3 -c "import sys;p='$W/$f';s=open(p).read();o=sys.argv[1];assert s.count(o)==1,'$n: anchor';open(p,'w').write(s.replace(o,sys.argv[2],1))" "$old" "$new" || { echo "$n ANCHOR_FAIL"; cp $A/tmp/mut.bak $W/$f; return; }
  if bt > $A/mut-$n.build 2>&1; then
    $A/build-release/tests/sqp/hven_sqp_tests --gtest_filter="$F" > $A/mut-$n.log 2>&1; rc=$?
    echo "$n rc=$rc $(grep -c '^\[  FAILED  \] [A-Z]' $A/mut-$n.log) failed: $(grep '^\[  FAILED  \] [A-Z].*ms)' $A/mut-$n.log | sed 's/\[  FAILED  \] //;s/ (.*//' | tr '\n' ' ')"
  else echo "$n BUILD_FAIL"; fi
  cp $A/tmp/mut.bak $W/$f
}
if bt > $A/mut-base.build 2>&1; then
  $A/build-release/tests/sqp/hven_sqp_tests --gtest_filter="$F" > $A/mut-base.log 2>&1; echo "BASE rc=$? $(grep '^\[  PASSED' $A/mut-base.log)"
else echo BASE_BUILD_FAIL; grep -m5 error $A/mut-base.build; fi
S=src/sqp/sqp_solver.cpp
run N6_uniform_weights $S "        weight.push_back(1.0 / scale);" "        weight.push_back(1.0);"
run N8_bound_active_in_ls $S "        if ((x(j) - lo(j)) <= act || (up(j) - x(j)) <= act) {
            continue;" "        if (false && ((x(j) - lo(j)) <= act || (up(j) - x(j)) <= act)) {
            continue;"
run N9_no_refinement $S "    for (int k = 0; k <= kStationarityPolishRefinementSteps; ++k) {" "    for (int k = 0; k <= 0; ++k) {"
bt > $A/mut-restore.build 2>&1 && echo RESTORED_BUILD_OK
cd $W && git status --short src include
echo MUT_DONE

#!/bin/bash
# mutate.sh: mutants applied one at a time to the stat-guard worktree, Release test build of
# hven_sqp_tests, the column-scaling/guard tests run, then reverted. Run INSIDE box-lane.
W=/home/ghecht/Projects/hven/.claude/worktrees/stat-guard
D=/home/ghecht/hvb-data/tmp/stat-guard
F='ColumnScaling*:ScaledConvergence*:CallerStationarity*:ColumnScaled*'
run() { # name file old new
  n=$1; f=$2; old=$3; new=$4
  cp $W/$f $D/tmp/mut.bak
  python3 -c "import sys;p='$W/$f';s=open(p).read();o=sys.argv[1];assert s.count(o)==1,'$n: anchor';open(p,'w').write(s.replace(o,sys.argv[2],1))" "$old" "$new" || { echo "$n ANCHOR_FAIL"; cp $D/tmp/mut.bak $W/$f; return; }
  if $D/build.sh release hven_sqp_tests > $D/mut-$n.build 2>&1; then
    $D/build-release/tests/sqp/hven_sqp_tests --gtest_filter="$F" > $D/mut-$n.log 2>&1; rc=$?
    echo "$n rc=$rc $(grep -c '^\[  FAILED  \] [A-Z]' $D/mut-$n.log) failed: $(grep '^\[  FAILED  \] [A-Z].*ms)' $D/mut-$n.log | sed 's/\[  FAILED  \] //;s/ (.*//' | tr '\n' ' ')"
  else echo "$n BUILD_FAIL"; fi
  cp $D/tmp/mut.bak $W/$f
}
run M1_no_confirmation_read src/sqp/sqp_solver.cpp "        if (cs.active) {
            NlpEval at2;" "        if (false) {
            NlpEval at2;"
run M2_confirmation_replaces_factors src/sqp/sqp_solver.cpp "            if (!confirmed.active) {
                cs = confirmed;" "            if (true) {
                cs = confirmed;"
run M3_no_normwise_lambda src/sqp/sqp_solver.cpp "const double abs_unit = obj * d(j) * (1.0 + lambda_inf);" "const double abs_unit = obj * d(j);"
run M4_no_componentwise_arm src/sqp/sqp_solver.cpp "if (s > std::max(tol * abs_unit, rel_tol * summands(j))) {" "if (s > tol * abs_unit) {"
run M5_no_rounding_floor src/sqp/sqp_solver.cpp "const double rel_tol = std::max(tol, kStationarityRoundingAllowance);" "const double rel_tol = tol;"
run M6_guard_off src/sqp/sqp_solver.cpp "    out.accepted = accepted;
    return out;" "    out.accepted = true || accepted;
    return out;"
run M7_ceiling_back src/sqp/sqp_solver.cpp "if (s > std::max(tol * abs_unit, rel_tol * summands(j))) {" "if (s > obj * d(j)) {"
$D/build.sh release hven_sqp_tests > $D/mut-restore.build 2>&1 && echo RESTORED_BUILD_OK
cd $W && git status --short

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
run N1_normwise_arm_back $S "        const double abs_unit = obj * d(j);" "        const double abs_unit = obj * d(j) * (1.0 + (lambda_e.size() ? lambda_e.cwiseAbs().maxCoeff() / obj : 0.0) + (lambda_i.size() ? lambda_i.cwiseAbs().maxCoeff() / obj : 0.0));"
run N2_adopt_unchecked $S "                if (k.stationarity <= opts_.common.optimality_tol &&" "                if (true || k.stationarity <= opts_.common.optimality_tol &&"
run N3_no_polish $S "            if (polished) {" "            if (false && polished) {"
run N4_stall_never $S "                } else if (++st.guard_refusals_since_best >= kRefusalStallWindow) {" "                } else if (++st.guard_refusals_since_best >= kRefusalStallWindow + 1000000) {"
run N5_label_engine_stat $S "        (last_stop_reason_ != StopReason::kCallerStationarityStalled ||
         caller_guard_acceptable_) &&" "        true &&"
run N6_uniform_weights $S "        weight.push_back(1.0 / scale);" "        weight.push_back(1.0);"
run N7_no_sign_check $S "(mi > 0 && (li.array() < 0.0).any())" "false"
run N8_bound_active_in_ls $S "        if ((x(j) - lo(j)) <= act || (up(j) - x(j)) <= act) {
            continue;" "        if (false && ((x(j) - lo(j)) <= act || (up(j) - x(j)) <= act)) {
            continue;"
run N9_no_refinement $S "    for (int k = 0; k <= kStationarityPolishRefinementSteps; ++k) {" "    for (int k = 0; k <= 0; ++k) {"
run N10_progress_always $S "                if (verdict.measure < kRefusalStallFactor * st.guard_best_measure) {" "                if (true) {"
run N11_adopt_without_guard $S "                    guard(k, polished->first, polished->second, opts_.common.optimality_tol)
                        .accepted) {" "                    true) {"
run N12_no_componentwise_arm $S "        if (s > std::max(tol * abs_unit, rel_tol * summands(j))) {" "        if (s > tol * abs_unit) {"
run N13_guard_off $S "    out.accepted = accepted;
    return out;" "    out.accepted = true || accepted;
    return out;"
bt > $A/mut-restore.build 2>&1 && echo RESTORED_BUILD_OK
cd $W && git status --short src include
echo MUT_DONE

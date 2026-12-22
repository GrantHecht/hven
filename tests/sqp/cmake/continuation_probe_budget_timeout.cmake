# Included via TEST_INCLUDE_FILES, appended after gtest_discover_tests()'s own
# generated include for hven_sqp_tests (see tests/sqp/CMakeLists.txt), so by
# the time ctest processes this file the discovered tests already exist.
#
# The 1200 s limit was set for the 100-node probe-budget test, which took ~780 s in Debug on Linux.
# That test now runs in Release only, and three small tests assert its claims in every build. The
# limit stays on all four until the small ones have been timed in Debug on Linux.
set_tests_properties(
    Continuation.ProbeBudgetBoundsAFailingProposal
    Continuation.ProbeBudgetStopsAProposalTheSizeDerivedCapSolves
    Continuation.RestorationRescuesACappedProposal
    Continuation.ProbeBudgetExactCountsAtOneHundredNodes
    PROPERTIES TIMEOUT 1200)
